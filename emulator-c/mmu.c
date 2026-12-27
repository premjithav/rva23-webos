#include "riscv.h"
#include <string.h>

void tlb_flush_all(Cpu *c) {
    for (int i = 0; i < TLB_SIZE; i++) {
        c->tlb_read[i].vaddr = ~0ULL;
        c->tlb_write[i].vaddr = ~0ULL;
        c->tlb_code[i].vaddr = ~0ULL;
    }
    c->code_va_page = ~0ULL;
    c->code_ptr = NULL;
}

static inline bool is_ram(const Machine *m, uint64_t pa, uint64_t size) {
    if (pa < RAM_BASE) return false;
    uint64_t off = pa - RAM_BASE;
    return off <= m->ram_size && size <= (m->ram_size - off);
}

bool phys_read(Machine *m, uint64_t pa, int size, uint64_t *out) {
    if (is_ram(m, pa, (uint64_t)size)) {
        const uint8_t *p = m->ram + (pa - RAM_BASE);
        switch (size) {
            case 1: *out = *p; return true;
            case 2: { uint16_t v; memcpy(&v, p, 2); *out = v; return true; }
            case 4: { uint32_t v; memcpy(&v, p, 4); *out = v; return true; }
            case 8: { uint64_t v; memcpy(&v, p, 8); *out = v; return true; }
        }
        return false;
    }
    bool ok = false;
    *out = mmio_read(m, pa, size, &ok);
    return ok;
}

bool phys_write(Machine *m, uint64_t pa, int size, uint64_t val) {
    if (is_ram(m, pa, (uint64_t)size)) {
        uint8_t *p = m->ram + (pa - RAM_BASE);
        switch (size) {
            case 1: *p = (uint8_t)val; return true;
            case 2: { uint16_t v = (uint16_t)val; memcpy(p, &v, 2); return true; }
            case 4: { uint32_t v = (uint32_t)val; memcpy(p, &v, 4); return true; }
            case 8: { uint64_t v = val; memcpy(p, &v, 8); return true; }
        }
        return false;
    }
    return mmio_write(m, pa, size, val);
}

/* access: 0=exec, 1=load, 2=store */
static bool sv39_translate(Machine *m, uint64_t va, int access, uint64_t *pa_out) {
    Cpu *c = &m->cpu;
    uint8_t eff_priv = c->priv;
    if (access != 0 && eff_priv == PRIV_M && (c->mstatus & MSTATUS_MPRV)) {
        eff_priv = (uint8_t)((c->mstatus & MSTATUS_MPP) >> MSTATUS_MPP_SH);
    }
    uint64_t satp = c->satp;
    uint64_t mode = satp >> 60;
    if (eff_priv == PRIV_M || mode == 0) {
        *pa_out = va;
        return true;
    }
    uint64_t pf_cause = (access == 0) ? CAUSE_FETCH_PAGE_FAULT
                      : (access == 1) ? CAUSE_LOAD_PAGE_FAULT
                                      : CAUSE_STORE_PAGE_FAULT;
    if (mode != 8) {
        cpu_raise_trap(c, pf_cause, va);
        return false;
    }
    /* Sv39 canonical VA check: bits 63..39 must equal bit 38 */
    int64_t sva = (int64_t)(va << 25) >> 25;
    if ((uint64_t)sva != va) {
        cpu_raise_trap(c, pf_cause, va);
        return false;
    }

    bool sum = (c->mstatus & MSTATUS_SUM) != 0;
    bool mxr = (c->mstatus & MSTATUS_MXR) != 0;
    uint64_t ppn = satp & ((1ULL << 44) - 1);

    for (int level = 2; level >= 0; level--) {
        uint64_t idx = (va >> (12 + level * 9)) & 0x1FFULL;
        uint64_t pte_addr = (ppn << 12) + idx * 8;
        uint64_t pte = 0;
        if (!phys_read(m, pte_addr, 8, &pte)) {
            cpu_raise_trap(c, (access == 0) ? CAUSE_FAULT_FETCH : (access == 1) ? CAUSE_FAULT_LOAD : CAUSE_FAULT_STORE, va);
            return false;
        }
        uint64_t v = pte & 1ULL;
        uint64_t r = (pte >> 1) & 1ULL;
        uint64_t w = (pte >> 2) & 1ULL;
        uint64_t x = (pte >> 3) & 1ULL;
        uint64_t u = (pte >> 4) & 1ULL;
        uint64_t a = (pte >> 6) & 1ULL;
        uint64_t d = (pte >> 7) & 1ULL;
        if (!v || (w && !r)) {
            cpu_raise_trap(c, pf_cause, va);
            return false;
        }
        if (r || w || x) {
            /* Leaf PTE */
            if (access == 0 && !x) { cpu_raise_trap(c, pf_cause, va); return false; }
            if (access == 1 && !(r || (mxr && x))) { cpu_raise_trap(c, pf_cause, va); return false; }
            if (access == 2 && !w) { cpu_raise_trap(c, pf_cause, va); return false; }
            if (eff_priv == PRIV_U && !u) { cpu_raise_trap(c, pf_cause, va); return false; }
            if (eff_priv == PRIV_S && u && (access == 0 || !sum)) { cpu_raise_trap(c, pf_cause, va); return false; }
            if (!a || (access == 2 && !d)) { cpu_raise_trap(c, pf_cause, va); return false; }

            uint64_t leaf_ppn = (pte >> 10) & ((1ULL << 44) - 1);
            uint64_t low_mask = (1ULL << (level * 9)) - 1;
            if ((leaf_ppn & low_mask) != 0) {
                cpu_raise_trap(c, pf_cause, va);
                return false;
            }
            uint64_t page_mask = (1ULL << (12 + level * 9)) - 1;
            *pa_out = ((leaf_ppn << 12) & ~page_mask) | (va & page_mask);
            return true;
        }
        ppn = (pte >> 10) & ((1ULL << 44) - 1);
    }
    cpu_raise_trap(c, pf_cause, va);
    return false;
}

