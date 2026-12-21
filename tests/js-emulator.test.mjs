// Phase 3A: RV64IMA JS emulator core tests (node --test).
// Run: node --test tests/js-emulator.test.mjs
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync, existsSync } from 'node:fs';
import { execSync } from 'node:child_process';
import { Machine, RAM_BASE } from '../emulator-js/machine.js';
import { CSR } from '../emulator-js/cpu.js';

const I = (imm, rs1, f3, rd, op) => ((imm & 0xfff) << 20) | (rs1 << 15) | (f3 << 12) | (rd << 7) | op;
const R = (f7, rs2, rs1, f3, rd, op) => (f7 << 25) | (rs2 << 20) | (rs1 << 15) | (f3 << 12) | (rd << 7) | op;
const addi = (rd, rs1, imm) => I(imm, rs1, 0, rd, 0x13);
const add = (rd, rs1, rs2) => R(0, rs2, rs1, 0, rd, 0x33);
const mul = (rd, rs1, rs2) => R(1, rs2, rs1, 0, rd, 0x33);
const div = (rd, rs1, rs2) => R(1, rs2, rs1, 4, rd, 0x33);
const rem = (rd, rs1, rs2) => R(1, rs2, rs1, 6, rd, 0x33);
const jal = (rd, off) => {
  const v = off;
  return (((v >> 20) & 1) << 31) | (((v >> 1) & 0x3ff) << 21) | (((v >> 11) & 1) << 20) |
         (((v >> 12) & 0xff) << 12) | (rd << 7) | 0x6f;
};
const NOP_LOOP = jal(0, 0);

function machineWith(words) {
  const m = new Machine();
  const buf = new Uint8Array(words.length * 4);
  const dv = new DataView(buf.buffer);
  words.forEach((w, i) => dv.setUint32(i * 4, w >>> 0, true));
  m.loadRaw(buf);
  return m;
}

test('addi/add loop sums 1..10 = 55', () => {
  // x1=0; x2=1; x3=11; loop: x1+=x2; x2+=1; blt x2,x3,loop(-8); nop-loop
  const blt = (rs1, rs2, off) => {
    const v = off;
    return (((v >> 12) & 1) << 31) | (((v >> 5) & 0x3f) << 25) | (rs2 << 20) | (rs1 << 15) |
           (4 << 12) | (((v >> 1) & 0xf) << 8) | (((v >> 11) & 1) << 7) | 0x63;
  };
  const m = machineWith([addi(1, 0, 0), addi(2, 0, 1), addi(3, 0, 11), add(1, 1, 2), addi(2, 2, 1), blt(2, 3, -8), NOP_LOOP]);
  m.run(1000);
  assert.equal(m.cpu.getReg(1), 55n);
});

test('mul/div/rem including divide-by-zero semantics', () => {
  const m = machineWith([
    addi(1, 0, 7), addi(2, 0, 3),
    mul(3, 1, 2),            // 21
    div(4, 1, 2),            // 2
    rem(5, 1, 2),            // 1
    div(6, 1, 0),            // -1 (div by zero)
    rem(7, 1, 0),            // dividend (rem by zero)
    NOP_LOOP,
  ]);
  m.run(100);
  assert.equal(m.cpu.getReg(3), 21n);
  assert.equal(m.cpu.getReg(4), 2n);
  assert.equal(m.cpu.getReg(5), 1n);
  assert.equal(m.cpu.getReg(6), -1n);
  assert.equal(m.cpu.getReg(7), 7n);
});

test('sb/lb sign-extension and lbu zero-extension', () => {
  // x1 = 0x80000000 base; sb x2(=0x80 via addi -128),0(x1); lb x3,0(x1); lbu x4,0(x1)
  const sb = (rs2, off, rs1) => I(0, 0, 0, 0, 0) | (rs2 << 20) | (rs1 << 15) | (0 << 12) |
    (((off >> 5) & 0x7f) << 25) | (((off) & 0x1f) << 7) | 0x23;
  const lb = (rd, off, rs1) => I(off, rs1, 0, rd, 0x03);
  const lbu = (rd, off, rs1) => I(off, rs1, 4, rd, 0x03);
  const lui = (rd, imm20) => ((imm20 & 0xfffff) << 12) | (rd << 7) | 0x37;
  // LUI sign-extends: zero-extend 0x80000000 via slli/srli 32.
  const slli = (rd, rs1, sh) => I(sh, rs1, 1, rd, 0x13);
  const srli = (rd, rs1, sh) => I(sh, rs1, 5, rd, 0x13);
  const m = machineWith([lui(1, 0x80000), slli(1, 1, 32), srli(1, 1, 32), addi(2, 0, -128), sb(2, 0, 1), lb(3, 0, 1), lbu(4, 0, 1), NOP_LOOP]);
  m.run(100);
  assert.equal(m.cpu.getReg(3), -128n);
  assert.equal(m.cpu.getReg(4), 128n);
});

