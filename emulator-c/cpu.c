#include "riscv.h"
#include <stdio.h>

void cpu_reset(Cpu *c) {
    for (int i = 0; i < 32; i++) { c->x[i] = 0; c->f[i] = 0; }
    c->pc = RAM_BASE;
    c->instret = 0;
    c->priv = PRIV_M;
    c->halted = 0;
    c->pending_exit_batch = 0;
    c->exit_code = 0;
    c->lr_valid = 0;
    c->trap_raised = 0;
    c->mstatus = (2ULL << MSTATUS_UXL_SH) | (2ULL << MSTATUS_SXL_SH) | MSTATUS_FS;
    c->mie = c->mip = c->medeleg = c->mideleg = 0;
    c->mtvec = c->mscratch = c->mepc = c->mcause = c->mtval = 0;
    c->mcounteren = c->menvcfg = 0;
    c->stvec = c->sscratch = c->sepc = c->scause = c->stval = c->satp = 0;
    c->scounteren = c->senvcfg = 0;
    c->fcsr = 0;
    tlb_flush_all(c);
}

void cpu_raise_trap(Cpu *c, uint64_t cause, uint64_t tval) {
    c->trap_raised = 1;
    c->trap_cause = cause;
    c->trap_tval = tval;
}

void cpu_enter_trap(Machine *m, uint64_t cause, uint64_t tval) {
    Cpu *c = &m->cpu;
    bool is_int = (cause & CAUSE_INT_BIT) != 0;
    uint32_t code = (uint32_t)(cause & 0x3FFULL);
    uint64_t deleg = is_int ? c->mideleg : c->medeleg;
    bool delegated = (c->priv < PRIV_M) && (((deleg >> code) & 1ULL) != 0);

    if (c->trace_traps > 0) {
        c->trace_traps--;
        fprintf(stderr, "[TRAP] priv=%u %s=%u pc=0x%llx tval=0x%llx satp=0x%llx -> %s\n",
                c->priv, is_int ? "irq" : "exc", code,
                (unsigned long long)c->pc, (unsigned long long)tval,
                (unsigned long long)c->satp, delegated ? "S" : "M");
    }

    c->lr_valid = 0;
    c->code_ptr = NULL;

    if (delegated) {
        uint64_t sie = (c->mstatus & MSTATUS_SIE) ? 1ULL : 0ULL;
        c->mstatus = (c->mstatus & ~(MSTATUS_SPP | MSTATUS_SPIE | MSTATUS_SIE))
                   | ((uint64_t)c->priv << 8)
                   | (sie << 5);
        c->sepc = c->pc;
        c->scause = cause;
        c->stval = tval;
        c->priv = PRIV_S;
        uint64_t base = c->stvec & ~3ULL;
        if (is_int && (c->stvec & 3ULL) == 1ULL) base += (uint64_t)code * 4ULL;
        c->pc = base;
    } else {
        uint64_t mie = (c->mstatus & MSTATUS_MIE) ? 1ULL : 0ULL;
        c->mstatus = (c->mstatus & ~(MSTATUS_MPP | MSTATUS_MPIE | MSTATUS_MIE))
                   | ((uint64_t)c->priv << MSTATUS_MPP_SH)
                   | (mie << 7);
        c->mepc = c->pc;
        c->mcause = cause;
        c->mtval = tval;
        c->priv = PRIV_M;
        if (c->mtvec == 0) {
            c->halted = 1;
            c->exit_code = 1;
            return;
        }
        uint64_t base = c->mtvec & ~3ULL;
        if (is_int && (c->mtvec & 3ULL) == 1ULL) base += (uint64_t)code * 4ULL;
        c->pc = base;
    }
}

static inline int pending_irq(const Cpu *c) {
    uint64_t pending = c->mip & c->mie;
    if (!pending) return 0;
    static const int order[6] = {11, 3, 7, 9, 5, 1}; /* MEI, MSI, MTI, SEI, STI, SSI */
    for (int i = 0; i < 6; i++) {
        int code = order[i];
        if (!((pending >> code) & 1ULL)) continue;
        bool deleg = ((c->mideleg >> code) & 1ULL) != 0;
        if (deleg) {
            if (c->priv < PRIV_S) return code;
            if (c->priv == PRIV_S && (c->mstatus & MSTATUS_SIE)) return code;
        } else {
            if (c->priv < PRIV_M) return code;
            if (c->priv == PRIV_M && (c->mstatus & MSTATUS_MIE)) return code;
        }
    }
    return 0;
}

static inline int64_t sext(uint64_t v, int bits) {
    int sh = 64 - bits;
    return (int64_t)(v << sh) >> sh;
}

