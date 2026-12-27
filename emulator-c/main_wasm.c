#include "riscv.h"
#include <string.h>
#include <stdlib.h>
#include <emscripten/emscripten.h>

static Machine *g_m = NULL;

EMSCRIPTEN_KEEPALIVE
int vm_init(uint32_t ram_mb) {
    if (g_m) machine_destroy(g_m);
    g_m = machine_create((uint64_t)ram_mb * 1024ULL * 1024ULL);
    return g_m ? 0 : -1;
}

EMSCRIPTEN_KEEPALIVE
void *vm_alloc(uint32_t size) {
    return malloc(size);
}

EMSCRIPTEN_KEEPALIVE
void vm_free(void *ptr) {
    free(ptr);
}

EMSCRIPTEN_KEEPALIVE
int vm_load_raw(const void *buf, uint32_t len, uint32_t paddr_lo, uint32_t paddr_hi) {
    if (!g_m) return -1;
    uint64_t pa = ((uint64_t)paddr_hi << 32) | paddr_lo;
    return machine_load_raw(g_m, buf, len, pa) ? 0 : -1;
}

EMSCRIPTEN_KEEPALIVE
int vm_load_elf(const void *buf, uint32_t len) {
    if (!g_m) return -1;
    uint64_t entry = 0;
    if (!machine_load_elf(g_m, buf, len, &entry)) return -1;
    g_m->cpu.pc = entry;
    return 0;
}

EMSCRIPTEN_KEEPALIVE
void vm_set_boot_regs(uint32_t pc_lo, uint32_t pc_hi, uint32_t dtb_lo, uint32_t dtb_hi) {
    if (!g_m) return;
    g_m->cpu.pc = ((uint64_t)pc_hi << 32) | pc_lo;
    g_m->cpu.x[10] = 0;
    g_m->cpu.x[11] = ((uint64_t)dtb_hi << 32) | dtb_lo;
}

EMSCRIPTEN_KEEPALIVE
uint32_t vm_step(uint32_t max_cycles) {
    if (!g_m) return 0;
    return rv64_run_batch(g_m, max_cycles);
}

EMSCRIPTEN_KEEPALIVE
void vm_uart_rx(uint8_t byte) {
    if (g_m) uart_push_rx(g_m, byte);
}

EMSCRIPTEN_KEEPALIVE
uint32_t vm_uart_tx(uint8_t *out_buf, uint32_t max_len) {
    if (!g_m) return 0;
    return (uint32_t)uart_pop_tx(g_m, out_buf, max_len);
}

EMSCRIPTEN_KEEPALIVE
int vm_is_halted(void) {
    return g_m ? g_m->cpu.halted : 1;
}

EMSCRIPTEN_KEEPALIVE
double vm_instret(void) {
    return g_m ? (double)g_m->cpu.instret : 0.0;
}

EMSCRIPTEN_KEEPALIVE
double vm_wfi_count(void) {
    return g_m ? (double)g_m->cpu.wfi_count : 0.0;
}

EMSCRIPTEN_KEEPALIVE
uint8_t *vm_ram_ptr(uint32_t offset) {
    if (!g_m || (uint64_t)offset >= g_m->ram_size) return NULL;
    return g_m->ram + offset;
}

EMSCRIPTEN_KEEPALIVE
void vm_input_event(uint32_t type, uint32_t code, int32_t value) {
    if (g_m) input_push_event(g_m, (uint16_t)type, (uint16_t)code, value);
}

/* ---- Full-machine snapshot (Phase Step 2) ----
 * Format (little-endian, all sections sequential):
 *   header 64B: magic "RVA23SN1", u32 version=1, u32 pad, u64 ram_size, pad[40]
 *   CPU: x[32], f[32], pc, instret, wfi_count (u64 each)
 *        CSRs mstatus..senvcfg (20 x u64, fixed order below)
 *        fcsr u32 + pad u32, pmpcfg[16], pmpaddr[64] (u64 each)
 *        lr_addr u64, lr_valid u8, priv u8, halted u8, pad[5]
 *   DEV: uart regs 6B + pad2, rx_head u32, rx_tail u32, rx[4096],
 *        clint_msip u32 + pad, clint_mtimecmp u64, clint_mtime_offset u64,
 *        plic_prio[64] u32, plic_enable[2][2] u32, plic_threshold[2] u32,
 *        plic_claimed[2] u32, input_head u32, input_tail u32, input_q raw
 *   RAM: ram_size bytes
 * TLBs and the sequential fetch cache are NOT saved (flushed on restore).
 * The UART TX ring is not saved (drained by the worker every tick). */