test('csrrw/csrrs on mscratch', () => {
  const csrrw = (rd, csr, rs1) => I(csr, rs1, 1, rd, 0x73);
  const csrrs = (rd, csr, rs1) => I(csr, rs1, 2, rd, 0x73);
  const m = machineWith([addi(1, 0, 42), csrrw(2, CSR.mscratch, 1), csrrs(3, CSR.mscratch, 0), NOP_LOOP]);
  m.run(100);
  assert.equal(m.cpu.getReg(2), 0n);
  assert.equal(m.cpu.getReg(3), 42n);
});

test('illegal instruction traps to mtvec with mcause=2', () => {
  const csrrw = (rd, csr, rs1) => I(csr, rs1, 1, rd, 0x73);
  const lui = (rd, imm20) => ((imm20 & 0xfffff) << 12) | (rd << 7) | 0x37;
  const slli = (rd, rs1, sh) => I(sh, rs1, 1, rd, 0x13);
  const srli = (rd, rs1, sh) => I(sh, rs1, 5, rd, 0x13);
  // Layout: 0 lui, 1 slli, 2 srli, 3 addi(+28), 4 csrw mtvec, 5 illegal,
  // 6 nop-loop, 7 handler: addi x5,7 ; 8 nop-loop. Handler = RAM+28.
  const words = [
    lui(1, 0x80000), slli(1, 1, 32), srli(1, 1, 32), addi(1, 1, 28),
    csrrw(0, CSR.mtvec, 1), 0xffffffff, NOP_LOOP,
    addi(5, 0, 7), NOP_LOOP,
  ];
  const m = machineWith(words);
  m.run(100);
  assert.equal(m.cpu.getReg(5), 7n);
  assert.equal(m.cpu.readCsr(CSR.mcause), 2n);
});

test('bare-metal UART firmware (rv64ima) boots and echoes input', () => {
  const elf = new URL('../firmware/baremetal/hello-ima.elf', import.meta.url).pathname;
  if (!existsSync(elf)) {
    execSync('bash scripts/build-firmware.sh', {
      cwd: new URL('..', import.meta.url).pathname,
      env: { ...process.env, MARCH: 'rv64ima', OUT: elf },
      stdio: 'inherit',
    });
  }
  const m = new Machine({ ramSize: 16 * 1024 * 1024 });
  m.loadElf(readFileSync(elf));
  m.feedString('HELLO2\n');
  const steps = m.run(200000);
  assert.ok(steps > 0);
  assert.equal(m.cpu.halted, false);
  assert.match(m.output, /RV64 bare-metal test/);
  assert.match(m.output, /HELLO2/);
  assert.match(m.output, /> $/m);
});

test('S-mode payload: M-shim SBI timer, Sv39 paging, timer interrupts', () => {
  const elf = new URL('../firmware/smode/smode.elf', import.meta.url).pathname;
  if (!existsSync(elf)) {
    execSync(
      'riscv64-unknown-elf-gcc -march=rv64ima_zicsr_zifencei -mabi=lp64 -mcmodel=medany ' +
      '-nostdlib -nostartfiles -static -T firmware/baremetal/link.ld ' +
      '-o firmware/smode/smode.elf firmware/smode/start.S firmware/smode/smode.c',
      { cwd: new URL('..', import.meta.url).pathname, stdio: 'inherit' },
    );
  }
  const m = new Machine({ ramSize: 16 * 1024 * 1024 });
  m.loadElf(readFileSync(elf));
  m.run(8000000);
  assert.equal(m.cpu.halted, false);
  assert.match(m.output, /S-mode hello/);
  assert.match(m.output, /paging on/);
  assert.match(m.output, /TIMER OK/);
  assert.equal(m.view.getUint32(0x2000, true), 3); // ticks variable
});
