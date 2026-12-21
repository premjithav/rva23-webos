// Minimal RV64IMA CPU core in plain JavaScript (BigInt registers).
// Scope for Phase 3A: RV64I + M + A, M-mode only, minimal Zicsr.
// No C/F/D/V, no privileged S-mode yet (Phase 3B), no PMP faults
// beyond access-fault traps. Memory/device access is delegated to
// the Machine (machine.js) via readMem/writeMem callbacks.

const s64 = (x) => BigInt.asIntN(64, x);
const u64 = (x) => BigInt.asUintN(64, x);
const s32 = (x) => BigInt.asIntN(32, x);
const u32 = (x) => BigInt.asUintN(32, x);
const sext = (v, bits) => {
  const shift = BigInt(64 - bits);
  return s64(u64(v) << shift) >> shift;
};

// CSR numbers
const IMM12 = Array.from({ length: 4096 }, (_, i) => BigInt(i < 2048 ? i : i - 4096));
const MAXS = (1n << 63n) - 1n, MINS = -(1n << 63n);
const INT_HI = 1n << 63n;

export const CSR = {
  mstatus: 0x300, mie: 0x304, mtvec: 0x305, mscratch: 0x340,
  mepc: 0x341, mcause: 0x342, mtval: 0x343, mip: 0x344,
  cycle: 0xc00, time: 0xc01, instret: 0xc02,
  misa: 0xf11,
  // supervisor
  sstatus: 0x100, sie: 0x104, stvec: 0x105, sscratch: 0x140,
  sepc: 0x141, scause: 0x142, stval: 0x143, sip: 0x144, satp: 0x180,
  medeleg: 0x302, mideleg: 0x303, mcounteren: 0x306,
};
// MXL=2 (RV64) | I | M | A
const MISA = (2n << 62n) | (1n << 8n) | (1n << 12n) | (1n << 0n);

export class Trap extends Error {
  constructor(cause, tval, pc) {
    super(`trap cause=${cause} tval=${tval} pc=${pc}`);
    this.cause = cause; this.tval = BigInt(tval); this.pc = BigInt(pc);
  }
}

export class Cpu {
  constructor(machine) {
    this.machine = machine;
    this.regs = new Array(32).fill(0n);
    this.pc = 0n;
    this.csrs = new Map();
    this.instret = 0n;
    this.halted = false;
    this.haltInfo = null;
    this.reservation = null; // LR/SC reservation address (BigInt)
    this.priv = 3; // 3=M, 1=S, 0=U
  }

  setReg(i, v) { if (i !== 0) this.regs[i] = (v > MAXS || v < MINS) ? s64(v) : v; }
  getReg(i) { return i === 0 ? 0n : this.regs[i]; }

  readCsr(num) {
    switch (num) {
      case CSR.misa: return MISA;
      case CSR.cycle: return this.instret;
      case CSR.instret: return this.instret;
      case CSR.time: return this.machine.currentMtime ? this.machine.currentMtime() : this.instret / 1000n;
      case CSR.sstatus: {
        const m = this.csrs.get(CSR.mstatus) ?? 0n;
        return m & ((1n<<1n)|(1n<<5n)|(1n<<8n)|(3n<<13n)|(1n<<18n)|(1n<<19n));
      }
      case CSR.sie: return (this.csrs.get(CSR.mie) ?? 0n) & (this.csrs.get(CSR.mideleg) ?? 0n);
      case CSR.sip: return (this.csrs.get(CSR.mip) ?? 0n) & (this.csrs.get(CSR.mideleg) ?? 0n);
      default: return this.csrs.get(num) ?? 0n;
    }
  }
  writeCsr(num, v) {
    v = u64(v);
    if (num === CSR.misa || (num >= 0xc00 && num <= 0xc1f)) return; // read-only
    if (num === CSR.sstatus) {
      const mask = (1n<<1n)|(1n<<5n)|(1n<<8n)|(3n<<13n)|(1n<<18n)|(1n<<19n);
      const cur = this.csrs.get(CSR.mstatus) ?? 0n;
      this.csrs.set(CSR.mstatus, (cur & ~mask) | (v & mask)); return;
    }
    if (num === CSR.sie) {
      const cur = this.csrs.get(CSR.mie) ?? 0n;
      const mask = this.csrs.get(CSR.mideleg) ?? 0n;
      this.csrs.set(CSR.mie, (cur & ~mask) | (v & mask)); return;
    }
    if (num === CSR.sip) { // S can only set/clear SSIP (bit1) in mip
      const cur = this.csrs.get(CSR.mip) ?? 0n;
      this.csrs.set(CSR.mip, (cur & ~(1n<<1n)) | (v & (1n<<1n))); return;
    }
    this.csrs.set(num, v);
  }

