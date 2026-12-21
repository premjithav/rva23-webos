// Minimal QEMU-virt-like machine for the JS emulator:
//   RAM    @ 0x80000000 (16 MiB default)
//   UART0  @ 0x10000000 (16550A subset: THR/RBR, LCR/DLAB, LSR, FCR/IER/MCR stores ignored)
// ELF64 loader for bare-metal test binaries linked at RAM base.

import { Cpu } from './cpu.js';

export const RAM_BASE = 0x80000000n;
export const UART_BASE = 0x10000000n;

export class Machine {
  constructor({ ramSize = 16 * 1024 * 1024, onOutput = null } = {}) {
    this.ram = new Uint8Array(ramSize);
    this.view = new DataView(this.ram.buffer);
    this.ramBase = RAM_BASE;
    this.cpu = new Cpu(this);
    this.rxQueue = [];
    this.onOutput = onOutput; // (byte:number) => void
    this.output = '';         // accumulated TX text (tests/tools)
    // 16550 state
    this.lcr = 0; this.dll = 1; this.dlm = 0;
  }

  feedInput(bytes) {
    for (const b of bytes) this.rxQueue.push(b & 0xff);
  }
  feedString(s) {
    for (const ch of s) this.feedInput([ch.charCodeAt(0) & 0xff]);
  }

  uartRead(offset) {
    switch (offset) {
      case 0: // RBR (DLAB=0) / DLL (DLAB=1)
        if (this.lcr & 0x80) return this.dll;
        return this.rxQueue.length ? this.rxQueue.shift() : 0;
      case 1: return 0; // IER / DLM
      case 2: return 0x01; // IIR: no interrupt pending
      case 3: return this.lcr;
      case 5: { // LSR: THRE | TEMT always set, DR if input queued
        let v = 0x60;
        if (this.rxQueue.length) v |= 0x01;
        return v;
      }
      default: return 0;
    }
  }
  uartWrite(offset, value) {
    switch (offset) {
      case 0: // THR (DLAB=0) / DLL (DLAB=1)
        if (this.lcr & 0x80) { this.dll = value; break; }
        this.output += String.fromCharCode(value);
        if (this.onOutput) this.onOutput(value);
        break;
      case 1: if (this.lcr & 0x80) this.dlm = value; break; // DLM; IER ignored
      case 3: this.lcr = value; break;                      // LCR
      default: break; // FCR/MCR: accepted, no effect in this model
    }
  }

  #isRam(addr) {
    return addr >= this.ramBase && addr < this.ramBase + BigInt(this.ram.length);
  }

  readMem(addrBig, size) {
    const addr = BigInt(addrBig);
    if (addr >= UART_BASE && addr < UART_BASE + 0x100n) {
      if (size === 1) return BigInt(this.uartRead(Number(addr - UART_BASE)));
      // Wider accesses to the UART: fall through to byte at offset (subset).
      return BigInt(this.uartRead(Number(addr - UART_BASE)));
    }
    if (!this.#isRam(addr) || addr + BigInt(size) > this.ramBase + BigInt(this.ram.length)) {
      throw { accessFault: true, cause: 5, addr };
    }
    const off = Number(addr - this.ramBase);
    switch (size) {
      case 1: return BigInt(this.view.getUint8(off));
      case 2: return BigInt(this.view.getUint16(off, true));
      case 4: return BigInt(this.view.getUint32(off, true));
      case 8: return this.view.getBigUint64(off, true);
      default: throw new Error('bad read size ' + size);
    }
  }

  writeMem(addrBig, size, value) {
    const addr = BigInt(addrBig);
    if (addr >= UART_BASE && addr < UART_BASE + 0x100n) {
      this.uartWrite(Number(addr - UART_BASE), Number(value & 0xffn));
      return;
    }
    if (!this.#isRam(addr) || addr + BigInt(size) > this.ramBase + BigInt(this.ram.length)) {
      throw { accessFault: true, cause: 7, addr };
    }
    const off = Number(addr - this.ramBase);
    switch (size) {
      case 1: this.view.setUint8(off, Number(value & 0xffn)); break;
      case 2: this.view.setUint16(off, Number(value & 0xffffn), true); break;
      case 4: this.view.setUint32(off, Number(value & 0xffffffffn), true); break;
      case 8: this.view.setBigUint64(off, BigInt.asUintN(64, value), true); break;
      default: throw new Error('bad write size ' + size);
    }
  }

  loadElf(buf) {
    const bytes = buf instanceof Uint8Array ? buf : new Uint8Array(buf);
    const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    if (!(bytes[0] === 0x7f && bytes[1] === 0x45 && bytes[2] === 0x4c && bytes[3] === 0x46)) {
      throw new Error('not an ELF file');
    }
    if (bytes[4] !== 2) throw new Error('ELF not 64-bit');
    const entry = dv.getBigUint64(24, true);
    const phoff = Number(dv.getBigUint64(32, true));
    const phentsize = dv.getUint16(54, true);
    const phnum = dv.getUint16(56, true);
    for (let i = 0; i < phnum; i++) {
      const off = phoff + i * phentsize;
      const type = dv.getUint32(off, true);
      if (type !== 1) continue; // PT_LOAD only
      const poff = Number(dv.getBigUint64(8 + off, true));
      const paddr = dv.getBigUint64(24 + off, true);
      const filesz = Number(dv.getBigUint64(32 + off, true));
      const memsz = Number(dv.getBigUint64(40 + off, true));
      const dst = Number(paddr - this.ramBase);
      if (dst < 0 || dst + memsz > this.ram.length) throw new Error('ELF segment outside RAM');
      this.ram.set(bytes.subarray(poff, poff + filesz), dst);
      if (memsz > filesz) this.ram.fill(0, dst + filesz, dst + memsz);
    }
    this.cpu.pc = entry;
    return entry;
  }

  loadRaw(bytes, addr = RAM_BASE) {
    const dst = Number(BigInt(addr) - this.ramBase);
    this.ram.set(bytes, dst);
    this.cpu.pc = BigInt(addr);
  }

  // Run at most maxSteps instructions; return instructions executed.
  run(maxSteps = 100000) {
    let n = 0;
    while (n < maxSteps && !this.cpu.halted) {
      this.cpu.step();
      n++;
    }
    return n;
  }
}
