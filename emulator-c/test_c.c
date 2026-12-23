#include "riscv.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void load_words(Machine *m, const uint32_t *words, size_t n) {
    for (size_t i = 0; i < n; i++) {
        memcpy(m->ram + i * 4, &words[i], 4);
    }
    m->cpu.pc = RAM_BASE;
}

static void test_rv64im_and_rvc(void) {
    Machine *m = machine_create(1024 * 1024);
    assert(m);
    /* C.LI x1, 10 (0x40a9); C.LI x2, 3 (0x410d); MUL x3,x1,x2 (0x022081b3);
     * DIV x4,x1,x0 (0x0200c233); C.J 0 (0xa001) */
    uint8_t code[] = {
        0xa9, 0x40,             /* c.li x1, 10 */
        0x0d, 0x41,             /* c.li x2, 3 */
        0xb3, 0x81, 0x20, 0x02, /* mul x3, x1, x2 -> 30 */
        0x33, 0xc2, 0x00, 0x02, /* div x4, x1, x0 -> -1 */
        0x01, 0xa0              /* c.j 0 */
    };
    machine_load_raw(m, code, sizeof(code), RAM_BASE);
    rv64_run_batch(m, 20);
    assert(m->cpu.x[1] == 10);
    assert(m->cpu.x[2] == 3);
    assert(m->cpu.x[3] == 30);
    assert(m->cpu.x[4] == ~0ULL);
    machine_destroy(m);
}

static void test_csr_misa_and_uart(void) {
    Machine *m = machine_create(1024 * 1024);
    assert(m);
    uint64_t misa = 0;
    assert(csr_read(m, CSR_MISA, &misa));
    assert((misa >> 62) == 2); /* RV64 */
    assert(misa & (1ULL << 2)); /* C */
    assert(misa & (1ULL << 3)); /* D */
    assert(misa & (1ULL << 5)); /* F */

    /* 16550A IER / SCR / IIR */
    assert(mmio_write(m, UART_BASE + 1, 1, 0x01)); /* IER = RX enable */
    bool ok = false;
    assert(mmio_read(m, UART_BASE + 1, 1, &ok) == 0x01 && ok);
    assert(mmio_write(m, UART_BASE + 7, 1, 0xA5)); /* SCR */
    assert(mmio_read(m, UART_BASE + 7, 1, &ok) == 0xA5 && ok);
    uart_push_rx(m, 'Z');
    assert(mmio_read(m, UART_BASE + 2, 1, &ok) == 0x04 && ok); /* IIR = RX ready */
    assert(mmio_read(m, UART_BASE + 0, 1, &ok) == 'Z' && ok);
    machine_destroy(m);
}

static void test_fpu_nan_box(void) {
    Machine *m = machine_create(1024 * 1024);
    assert(m);
    /* FMV.W.X f1, x1 (x1 = 0x3f800000 = 1.0f); FADD.S f2, f1, f1; FCVT.W.S x2, f2 */
    m->cpu.x[1] = 0x3F800000ULL;
    const uint32_t words[] = {
        0xF00080D3U, /* fmv.w.x f1, x1 */
        0x0010F153U, /* fadd.s f2, f1, f1 -> 2.0f */
        0xC0017153U, /* fcvt.w.s x2, f2 -> 2 */
        0x0000006FU  /* j 0 */
    };
    load_words(m, words, 4);
    rv64_run_batch(m, 10);
    assert((m->cpu.f[1] >> 32) == 0xFFFFFFFFU);
    assert(m->cpu.x[2] == 2);
    machine_destroy(m);
}

int main(void) {
    test_rv64im_and_rvc();
    test_csr_misa_and_uart();
    test_fpu_nan_box();
    printf("emulator-c unit tests: ALL PASS\n");
    return 0;
}