  trap(cause, tval) { this.enterTrap(u64(BigInt(cause)), BigInt(tval)); }

  enterTrap(causeFull, tval) {
    const isInt = (causeFull & INT_HI) !== 0n;
    const code = Number(causeFull & 0x7fffffffffffffffn);
    const delegMask = isInt ? (this.csrs.get(CSR.mideleg) ?? 0n) : (this.csrs.get(CSR.medeleg) ?? 0n);
    const delegated = this.priv < 3 && ((delegMask >> BigInt(code)) & 1n) === 1n;
    if (delegated) {
      const mstatus = this.csrs.get(CSR.mstatus) ?? 0n;
      const sie = (mstatus >> 1n) & 1n;
      let nm = mstatus & ~((1n<<8n)|(1n<<5n)|(1n<<1n));
      nm |= BigInt(this.priv) << 8n;       // SPP
      nm |= sie << 5n;                      // SPIE = old SIE
      this.csrs.set(CSR.mstatus, nm);
      this.csrs.set(CSR.sepc, u64(this.pc));
      this.csrs.set(CSR.scause, u64(causeFull));
      this.csrs.set(CSR.stval, u64(tval));
      this.priv = 1;
      this.pc = u64(this.csrs.get(CSR.stvec) ?? 0n) & ~3n;
      return;
    }
    const mstatus = this.csrs.get(CSR.mstatus) ?? 0n;
    const mie = (mstatus >> 3n) & 1n;
    let nm = mstatus & ~((3n<<11n)|(1n<<7n)|(1n<<3n));
    nm |= BigInt(this.priv) << 11n;         // MPP
    nm |= mie << 7n;                        // MPIE = old MIE
    this.csrs.set(CSR.mstatus, nm);
    this.csrs.set(CSR.mepc, u64(this.pc));
    this.csrs.set(CSR.mcause, u64(causeFull));
    this.csrs.set(CSR.mtval, u64(tval));
    const mtvec = this.csrs.get(CSR.mtvec) ?? 0n;
    this.priv = 3;
    if (mtvec === 0n && this.priv === 3 && ((this.csrs.get(CSR.mepc) ?? 0n) === this.pc)) {
      // No handler installed: record and halt (only when mtvec truly 0).
      if ((this.csrs.get(CSR.mtvec) ?? 0n) === 0n) {
        this.halted = true;
        this.haltInfo = { cause: code, interrupt: isInt, tval: BigInt(tval), pc: this.pc };
        return;
      }
    }
    this.pc = u64(mtvec) & ~3n;
  }

  pendingInterrupt() {
    const pending = Number(((this.csrs.get(CSR.mip) ?? 0n) & (this.csrs.get(CSR.mie) ?? 0n)) & 0xfffn);
    if (pending === 0) return 0;
    const mstatus = this.csrs.get(CSR.mstatus) ?? 0n;
    const mideleg = Number(this.csrs.get(CSR.mideleg) ?? 0n);
    for (const code of [11, 3, 7, 9, 5, 1]) {
      if (!((pending >> code) & 1)) continue;
      if ((mideleg >> code) & 1) {
        if (this.priv < 1) return code;
        if (this.priv === 1 && ((mstatus >> 1n) & 1n)) return code;
      } else {
        if (this.priv < 3) return code;
        if (this.priv === 3 && ((mstatus >> 3n) & 1n)) return code;
      }
    }
    return 0;
  }