#define SNAP_VERSION 1U
typedef struct { uint8_t *p; uint32_t n; } SnapW;
static void sw_bytes(SnapW *w, const void *src, uint32_t len) {
    if (w->p) memcpy(w->p + w->n, src, len);
    w->n += len;
}
static void sw_u32(SnapW *w, uint32_t v) { sw_bytes(w, &v, 4); }
static void sw_u64(SnapW *w, uint64_t v) { sw_bytes(w, &v, 8); }
static void sw_u8(SnapW *w, uint8_t v) { sw_bytes(w, &v, 1); }

static uint64_t **snap_csr_ptrs(Cpu *c, int *count) {
    static uint64_t *ptrs[20];
    uint64_t *vals[20] = {
        &c->mstatus, &c->mie, &c->mip, &c->medeleg, &c->mideleg,
        &c->mtvec, &c->mscratch, &c->mepc, &c->mcause, &c->mtval,
        &c->mcounteren, &c->menvcfg, &c->stvec, &c->sscratch, &c->sepc,
        &c->scause, &c->stval, &c->satp, &c->scounteren, &c->senvcfg,
    };
    memcpy(ptrs, vals, sizeof(vals));
    *count = 20;
    return ptrs;
}

static uint32_t snap_serialize(Machine *m, uint8_t *dst) {
    SnapW w = { dst, 0 };
    uint8_t zero[40] = {0};
    sw_bytes(&w, "RVA23SN1", 8);
    sw_u32(&w, SNAP_VERSION);
    sw_u32(&w, 0);
    sw_u64(&w, m->ram_size);
    sw_bytes(&w, zero, 40);
    Cpu *c = &m->cpu;
    sw_bytes(&w, c->x, sizeof(c->x));
    sw_bytes(&w, c->f, sizeof(c->f));
    sw_u64(&w, c->pc); sw_u64(&w, c->instret); sw_u64(&w, c->wfi_count);
    int ncsr = 0; uint64_t **ptrs = snap_csr_ptrs(c, &ncsr);
    for (int i = 0; i < ncsr; i++) sw_u64(&w, *ptrs[i]);
    sw_u32(&w, c->fcsr); sw_u32(&w, 0);
    sw_bytes(&w, c->pmpcfg, sizeof(c->pmpcfg));
    sw_bytes(&w, c->pmpaddr, sizeof(c->pmpaddr));
    sw_u64(&w, c->lr_addr);
    sw_u8(&w, c->lr_valid); sw_u8(&w, c->priv); sw_u8(&w, c->halted);
    { uint8_t pad[5] = {0}; sw_bytes(&w, pad, 5); }
    sw_u8(&w, m->uart_lcr); sw_u8(&w, m->uart_dll); sw_u8(&w, m->uart_dlm);
    sw_u8(&w, m->uart_ier); sw_u8(&w, m->uart_mcr); sw_u8(&w, m->uart_scr);
    { uint8_t pad[2] = {0}; sw_bytes(&w, pad, 2); }
    sw_u32(&w, m->uart_rx_head); sw_u32(&w, m->uart_rx_tail);
    sw_bytes(&w, m->uart_rx, sizeof(m->uart_rx));
    sw_u32(&w, m->clint_msip); sw_u32(&w, 0);
    sw_u64(&w, m->clint_mtimecmp);
    sw_u64(&w, m->clint_mtime_offset);
    sw_bytes(&w, m->plic_prio, sizeof(m->plic_prio));
    sw_bytes(&w, m->plic_enable, sizeof(m->plic_enable));
    sw_bytes(&w, m->plic_threshold, sizeof(m->plic_threshold));
    sw_bytes(&w, m->plic_claimed, sizeof(m->plic_claimed));
    sw_u32(&w, m->input_head); sw_u32(&w, m->input_tail);
    sw_bytes(&w, m->input_q, sizeof(m->input_q));
    sw_bytes(&w, m->ram, (uint32_t)m->ram_size);
    return w.n;
}

typedef struct { const uint8_t *p; uint32_t n; uint32_t off; } SnapR;
static bool sr_bytes(SnapR *r, void *dst, uint32_t len) {
    if (r->off + len > r->n) return false;
    if (dst) memcpy(dst, r->p + r->off, len);
    r->off += len;
    return true;
}
static bool sr_u32(SnapR *r, uint32_t *v) { return sr_bytes(r, v, 4); }
static bool sr_u64(SnapR *r, uint64_t *v) { return sr_bytes(r, v, 8); }
static bool sr_u8(SnapR *r, uint8_t *v) { return sr_bytes(r, v, 1); }

