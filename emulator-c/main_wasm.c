#include "riscv.h"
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