  // Sv39 translation. access: 0=exec, 1=load, 2=store. Returns physical
  // address (BigInt) or throws {pageFault:true, cause, addr}.
  translate(vaBig, access) {
    const va = u64(vaBig);
    const satp = this.csrs.get(CSR.satp) ?? 0n;
    const mode = satp >> 60n;
    if (this.priv === 3 || mode === 0n) return va;
    if (mode !== 8n) throw { pageFault: true, cause: access === 0 ? 12 : access === 1 ? 13 : 15, addr: va };
    const fault = () => { throw { pageFault: true, cause: access === 0 ? 12 : access === 1 ? 13 : 15, addr: va }; };
    const mstatus = this.csrs.get(CSR.mstatus) ?? 0n;
    const sum = ((mstatus >> 18n) & 1n) === 1n;
    let ppn = satp & ((1n << 44n) - 1n);
    let phys = 0n;
    for (let level = 2; level >= 0; level--) {
      const idx = Number((va >> BigInt(12 + level * 9)) & 0x1ffn);
      const pteAddr = (ppn << 12n) + BigInt(idx * 8);
      let pte;
      try { pte = BigInt(this.machine.readMem(pteAddr, 8)); } catch { fault(); }
      const v = pte & 1n, r = (pte >> 1n) & 1n, w = (pte >> 2n) & 1n, x = (pte >> 3n) & 1n;
      const u = (pte >> 4n) & 1n, a = (pte >> 6n) & 1n, d = (pte >> 7n) & 1n;
      if (!v || (w && !r)) fault();
      const isLeaf = r || w || x;
      if (access === 0 && !x) { if (!isLeaf) continue; fault(); }
      if (access === 1 && !r) { if (!isLeaf) continue; fault(); }
      if (access === 2 && !w) { if (!isLeaf) continue; fault(); }
      if (this.priv === 0 && !u) fault();
      if (this.priv === 1 && u && access !== 0 && !sum) fault();
      if (this.priv === 1 && u && access === 0) fault();
      if (!a) fault();
      if (access === 2 && !d) fault();
      if (isLeaf) {
        const pageMask = (1n << BigInt(12 + level * 9)) - 1n;
        const leafPpn = (pte >> 10n) & ((1n << 44n) - 1n);
        // Misaligned superpage check: low PPN bits below leaf level must be 0.
        const lowBits = (1n << BigInt(level * 9)) - 1n;
        if ((leafPpn & lowBits) !== 0n) fault();
        phys = ((leafPpn << 12n) & ~pageMask) | (va & pageMask);
        return phys;
      }
      ppn = (pte >> 10n) & ((1n << 44n) - 1n);
    }
    fault();
  }

