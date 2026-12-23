#include "riscv.h"

#define SSTATUS_MASK (MSTATUS_SIE | MSTATUS_SPIE | MSTATUS_SPP | MSTATUS_FS | MSTATUS_SUM | MSTATUS_MXR | (3ULL << MSTATUS_UXL_SH) | MSTATUS_SD)
#define MSTATUS_WRITABLE (MSTATUS_SIE | MSTATUS_MIE | MSTATUS_SPIE | MSTATUS_MPIE | MSTATUS_SPP | MSTATUS_MPP | MSTATUS_FS | MSTATUS_MPRV | MSTATUS_SUM | MSTATUS_MXR)

/* RV64I M A C S U + F D */
#define MISA_VAL ((2ULL << 62) | (1ULL << 0) | (1ULL << 2) | (1ULL << 3) | (1ULL << 5) | (1ULL << 8) | (1ULL << 12) | (1ULL << 18) | (1ULL << 20))

static inline uint64_t update_sd(uint64_t ms) {
    if ((ms & MSTATUS_FS) == MSTATUS_FS) return ms | MSTATUS_SD;
    return ms & ~MSTATUS_SD;
}

bool csr_read(Machine *m, uint32_t csr, uint64_t *out) {
    Cpu *c = &m->cpu;
    uint32_t req_priv = (csr >> 8) & 3;
    if (c->priv < req_priv) return false;

    if (csr >= CSR_PMPCFG0 && csr < CSR_PMPCFG0 + 16) {
        *out = c->pmpcfg[csr - CSR_PMPCFG0];
        return true;
    }
    if (csr >= CSR_PMPADDR0 && csr < CSR_PMPADDR0 + 64) {
        *out = c->pmpaddr[csr - CSR_PMPADDR0];
        return true;
    }

    switch (csr) {
        case CSR_FFLAGS:   *out = c->fcsr & 0x1F; return true;
        case CSR_FRM:      *out = (c->fcsr >> 5) & 7; return true;
        case CSR_FCSR:     *out = c->fcsr & 0xFF; return true;
        case CSR_CYCLE:
        case CSR_INSTRET:
            if (c->priv < PRIV_M && !((c->mcounteren >> (csr & 31)) & 1)) return false;
            if (c->priv < PRIV_S && !((c->scounteren >> (csr & 31)) & 1)) return false;
            *out = c->instret;
            return true;
        case CSR_TIME:
            if (c->priv < PRIV_M && !((c->mcounteren >> 1) & 1)) return false;
            if (c->priv < PRIV_S && !((c->scounteren >> 1) & 1)) return false;
            *out = clint_mtime(m);
            return true;
        case CSR_MCYCLE:
        case CSR_MINSTRET: *out = c->instret; return true;

        case CSR_SSTATUS:  *out = update_sd(c->mstatus) & SSTATUS_MASK; return true;
        case CSR_SIE:      *out = c->mie & c->mideleg; return true;
        case CSR_STVEC:    *out = c->stvec; return true;
        case CSR_SCOUNTEREN: *out = c->scounteren; return true;
        case CSR_SENVCFG:  *out = c->senvcfg; return true;
        case CSR_SSCRATCH: *out = c->sscratch; return true;
        case CSR_SEPC:     *out = c->sepc; return true;
        case CSR_SCAUSE:   *out = c->scause; return true;
        case CSR_STVAL:    *out = c->stval; return true;
        case CSR_SIP:      *out = c->mip & c->mideleg; return true;
        case CSR_SATP:     *out = c->satp; return true;

        case CSR_MSTATUS:  *out = update_sd(c->mstatus); return true;
        case CSR_MISA:     *out = MISA_VAL; return true;
        case CSR_MEDELEG:  *out = c->medeleg; return true;
        case CSR_MIDELEG:  *out = c->mideleg; return true;
        case CSR_MIE:      *out = c->mie; return true;
        case CSR_MTVEC:    *out = c->mtvec; return true;
        case CSR_MCOUNTEREN: *out = c->mcounteren; return true;
        case CSR_MENVCFG:  *out = c->menvcfg; return true;
        case CSR_MSCRATCH: *out = c->mscratch; return true;
        case CSR_MEPC:     *out = c->mepc; return true;
        case CSR_MCAUSE:   *out = c->mcause; return true;
        case CSR_MTVAL:    *out = c->mtval; return true;
        case CSR_MIP:      *out = c->mip; return true;

        case CSR_MVENDORID:
        case CSR_MARCHID:
        case CSR_MIMPID:
        case CSR_MHARTID:  *out = 0; return true;

        /* Optional/extension/debug CSRs: return 0 cleanly */
        case 0x320: /* mcountinhibit */
        case 0x747: /* mseccfg */
        case 0x30C: /* mstateen0 */
        case 0x10C: /* sstateen0 */
            *out = 0; return true;
        default:
            /* Allow HPM counters 0x323..0x33F, 0xB03..0xB1F, 0xC03..0xC1F as 0 */
            if ((csr >= 0x323 && csr <= 0x33F) || (csr >= 0xB03 && csr <= 0xB1F) || (csr >= 0xC03 && csr <= 0xC1F)) {
                *out = 0;
                return true;
            }
            return false;
    }
}