uint32_t rv64_run_batch(Machine *m, uint32_t max_cycles) {
    Cpu *c = &m->cpu;
    uint32_t ran = 0;

    while (ran < max_cycles && !c->halted) {
        machine_sync_interrupts(m);
        int irq = pending_irq(c);
        if (irq) {
            cpu_enter_trap(m, CAUSE_INT_BIT | (uint64_t)irq, 0);
            ran++;
            continue;
        }

        c->pending_exit_batch = 0;
        uint32_t inner_limit = max_cycles - ran;
        if (inner_limit > 256) inner_limit = 256;

        for (uint32_t inner = 0; inner < inner_limit && !c->halted && !c->pending_exit_batch; inner++) {
            uint64_t pc = c->pc;
            uint32_t w = 0;
            int insn_len = 4;

            /* Fast sequential fetch within current 4 KiB code page */
            if (__builtin_expect((pc & ~0xFFFULL) == c->code_va_page && (pc & 0xFFFULL) <= 0xFFCULL && c->code_ptr != NULL, 1)) {
                uint16_t lo = *(const uint16_t *)(c->code_host_base + pc);
                if ((lo & 3) != 3) {
                    w = lo;
                    insn_len = 2;
                } else {
                    w = (uint32_t)lo | ((uint32_t)(*(const uint16_t *)(c->code_host_base + pc + 2)) << 16);
                    insn_len = 4;
                }
            } else {
                if (!mem_fetch_slow(m, pc, &w, &insn_len)) {
                    cpu_enter_trap(m, c->trap_cause, c->trap_tval);
                    c->trap_raised = 0;
                    ran++;
                    break;
                }
            }

            c->instret++;
            ran++;

            if (insn_len == 2) {
                uint32_t expanded = rvc_expand((uint16_t)w);
                if (expanded == 0) {
                    cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w & 0xFFFFU);
                    break;
                }
                w = expanded;
            }

            uint32_t op = w & 0x7F;
            uint32_t rd = (w >> 7) & 0x1F;
            uint32_t f3 = (w >> 12) & 7;
            uint32_t rs1 = (w >> 15) & 0x1F;
            uint32_t rs2 = (w >> 20) & 0x1F;
            uint32_t f7 = (w >> 25) & 0x7F;
            uint64_t a = c->x[rs1];
            uint64_t b = c->x[rs2];
            uint64_t next_pc = pc + (uint64_t)insn_len;

            switch (op) {
                case 0x37: /* LUI */
                    if (rd) c->x[rd] = (uint64_t)(int64_t)(int32_t)(w & 0xFFFFF000U);
                    break;
                case 0x17: /* AUIPC */
                    if (rd) c->x[rd] = pc + (uint64_t)(int64_t)(int32_t)(w & 0xFFFFF000U);
                    break;
                case 0x6F: { /* JAL */
                    int32_t imm = (int32_t)(((w & 0x80000000U) ? 0xFFF00000U : 0U)
                                | (w & 0x000FF000U)
                                | ((w >> 9) & 0x00000800U)
                                | ((w >> 20) & 0x000007FEU));
                    if (rd) c->x[rd] = next_pc;
                    next_pc = pc + (uint64_t)(int64_t)imm;
                    break;
                }
                case 0x67: { /* JALR */
                    if (f3 != 0) { cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w); goto batch_break; }
                    int64_t imm = (int32_t)w >> 20;
                    uint64_t target = (a + (uint64_t)imm) & ~1ULL;
                    if (rd) c->x[rd] = next_pc;
                    next_pc = target;
                    break;
                }
                case 0x63: { /* BRANCH */
                    bool take = false;
                    switch (f3) {
                        case 0: take = (a == b); break;
                        case 1: take = (a != b); break;
                        case 4: take = ((int64_t)a < (int64_t)b); break;
                        case 5: take = ((int64_t)a >= (int64_t)b); break;
                        case 6: take = (a < b); break;
                        case 7: take = (a >= b); break;
                        default: cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w); goto batch_break;
                    }
                    if (take) {
                        int32_t imm = (int32_t)(((w & 0x80000000U) ? 0xFFFFF000U : 0U)
                                    | ((w << 4) & 0x00000800U)
                                    | ((w >> 20) & 0x000007E0U)
                                    | ((w >> 7) & 0x0000001EU));
                        next_pc = pc + (uint64_t)(int64_t)imm;
                    }
                    break;
                }
                case 0x03: { /* LOAD */
                    int64_t imm = (int32_t)w >> 20;
                    uint64_t va = a + (uint64_t)imm;
                    uint64_t v = 0;
                    int sz = (f3 & 3) == 0 ? 1 : (f3 & 3) == 1 ? 2 : (f3 & 3) == 2 ? 4 : 8;
                    if (f3 == 7) { cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w); goto batch_break; }
                    if (!mem_read(m, va, sz, &v)) {
                        cpu_enter_trap(m, c->trap_cause, c->trap_tval);
                        c->trap_raised = 0;
                        goto batch_break;
                    }
                    if (rd) {
                        switch (f3) {
                            case 0: c->x[rd] = (uint64_t)sext(v, 8); break;
                            case 1: c->x[rd] = (uint64_t)sext(v, 16); break;
                            case 2: c->x[rd] = (uint64_t)sext(v, 32); break;
                            case 3: c->x[rd] = v; break;
                            case 4: c->x[rd] = v & 0xFFULL; break;
                            case 5: c->x[rd] = v & 0xFFFFULL; break;
                            case 6: c->x[rd] = v & 0xFFFFFFFFULL; break;
                        }
                    }
                    break;
                }
                case 0x23: { /* STORE */
                    int32_t imm = ((int32_t)(w & 0xFE000000U) >> 20) | (int32_t)((w >> 7) & 0x1F);
                    uint64_t va = a + (uint64_t)(int64_t)imm;
                    if (f3 > 3) { cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w); goto batch_break; }
                    int sz = 1 << f3;
                    if (!mem_write(m, va, sz, b)) {
                        cpu_enter_trap(m, c->trap_cause, c->trap_tval);
                        c->trap_raised = 0;
                        goto batch_break;
                    }
                    break;
                }
                case 0x13: { /* OP-IMM */
                    int64_t imm = (int32_t)w >> 20;
                    uint32_t sh = (w >> 20) & 0x3F;
                    uint64_t res = 0;
                    switch (f3) {
                        case 0: res = a + (uint64_t)imm; break;
                        case 2: res = ((int64_t)a < imm) ? 1 : 0; break;
                        case 3: res = (a < (uint64_t)imm) ? 1 : 0; break;
                        case 4: res = a ^ (uint64_t)imm; break;
                        case 6: res = a | (uint64_t)imm; break;
                        case 7: res = a & (uint64_t)imm; break;
                        case 1: res = a << sh; break;
                        case 5: res = ((w >> 30) & 1) ? (uint64_t)((int64_t)a >> sh) : (a >> sh); break;
                    }
                    if (rd) c->x[rd] = res;
                    break;
                }
                case 0x1B: { /* OP-IMM-32 */
                    int32_t imm = (int32_t)w >> 20;
                    uint32_t sh = (w >> 20) & 0x1F;
                    uint32_t aw = (uint32_t)a;
                    int32_t res = 0;
                    switch (f3) {
                        case 0: res = (int32_t)(aw + (uint32_t)imm); break;
                        case 1: res = (int32_t)(aw << sh); break;
                        case 5: res = ((w >> 30) & 1) ? ((int32_t)aw >> sh) : (int32_t)(aw >> sh); break;
                        default: cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w); goto batch_break;
                    }
                    if (rd) c->x[rd] = (uint64_t)(int64_t)res;
                    break;
                }
                case 0x33: { /* OP + M */
                    uint64_t res = 0;
                    if (f7 == 1) {
                        int64_t sa = (int64_t)a, sb = (int64_t)b;
                        switch (f3) {
                            case 0: res = (uint64_t)(sa * sb); break;
                            case 1: res = (uint64_t)(((__int128)sa * (__int128)sb) >> 64); break;
                            case 2: res = (uint64_t)(((__int128)sa * (unsigned __int128)b) >> 64); break;
                            case 3: res = (uint64_t)(((unsigned __int128)a * (unsigned __int128)b) >> 64); break;
                            case 4: res = (sb == 0) ? ~0ULL : (sa == INT64_MIN && sb == -1) ? (uint64_t)sa : (uint64_t)(sa / sb); break;
                            case 5: res = (b == 0) ? ~0ULL : (a / b); break;
                            case 6: res = (sb == 0) ? a : (sa == INT64_MIN && sb == -1) ? 0 : (uint64_t)(sa % sb); break;
                            case 7: res = (b == 0) ? a : (a % b); break;
                        }
                    } else if (f7 == 0 || f7 == 0x20) {
                        bool sub = (f7 == 0x20);
                        uint32_t sh = b & 0x3F;
                        switch (f3) {
                            case 0: res = sub ? (a - b) : (a + b); break;
                            case 1: res = a << sh; break;
                            case 2: res = ((int64_t)a < (int64_t)b) ? 1 : 0; break;
                            case 3: res = (a < b) ? 1 : 0; break;
                            case 4: res = a ^ b; break;
                            case 5: res = sub ? (uint64_t)((int64_t)a >> sh) : (a >> sh); break;
                            case 6: res = a | b; break;
                            case 7: res = a & b; break;
                        }
                    } else { cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w); goto batch_break; }
                    if (rd) c->x[rd] = res;
                    break;
                }
                case 0x3B: { /* OP-32 + M32 */
                    uint32_t aw = (uint32_t)a, bw = (uint32_t)b;
                    int32_t res = 0;
                    if (f7 == 1) {
                        int32_t sa = (int32_t)aw, sb = (int32_t)bw;
                        switch (f3) {
                            case 0: res = (int32_t)((uint32_t)sa * (uint32_t)sb); break;
                            case 4: res = (sb == 0) ? -1 : (sa == INT32_MIN && sb == -1) ? sa : (sa / sb); break;
                            case 5: res = (bw == 0) ? -1 : (int32_t)(aw / bw); break;
                            case 6: res = (sb == 0) ? sa : (sa == INT32_MIN && sb == -1) ? 0 : (sa % sb); break;
                            case 7: res = (bw == 0) ? (int32_t)aw : (int32_t)(aw % bw); break;
                            default: cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w); goto batch_break;
                        }
                    } else if (f7 == 0 || f7 == 0x20) {
                        bool sub = (f7 == 0x20);
                        uint32_t sh = b & 0x1F;
                        switch (f3) {
                            case 0: res = sub ? (int32_t)(aw - bw) : (int32_t)(aw + bw); break;
                            case 1: res = (int32_t)(aw << sh); break;
                            case 5: res = sub ? ((int32_t)aw >> sh) : (int32_t)(aw >> sh); break;
                            default: cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w); goto batch_break;
                        }
                    } else { cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w); goto batch_break; }
                    if (rd) c->x[rd] = (uint64_t)(int64_t)res;
                    break;
                }
                case 0x0F: /* FENCE / FENCE.I */
                    break;
                case 0x2F: { /* ATOMIC (A) */
                    if (f3 != 2 && f3 != 3) { cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w); goto batch_break; }
                    int sz = (f3 == 2) ? 4 : 8;
                    uint64_t mask = (sz == 4) ? 0xFFFFFFFFULL : ~0ULL;
                    uint32_t amo = f7 >> 2;
                    if (amo == 2) { /* LR */
                        if (rs2 != 0) { cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w); goto batch_break; }
                        uint64_t v = 0;
                        if (!mem_read(m, a, sz, &v)) { cpu_enter_trap(m, c->trap_cause, c->trap_tval); c->trap_raised = 0; goto batch_break; }
                        c->lr_addr = a;
                        c->lr_valid = 1;
                        if (rd) c->x[rd] = (sz == 4) ? (uint64_t)sext(v, 32) : v;
                    } else if (amo == 3) { /* SC */
                        bool ok = c->lr_valid && (c->lr_addr == a);
                        c->lr_valid = 0;
                        if (ok) {
                            if (!mem_write(m, a, sz, b & mask)) { cpu_enter_trap(m, c->trap_cause, c->trap_tval); c->trap_raised = 0; goto batch_break; }
                        }
                        if (rd) c->x[rd] = ok ? 0 : 1;
                    } else {
                        uint64_t cur = 0;
                        if (!mem_read(m, a, sz, &cur)) { cpu_enter_trap(m, c->trap_cause, c->trap_tval); c->trap_raised = 0; goto batch_break; }
                        uint64_t src = b & mask;
                        uint64_t nv = cur;
                        switch (amo) {
                            case 0:  nv = (cur + src) & mask; break;
                            case 1:  nv = src; break;
                            case 4:  nv = cur ^ src; break;
                            case 8:  nv = cur | src; break;
                            case 12: nv = cur & src; break;
                            case 16: nv = (sz == 4) ? (((int32_t)cur < (int32_t)src) ? cur : src) : (((int64_t)cur < (int64_t)src) ? cur : src); break;
                            case 20: nv = (sz == 4) ? (((int32_t)cur > (int32_t)src) ? cur : src) : (((int64_t)cur > (int64_t)src) ? cur : src); break;
                            case 24: nv = (cur < src) ? cur : src; break;
                            case 28: nv = (cur > src) ? cur : src; break;
                            default: cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w); goto batch_break;
                        }
                        if (!mem_write(m, a, sz, nv)) { cpu_enter_trap(m, c->trap_cause, c->trap_tval); c->trap_raised = 0; goto batch_break; }
                        c->lr_valid = 0;
                        if (rd) c->x[rd] = (sz == 4) ? (uint64_t)sext(cur, 32) : cur;
                    }
                    break;
                }
                case 0x73: { /* SYSTEM */
                    if (f3 == 0) {
                        uint32_t imm12 = (w >> 20) & 0xFFF;
                        if (imm12 == 0) {
                            uint64_t cause = (c->priv == PRIV_M) ? CAUSE_MACHINE_ECALL : (c->priv == PRIV_S) ? CAUSE_SUPERVISOR_ECALL : CAUSE_USER_ECALL;
                            cpu_enter_trap(m, cause, 0);
                            goto batch_break;
                        } else if (imm12 == 1) {
                            cpu_enter_trap(m, CAUSE_BREAKPOINT, pc);
                            goto batch_break;
                        } else if (imm12 == 0x302) { /* MRET */
                            if (c->priv != PRIV_M) { cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w); goto batch_break; }
                            uint64_t ms = c->mstatus;
                            uint8_t mpp = (uint8_t)((ms & MSTATUS_MPP) >> MSTATUS_MPP_SH);
                            uint64_t mpie = (ms & MSTATUS_MPIE) ? 1ULL : 0ULL;
                            ms = (ms & ~(MSTATUS_MPP | MSTATUS_MIE | MSTATUS_MPIE)) | (mpie << 3) | MSTATUS_MPIE;
                            if (mpp != PRIV_M) ms &= ~MSTATUS_MPRV;
                            c->mstatus = ms;
                            c->priv = mpp;
                            next_pc = c->mepc;
                            tlb_flush_all(c);
                            c->pending_exit_batch = 1;
                        } else if (imm12 == 0x102) { /* SRET */
                            if (c->priv < PRIV_S) { cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w); goto batch_break; }
                            uint64_t ms = c->mstatus;
                            uint8_t spp = (uint8_t)((ms & MSTATUS_SPP) ? 1 : 0);
                            uint64_t spie = (ms & MSTATUS_SPIE) ? 1ULL : 0ULL;
                            ms = (ms & ~(MSTATUS_SPP | MSTATUS_SIE | MSTATUS_SPIE | MSTATUS_MPRV)) | (spie << 1) | MSTATUS_SPIE;
                            c->mstatus = ms;
                            c->priv = spp;
                            next_pc = c->sepc;
                            tlb_flush_all(c);
                            c->pending_exit_batch = 1;
                        } else if ((w & 0xFE007FFFU) == 0x12000073U) { /* SFENCE.VMA */
                            if (c->priv < PRIV_S) { cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w); goto batch_break; }
                            tlb_flush_all(c);
                        } else if (imm12 == 0x105) { /* WFI */
                            c->wfi_count++;
                            c->pc = next_pc;
                            machine_sync_interrupts(m);
                            if (pending_irq(c) == 0 && (c->mie & (MIP_MTIP | MIP_STIP)) != 0 && m->clint_mtimecmp != ~0ULL) {
                                uint64_t now = clint_mtime(m);
                                if (now < m->clint_mtimecmp) {
                                    m->clint_mtime_offset += (m->clint_mtimecmp - now);
                                }
                            }
                            c->pending_exit_batch = 1;
                            goto batch_break;
                        } else {
                            cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w);
                            goto batch_break;
                        }
                    } else {
                        uint32_t csr = (w >> 20) & 0xFFF;
                        uint64_t old = 0;
                        if (!csr_read(m, csr, &old)) { cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w); goto batch_break; }
                        uint64_t operand = (f3 <= 3) ? a : (uint64_t)rs1;
                        uint64_t val = old;
                        bool do_write = (f3 == 1 || f3 == 5 || rs1 != 0);
                        switch (f3) {
                            case 1: case 5: val = operand; break;
                            case 2: case 6: val = old | operand; break;
                            case 3: case 7: val = old & ~operand; break;
                            default: cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w); goto batch_break;
                        }
                        if (do_write && !csr_write(m, csr, val)) {
                            cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w);
                            goto batch_break;
                        }
                        if (rd) c->x[rd] = old;
                    }
                    break;
                }
                case 0x07: case 0x27: case 0x43: case 0x47: case 0x4B: case 0x4F: case 0x53:
                    if (!fpu_exec(m, w)) {
                        cpu_enter_trap(m, c->trap_cause, c->trap_tval);
                        c->trap_raised = 0;
                        goto batch_break;
                    }
                    break;
                default:
                    cpu_enter_trap(m, CAUSE_ILLEGAL_INSN, w);
                    goto batch_break;
            }
            c->pc = next_pc;
            continue;
        batch_break:
            break;
        }
    }
    return ran;
}