  step() {
    if (this.halted) return false;
    if (this.machine.syncInterrupts) this.machine.syncInterrupts(this);
    const irq = this.pendingInterrupt();
    if (irq) { this.enterTrap(INT_HI | BigInt(irq), 0n); return true; }
    const pc = this.pc;
    let insn;
    try {
      const physPc = (this.priv === 3 || (((this.csrs.get(CSR.satp) ?? 0n) >> 60n) === 0n)) ? pc : this.translate(pc, 0);
      insn = this.machine.readMem(physPc, 4);
    } catch (e) {
      this.pc = pc;
      if (e && e.pageFault) this.trap(e.cause, e.addr);
      else this.trap(1, pc); // instruction access fault
      return true;
    }
    this.instret++;
    const w = Number(u32(BigInt(insn)));
    if ((w & 3) !== 3) { // 16-bit compressed encoding: not in RV64IMA scope
      this.pc = pc; this.trap(2, BigInt(w & 0xffff)); return true;
    }
    const opcode = w & 0x7f;
    const rd = (w >> 7) & 0x1f;
    const funct3 = (w >> 12) & 7;
    const rs1 = (w >> 15) & 0x1f;
    const rs2 = (w >> 20) & 0x1f;
    const funct7 = (w >> 25) & 0x7f;
    const a = this.getReg(rs1);
    const b = this.getReg(rs2);
    const imm = IMM12[(w >> 20) & 0xfff];
    const immS = IMM12[(((w >> 25) << 5) | ((w >> 7) & 0x1f)) & 0xfff];
    const immB = (() => {
      let v = ((w >> 31) << 12) | (((w >> 7) & 1) << 11) | (((w >> 25) & 0x3f) << 5) | (((w >> 8) & 0xf) << 1);
      return BigInt(v | ((v & 0x1000) ? ~0x1fff : 0));
    })();
    const immU = BigInt(w & 0xfffff000) << 32n >> 32n; // sign-extended 32-bit U-imm
    const immJ = (() => {
      let v = ((w >> 31) << 20) | (((w >> 12) & 0xff) << 12) | (((w >> 20) & 1) << 11) | (((w >> 21) & 0x3ff) << 1);
      return BigInt(v | ((v & 0x100000) ? ~0x1fffff : 0));
    })();

    let nextPc = u64(pc + 4n);
    const illegal = () => { this.pc = pc; this.trap(2, BigInt(w)); };

    try {
      switch (opcode) {
        case 0x37: this.setReg(rd, immU); break; // LUI
        case 0x17: this.setReg(rd, pc + immU); break; // AUIPC
        case 0x6f: this.setReg(rd, pc + 4n); nextPc = u64(pc + immJ); break; // JAL
        case 0x67: { // JALR
          if (funct3 !== 0) { illegal(); return true; }
          this.setReg(rd, pc + 4n); nextPc = u64((a + imm) & ~1n); break;
        }
        case 0x63: { // branches
          const ua = u64(a), ub = u64(b);
          let take;
          switch (funct3) {
            case 0: take = a === b; break;
            case 1: take = a !== b; break;
            case 4: take = a < b; break;
            case 5: take = a >= b; break;
            case 6: take = ua < ub; break;
            case 7: take = ua >= ub; break;
            default: illegal(); return true;
          }
          if (take) nextPc = u64(pc + immB);
          break;
        }
        case 0x03: { // loads
          const addr = this.translate(u64(a + imm), 1); let v;
          switch (funct3) {
            case 0: v = sext(BigInt(this.machine.readMem(addr, 1) & 0xffn), 8); break;
            case 1: v = sext(BigInt(this.machine.readMem(addr, 2)), 16); break;
            case 2: v = sext(BigInt(this.machine.readMem(addr, 4) & 0xffffffffn), 32); break;
            case 3: v = BigInt(this.machine.readMem(addr, 8)); break;
            case 4: v = BigInt(this.machine.readMem(addr, 1) & 0xffn); break;
            case 5: v = BigInt(this.machine.readMem(addr, 2) & 0xffffn); break;
            case 6: v = BigInt(this.machine.readMem(addr, 4) & 0xffffffffn); break;
            default: illegal(); return true;
          }
          this.setReg(rd, v); break;
        }
        case 0x23: { // stores
          const addr = this.translate(u64(a + immS), 2); const val = u64(b);
          if (funct3 === 0) this.machine.writeMem(addr, 1, val);
          else if (funct3 === 1) this.machine.writeMem(addr, 2, val & 0xffffn);
          else if (funct3 === 2) this.machine.writeMem(addr, 4, val & 0xffffffffn);
          else if (funct3 === 3) this.machine.writeMem(addr, 8, val);
          else { illegal(); return true; }
          break;
        }
        case 0x13: { // OP-IMM
          const sh = BigInt((w >> 20) & 0x3f);
          switch (funct3) {
            case 0: this.setReg(rd, a + imm); break;
            case 2: this.setReg(rd, a < imm ? 1n : 0n); break;
            case 3: this.setReg(rd, u64(a) < u64(imm) ? 1n : 0n); break;
            case 4: this.setReg(rd, a ^ imm); break;
            case 6: this.setReg(rd, a | imm); break;
            case 7: this.setReg(rd, a & imm); break;
            case 1: this.setReg(rd, s64(a << sh)); break;
            case 5: this.setReg(rd, ((w >> 30) & 1) ? (a >> sh) : s64(u64(a) >> sh)); break;
            default: illegal(); return true;
          }
          break;
        }
        case 0x1b: { // OP-IMM-32
          const aw = s32(a); const sh = BigInt((w >> 20) & 0x1f);
          switch (funct3) {
            case 0: this.setReg(rd, sext(aw + BigInt(w >> 20 << 20 >> 20), 32)); break;
            case 1: this.setReg(rd, sext(aw << sh, 32)); break;
            case 5: this.setReg(rd, sext(((w >> 30) & 1) ? (aw >> sh) : u32(aw) >> sh, 32)); break;
            default: illegal(); return true;
          }
          break;
        }
        case 0x33: { // OP / M
          if (funct7 === 1) { // M extension
            const ua = u64(a), ub = u64(b), sa = s64(a), sb = s64(b);
            switch (funct3) {
              case 0: this.setReg(rd, sa * sb); break;
              case 1: this.setReg(rd, (sa * sb) >> 64n); break;
              case 2: this.setReg(rd, (sa * BigInt(ub)) >> 64n); break;
              case 3: this.setReg(rd, (ua * ub) >> 64n); break;
              case 4: this.setReg(rd, sb === 0n ? -1n : sa === -(1n << 63n) && sb === -1n ? sa : sa / sb); break;
              case 5: this.setReg(rd, ub === 0n ? u64(-1n) : ua / ub); break;
              case 6: this.setReg(rd, sb === 0n ? sa : sa === -(1n << 63n) && sb === -1n ? 0n : sa % sb); break;
              case 7: this.setReg(rd, ub === 0n ? ua : ua % ub); break;
            }
          } else if (funct7 === 0 || funct7 === 0x20) {
            const sub = funct7 === 0x20;
            switch (funct3) {
              case 0: this.setReg(rd, sub ? a - b : a + b); break;
              case 1: this.setReg(rd, s64(a << (b & 63n))); break;
              case 2: this.setReg(rd, a < b ? 1n : 0n); break;
              case 3: this.setReg(rd, u64(a) < u64(b) ? 1n : 0n); break;
              case 4: this.setReg(rd, a ^ b); break;
              case 5: this.setReg(rd, sub ? (a >> (b & 63n)) : s64(u64(a) >> (b & 63n))); break;
              case 6: this.setReg(rd, a | b); break;
              case 7: this.setReg(rd, a & b); break;
            }
          } else { illegal(); return true; }
          break;
        }
        case 0x3b: { // OP-32
          const aw = s32(a), bw = s32(b);
          if (funct7 === 1) {
            switch (funct3) {
              case 0: this.setReg(rd, sext(aw * bw, 32)); break;
              case 4: this.setReg(rd, sext(bw === 0n ? -1n : aw === -(1n << 31n) && bw === -1n ? aw : aw / bw, 32)); break;
              case 5: this.setReg(rd, sext(ub32(aw) / (bw === 0n ? 0xffffffffn : ub32(bw)), 32)); break;
              case 6: this.setReg(rd, sext(bw === 0n ? aw : aw % bw, 32)); break;
              case 7: this.setReg(rd, sext(ub32(aw) % (bw === 0n ? 0xffffffffn : ub32(bw)), 32)); break;
              default: illegal(); return true;
            }
          } else if (funct7 === 0 || funct7 === 0x20) {
            const sub = funct7 === 0x20;
            switch (funct3) {
              case 0: this.setReg(rd, sext(sub ? aw - bw : aw + bw, 32)); break;
              case 1: this.setReg(rd, sext(aw << (b & 31n), 32)); break;
              case 5: this.setReg(rd, sext(sub ? aw >> (b & 31n) : ub32(aw) >> (b & 31n), 32)); break;
              case 7: this.setReg(rd, sext(aw & bw, 32)); break;
              case 6: this.setReg(rd, sext(aw | bw, 32)); break;
              case 4: this.setReg(rd, sext(aw ^ bw, 32)); break;
              default: illegal(); return true;
            }
          } else { illegal(); return true; }
          break;
        }
        case 0x73: { // SYSTEM
          if (funct3 === 0) {
            const imm12 = (w >> 20) & 0xfff;
            if (imm12 === 0) { this.pc = pc; this.trap(this.priv === 3 ? 11 : this.priv === 1 ? 9 : 8, 0n); return true; } // ECALL
            if (imm12 === 1) { this.pc = pc; this.trap(3, 0n); return true; } // EBREAK
            if (imm12 === 0x302) { // MRET
              const ms = this.csrs.get(CSR.mstatus) ?? 0n;
              const mpp = Number((ms >> 11n) & 3n);
              let nm = ms & ~((3n<<11n)|(1n<<7n)|(1n<<3n));
              nm |= ((ms >> 7n) & 1n) << 3n; nm |= (1n << 7n);
              this.csrs.set(CSR.mstatus, nm);
              this.priv = mpp; nextPc = this.readCsr(CSR.mepc);
            } else if (imm12 === 0x102) { // SRET
              const ms = this.csrs.get(CSR.mstatus) ?? 0n;
              const spp = Number((ms >> 8n) & 1n);
              let nm = ms & ~((1n<<8n)|(1n<<5n)|(1n<<1n));
              nm |= ((ms >> 5n) & 1n) << 1n; nm |= (1n << 5n);
              this.csrs.set(CSR.mstatus, nm);
              this.priv = spp; nextPc = this.readCsr(CSR.sepc);
            }
            else if (imm12 === 0x120) { /* SFENCE.VMA: no TLB cache modelled, translation is per-access */ }
            else if (imm12 === 0x7b2) { /* DRET: treat as nop */ }
            else if (imm12 === 0x105) { /* WFI: nop */ }
            else { illegal(); return true; }
          } else {
            const csr = (w >> 20) & 0xfff;
            if (csr >= 0x300 && csr <= 0x3ff && this.priv < 3) { illegal(); return true; }
            if (csr >= 0x100 && csr <= 0x1ff && this.priv < 1) { illegal(); return true; }
            const old = this.readCsr(csr);
            let operand;
            if (funct3 === 1 || funct3 === 2 || funct3 === 3) operand = a;
            else operand = BigInt(rs1);
            let val = old;
            if (funct3 === 1 || funct3 === 5) val = operand;
            else if (funct3 === 2 || funct3 === 6) val = old | operand;
            else if (funct3 === 3 || funct3 === 7) val = old & ~operand;
            else { illegal(); return true; }
            const write = funct3 === 1 || funct3 === 5 || ((funct3 === 2 || funct3 === 3 || funct3 === 6 || funct3 === 7) && rs1 !== 0);
            if (write) this.writeCsr(csr, val);
            this.setReg(rd, old);
          }
          break;
        }
        case 0x0f: break; // FENCE / FENCE.I: nop (no caches modelled)
        case 0x2f: { // AMO / LR / SC (funct7>>2: ADD=0 SWAP=1 LR=2 SC=3 XOR=4 OR=8 AND=12 MIN=16 MAX=20 MINU=24 MAXU=28)
          const va = u64(a);
          const isW = funct3 === 2, isD = funct3 === 3;
          if (!isW && !isD) { illegal(); return true; }
          const size = isW ? 4 : 8;
          const mask = isW ? 0xffffffffn : u64(-1n);
          const op = funct7 >> 2;
          const addr = this.translate(va, op === 2 ? 1 : 2);
          if (op === 2) { // LR
            if (rs2 !== 0) { illegal(); return true; }
            const v = this.machine.readMem(addr, size) & mask;
            this.reservation = addr;
            this.setReg(rd, sext(v, isW ? 32 : 64));
          } else if (op === 3) { // SC
            const ok = this.reservation === addr;
            if (ok) this.machine.writeMem(addr, size, u64(b) & mask);
            this.reservation = null;
            this.setReg(rd, ok ? 0n : 1n);
          } else {
            const cur = this.machine.readMem(addr, size) & mask;
            const src = u64(b) & mask;
            let nv;
            switch (op) {
              case 0: nv = (cur + src) & mask; break;
              case 1: nv = src; break;
              case 4: nv = cur ^ src; break;
              case 8: nv = cur | src; break;
              case 12: nv = cur & src; break;
              case 16: nv = (sext(cur, isW ? 32 : 64) < sext(src, isW ? 32 : 64)) ? cur : src; break;
              case 20: nv = (sext(cur, isW ? 32 : 64) > sext(src, isW ? 32 : 64)) ? cur : src; break;
              case 24: nv = cur < src ? cur : src; break;
              case 28: nv = cur > src ? cur : src; break;
              default: illegal(); return true;
            }
            this.machine.writeMem(addr, size, nv);
            this.setReg(rd, sext(cur, isW ? 32 : 64));
            this.reservation = null;
          }
          break;
        }
        default:
          illegal(); return true;
      }
    } catch (e) {
      if (e instanceof Trap) { this.pc = pc; this.trap(e.cause, e.tval); return true; }
      if (e && e.pageFault) { this.pc = pc; this.trap(e.cause, e.addr ?? pc); return true; }
      // Memory access faults from the machine layer carry a cause tag.
      if (e && e.accessFault) { this.pc = pc; this.trap(e.cause, e.addr ?? pc); return true; }
      throw e;
    }
    this.pc = nextPc;
    return true;
  }
}

function ub32(x) { return u64(BigInt.asUintN(32, x)); }