bool csr_write(Machine *m, uint32_t csr, uint64_t val) {
    Cpu *c = &m->cpu;
    uint32_t req_priv = (csr >> 8) & 3;
    if (c->priv < req_priv) return false;
    if ((csr >> 10) == 3) return false; /* read-only CSR */

    if (csr >= CSR_PMPCFG0 && csr < CSR_PMPCFG0 + 16) {
        c->pmpcfg[csr - CSR_PMPCFG0] = val;
        return true;
    }
    if (csr >= CSR_PMPADDR0 && csr < CSR_PMPADDR0 + 64) {
        c->pmpaddr[csr - CSR_PMPADDR0] = val;
        return true;
    }

    switch (csr) {
        case CSR_FFLAGS:   c->fcsr = (c->fcsr & ~0x1FU) | (uint32_t)(val & 0x1F); return true;
        case CSR_FRM:      c->fcsr = (c->fcsr & ~0xE0U) | (uint32_t)((val & 7) << 5); return true;
        case CSR_FCSR:     c->fcsr = (uint32_t)(val & 0xFF); return true;

        case CSR_SSTATUS: {
            uint64_t smask = SSTATUS_MASK & MSTATUS_WRITABLE;
            c->mstatus = (c->mstatus & ~smask) | (val & smask);
            tlb_flush_all(c);
            c->pending_exit_batch = 1;
            return true;
        }
        case CSR_SIE: {
            uint64_t mask = c->mideleg;
            c->mie = (c->mie & ~mask) | (val & mask);
            c->pending_exit_batch = 1;
            return true;
        }
        case CSR_STVEC:    c->stvec = val & ~2ULL; return true;
        case CSR_SCOUNTEREN: c->scounteren = val; return true;
        case CSR_SENVCFG:  c->senvcfg = val & 1ULL; return true;
        case CSR_SSCRATCH: c->sscratch = val; return true;
        case CSR_SEPC:     c->sepc = val & ~1ULL; return true;
        case CSR_SCAUSE:   c->scause = val; return true;
        case CSR_STVAL:    c->stval = val; return true;
        case CSR_SIP:      c->mip = (c->mip & ~MIP_SSIP) | (val & MIP_SSIP); c->pending_exit_batch = 1; return true;
        case CSR_SATP: {
            uint64_t mode = val >> 60;
            if (mode == 0 || mode == 8) {
                c->satp = val;
                tlb_flush_all(c);
            }
            return true;
        }

        case CSR_MSTATUS: {
            c->mstatus = (c->mstatus & ~MSTATUS_WRITABLE) | (val & MSTATUS_WRITABLE);
            c->mstatus |= (2ULL << MSTATUS_UXL_SH) | (2ULL << MSTATUS_SXL_SH);
            tlb_flush_all(c);
            c->pending_exit_batch = 1;
            return true;
        }
        case CSR_MISA:     return true; /* WARL ignore */
        case CSR_MEDELEG:  c->medeleg = val & ~(1ULL << CAUSE_MACHINE_ECALL); return true;
        case CSR_MIDELEG:  c->mideleg = val & (MIP_SSIP | MIP_STIP | MIP_SEIP); return true;
        case CSR_MIE:      c->mie = val; c->pending_exit_batch = 1; return true;
        case CSR_MTVEC:    c->mtvec = val & ~2ULL; return true;
        case CSR_MCOUNTEREN: c->mcounteren = val; return true;
        case CSR_MENVCFG:  c->menvcfg = val; return true;
        case CSR_MSCRATCH: c->mscratch = val; return true;
        case CSR_MEPC:     c->mepc = val & ~1ULL; return true;
        case CSR_MCAUSE:   c->mcause = val; return true;
        case CSR_MTVAL:    c->mtval = val; return true;
        case CSR_MIP:      c->mip = (c->mip & ~(MIP_SSIP | MIP_STIP | MIP_SEIP)) | (val & (MIP_SSIP | MIP_STIP | MIP_SEIP)); c->pending_exit_batch = 1; return true;

        case 0x320:
        case 0x747:
        case 0x30C:
        case 0x10C:
            return true;
        default:
            if ((csr >= 0x323 && csr <= 0x33F) || (csr >= 0xB03 && csr <= 0xB1F)) return true;
            return false;
    }
}
