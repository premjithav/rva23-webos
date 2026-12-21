// Minimal QEMU-virt-like machine for the JS emulator:
//   RAM    @ 0x80000000 (16 MiB default)
//   UART0  @ 0x10000000 (16550A subset: THR/RBR, LCR/DLAB, LSR, FCR/IER/MCR stores ignored)
// ELF64 loader for bare-metal test binaries linked at RAM base.

import { Cpu } from './cpu.js';

export const RAM_BASE = 0x80000000n;
export const UART_BASE = 0x10000000n;
export const CLINT_BASE = 0x02000000n;
export const PLIC_BASE = 0x0c000000n;
const CLINT_SIZE = 0x10000n;
const PLIC_SIZE = 0x4000000n;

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
    this.lcr = 0; this.dll = 1; this.dlm = 0; this.ier = 0;
    // CLINT + PLIC state
    this.clint = new Uint8Array(0x10000); // msip@0, mtimecmp@0x4000, mtime@0xbff8 (read-computed)
    this.clintView = new DataView(this.clint.buffer);
    this.plicPrio = new Uint32Array(64);
    this.plicEnable = [new Uint8Array(64), new Uint8Array(64)]; // ctx0=M, ctx1=S
    this.plicThreshold = [0, 0];
    this.totalSteps = 0;
  }

  currentMtime() { return BigInt(this._mtimeNum || 0); }

  // --- CLINT helpers (mtimecmp/msip as stored; mtime read-computed) ---
  clintMtimecmp() { return this.clintView.getBigUint64(0x4000, true); }
  clintMsip() { return this.clintView.getUint32(0, true); }

  // --- PLIC helpers (only IRQ 10 = UART0 is wired in this machine) ---
  uartIrqAsserted() { return this.rxQueue.length > 0 && (this.ier & 1) !== 0; }
  plicClaimCandidate(ctx) {
    if (!this.uartIrqAsserted()) return 0;
    const src = 10;
    if (!this.plicEnable[ctx][src]) return 0;
    if (this.plicPrio[src] <= this.plicThreshold[ctx]) return 0;
    return src;
  }
  plicRead32(off) {
    if (off < 0x1000) return this.plicPrio[off >> 2] ?? 0;                 // priorities
    if (off < 0x2000) return this.uartIrqAsserted() ? (1 << 10) : 0;       // pending (source 10)
    if (off < 0x200000) {                                                  // enables
      const rel = off - 0x2000; const ctx = Math.floor(rel / 0x80); const bit = rel % 0x80;
      if (ctx > 1) return 0;
      let v = 0;
      for (let s = 0; s < 32; s++) if (this.plicEnable[ctx][bit * 32 + s]) v |= (1 << s);
      return v;
    }
    const rel = off - 0x200000; const ctx = Math.floor(rel / 0x1000); const reg = rel % 0x1000;
    if (ctx > 1) return 0;
    if (reg === 0) return this.plicThreshold[ctx];
    if (reg === 4) return this.plicClaimCandidate(ctx);
    return 0;
  }
  plicWrite32(off, value) {
    if (off < 0x1000) { const i = off >> 2; if (i < 64) this.plicPrio[i] = value >>> 0; return; }
    if (off < 0x2000) return; // pending is read-only (source-driven)
    if (off < 0x200000) {
      const rel = off - 0x2000; const ctx = Math.floor(rel / 0x80); const bit = rel % 0x80;
      if (ctx > 1) return;
      for (let s = 0; s < 32; s++) this.plicEnable[ctx][bit * 32 + s] = (value >>> s) & 1;
      return;
    }
    const rel = off - 0x200000; const ctx = Math.floor(rel / 0x1000); const reg = rel % 0x1000;
    if (ctx > 1) return;
    if (reg === 0) this.plicThreshold[ctx] = value >>> 0;
    // claim/complete (reg 4) writes are no-ops: UART source deasserts on RBR read.
  }

  syncInterrupts(cpu) {
    let mip = cpu.csrs.get(0x344) ?? 0n;
    mip &= ~((1n << 3n) | (1n << 7n) | (1n << 9n)); // MSIP, MTIP, SEIP recomputed
    if (this.clintMsip() & 1) mip |= (1n << 3n);
    if (this.currentMtime() >= this.clintMtimecmp()) mip |= (1n << 7n);
    if (this.plicClaimCandidate(1) !== 0) mip |= (1n << 9n);
    cpu.csrs.set(0x344, mip);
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
      case 1:
        if (this.lcr & 0x80) this.dlm = value; else this.ier = value;
        break;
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
    if (addr >= CLINT_BASE && addr < CLINT_BASE + CLINT_SIZE) {
      const o = Number(addr - CLINT_BASE);
      if (o === 0xbff8 && size === 8) return this.currentMtime();
      if (o >= 0xbff8 && o < 0xc000) { const v = this.currentMtime(); return (v >> BigInt((o - 0xbff8) * 8)) & ((1n << BigInt(size * 8)) - 1n); }
      if (size === 1) return BigInt(this.clint[o]);
      if (size === 2) return BigInt(this.clintView.getUint16(o, true));
      if (size === 4) return BigInt(this.clintView.getUint32(o, true));
      return this.clintView.getBigUint64(o, true);
    }
    if (addr >= PLIC_BASE && addr < PLIC_BASE + PLIC_SIZE) {
      const o = Number(addr - PLIC_BASE);
      const word = this.plicRead32(o & ~3);
      return BigInt((word >>> ((o & 3) * 8)) & ((1 << (size * 8)) - 1));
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
    if (addr >= CLINT_BASE && addr < CLINT_BASE + CLINT_SIZE) {
      const o = Number(addr - CLINT_BASE);
      if (o >= 0xbff8 && o < 0xc000) return; // mtime is read-only here
      if (size === 1) this.clint[o] = Number(value & 0xffn);
      else if (size === 2) this.clintView.setUint16(o, Number(value & 0xffffn), true);
      else if (size === 4) this.clintView.setUint32(o, Number(value & 0xffffffffn), true);
      else this.clintView.setBigUint64(o, BigInt.asUintN(64, value), true);
      return;
    }
    if (addr >= PLIC_BASE && addr < PLIC_BASE + PLIC_SIZE) {
      const o = Number(addr - PLIC_BASE);
      if (size === 4) this.plicWrite32(o, Number(value & 0xffffffffn));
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
      n++; this.totalSteps++;
      if (this.totalSteps % 10 === 0) this._mtimeNum = Math.floor(this.totalSteps / 10);
    }
    return n;
  }
}