EMSCRIPTEN_KEEPALIVE
uint32_t vm_snapshot_size(void) {
    if (!g_m) return 0;
    return snap_serialize(g_m, NULL);
}

EMSCRIPTEN_KEEPALIVE
uint32_t vm_snapshot_write(uint32_t ptr) {
    if (!g_m || !ptr) return 0;
    return snap_serialize(g_m, (uint8_t *)(uintptr_t)ptr);
}

EMSCRIPTEN_KEEPALIVE
int vm_restore_snapshot(uint32_t ptr, uint32_t len) {
    if (!g_m || !ptr) return -1;
    SnapR r = { (const uint8_t *)(uintptr_t)ptr, len, 0 };
    char magic[8]; uint32_t ver, pad; uint64_t ram_size;
    if (!sr_bytes(&r, magic, 8) || memcmp(magic, "RVA23SN1", 8) != 0) return -1;
    if (!sr_u32(&r, &ver) || ver != SNAP_VERSION) return -1;
    if (!sr_u32(&r, &pad) || !sr_u64(&r, &ram_size)) return -1;
    if (ram_size != g_m->ram_size) return -1;
    if (!sr_bytes(&r, NULL, 40)) return -1;
    Cpu *c = &g_m->cpu;
    if (!sr_bytes(&r, c->x, sizeof(c->x))) return -1;
    if (!sr_bytes(&r, c->f, sizeof(c->f))) return -1;
    if (!sr_u64(&r, &c->pc) || !sr_u64(&r, &c->instret) || !sr_u64(&r, &c->wfi_count)) return -1;
    int ncsr = 0; uint64_t **ptrs = snap_csr_ptrs(c, &ncsr);
    for (int i = 0; i < ncsr; i++) if (!sr_u64(&r, ptrs[i])) return -1;
    if (!sr_u32(&r, &c->fcsr) || !sr_u32(&r, &pad)) return -1;
    if (!sr_bytes(&r, c->pmpcfg, sizeof(c->pmpcfg))) return -1;
    if (!sr_bytes(&r, c->pmpaddr, sizeof(c->pmpaddr))) return -1;
    if (!sr_u64(&r, &c->lr_addr)) return -1;
    if (!sr_u8(&r, &c->lr_valid) || !sr_u8(&r, &c->priv) || !sr_u8(&r, &c->halted)) return -1;
    if (!sr_bytes(&r, NULL, 5)) return -1;
    Machine *m = g_m;
    if (!sr_u8(&r, &m->uart_lcr) || !sr_u8(&r, &m->uart_dll) || !sr_u8(&r, &m->uart_dlm)) return -1;
    if (!sr_u8(&r, &m->uart_ier) || !sr_u8(&r, &m->uart_mcr) || !sr_u8(&r, &m->uart_scr)) return -1;
    if (!sr_bytes(&r, NULL, 2)) return -1;
    if (!sr_u32(&r, &m->uart_rx_head) || !sr_u32(&r, &m->uart_rx_tail)) return -1;
    if (!sr_bytes(&r, m->uart_rx, sizeof(m->uart_rx))) return -1;
    if (!sr_u32(&r, &m->clint_msip) || !sr_u32(&r, &pad)) return -1;
    if (!sr_u64(&r, &m->clint_mtimecmp) || !sr_u64(&r, &m->clint_mtime_offset)) return -1;
    if (!sr_bytes(&r, m->plic_prio, sizeof(m->plic_prio))) return -1;
    if (!sr_bytes(&r, m->plic_enable, sizeof(m->plic_enable))) return -1;
    if (!sr_bytes(&r, m->plic_threshold, sizeof(m->plic_threshold))) return -1;
    if (!sr_bytes(&r, m->plic_claimed, sizeof(m->plic_claimed))) return -1;
    if (!sr_u32(&r, &m->input_head) || !sr_u32(&r, &m->input_tail)) return -1;
    if (!sr_bytes(&r, m->input_q, sizeof(m->input_q))) return -1;
    if (!sr_bytes(&r, m->ram, (uint32_t)m->ram_size)) return -1;
    if (r.off != r.n) return -1;
    m->uart_tx_head = m->uart_tx_tail = 0;
    c->pending_exit_batch = 0;
    c->trap_raised = 0;
    tlb_flush_all(c);
    c->code_ptr = NULL;
    c->code_va_page = ~0ULL;
    c->code_host_base = 0;
    return 0;
}