static void tlb_insert(Machine *m, TlbEntry *table, uint64_t va_page, uint64_t pa_page) {
    if (!is_ram(m, pa_page, 4096)) return;
    /* Only cache in TLB when MPRV is off, so M-mode MPRV accesses never pollute S/U TLB */
    if (m->cpu.mstatus & MSTATUS_MPRV) return;
    TlbEntry *e = &table[(va_page >> 12) & (TLB_SIZE - 1)];
    e->vaddr = va_page;
    e->host = (uintptr_t)(m->ram + (pa_page - RAM_BASE)) - (uintptr_t)va_page;
}

bool mem_read_slow(Machine *m, uint64_t va, int size, uint64_t *out) {
    if ((va & (uint64_t)(size - 1)) != 0) {
        /* Handle unaligned RAM/virtual access byte-by-byte (RISC-V unaligned support) */
        uint64_t v = 0;
        for (int i = 0; i < size; i++) {
            uint64_t b = 0;
            if (!mem_read_slow(m, va + (uint64_t)i, 1, &b)) return false;
            v |= (b << (i * 8));
        }
        *out = v;
        return true;
    }
    uint64_t pa = 0;
    if (!sv39_translate(m, va, 1, &pa)) return false;
    if (!phys_read(m, pa, size, out)) {
        cpu_raise_trap(&m->cpu, CAUSE_FAULT_LOAD, va);
        return false;
    }
    tlb_insert(m, m->cpu.tlb_read, va & ~0xFFFULL, pa & ~0xFFFULL);
    return true;
}

bool mem_write_slow(Machine *m, uint64_t va, int size, uint64_t val) {
    if ((va & (uint64_t)(size - 1)) != 0) {
        for (int i = 0; i < size; i++) {
            if (!mem_write_slow(m, va + (uint64_t)i, 1, (val >> (i * 8)) & 0xFF)) return false;
        }
        return true;
    }
    uint64_t pa = 0;
    if (!sv39_translate(m, va, 2, &pa)) return false;
    if (!phys_write(m, pa, size, val)) {
        cpu_raise_trap(&m->cpu, CAUSE_FAULT_STORE, va);
        return false;
    }
    tlb_insert(m, m->cpu.tlb_write, va & ~0xFFFULL, pa & ~0xFFFULL);
    return true;
}

bool mem_fetch_slow(Machine *m, uint64_t va, uint32_t *out_insn, int *out_len) {
    if (va & 1ULL) {
        cpu_raise_trap(&m->cpu, CAUSE_MISALIGNED_FETCH, va);
        return false;
    }
    uint64_t va_page = va & ~0xFFFULL;
    TlbEntry *e = &m->cpu.tlb_code[(va_page >> 12) & (TLB_SIZE - 1)];
    if (e->vaddr != va_page) {
        uint64_t pa = 0;
        if (!sv39_translate(m, va, 0, &pa)) return false;
        if (!is_ram(m, pa & ~0xFFFULL, 4096)) {
            cpu_raise_trap(&m->cpu, CAUSE_FAULT_FETCH, va);
            return false;
        }
        e->vaddr = va_page;
        e->host = (uintptr_t)(m->ram + ((pa & ~0xFFFULL) - RAM_BASE)) - (uintptr_t)va_page;
    }
    m->cpu.code_va_page = va_page;
    m->cpu.code_host_base = e->host;
    m->cpu.code_ptr = (const uint8_t *)(e->host + va);

    uint16_t lo = *(const uint16_t *)(e->host + va);
    if ((lo & 3) != 3) {
        *out_insn = lo;
        *out_len = 2;
        return true;
    }
    if ((va & 0xFFFULL) <= 0xFFCULL) {
        *out_insn = (uint32_t)lo | ((uint32_t)(*(const uint16_t *)(e->host + va + 2)) << 16);
        *out_len = 4;
        return true;
    }
    /* Crosses 4 KiB page boundary */
    uint64_t pa2 = 0;
    if (!sv39_translate(m, va + 2, 0, &pa2)) return false;
    uint64_t hi = 0;
    if (!phys_read(m, pa2, 2, &hi)) {
        cpu_raise_trap(&m->cpu, CAUSE_FAULT_FETCH, va + 2);
        return false;
    }
    *out_insn = (uint32_t)lo | ((uint32_t)hi << 16);
    *out_len = 4;
    return true;
}
