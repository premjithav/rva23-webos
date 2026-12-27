#ifndef RVA23_RISCV_H
#define RVA23_RISCV_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define RAM_BASE        0x80000000ULL
#define SIFIVE_TEST_BASE 0x00100000ULL
#define SIFIVE_TEST_SIZE 0x00001000ULL
#define CLINT_BASE      0x02000000ULL
#define CLINT_SIZE      0x00010000ULL
#define PLIC_BASE       0x0C000000ULL
#define PLIC_SIZE       0x04000000ULL
#define UART_BASE       0x10000000ULL
#define UART_SIZE       0x00000100ULL
#define INPUT_BASE      0x10001000ULL
#define INPUT_SIZE      0x00000100ULL

#define PRIV_U 0
#define PRIV_S 1
#define PRIV_M 3

/* CSR numbers */
#define CSR_FFLAGS      0x001
#define CSR_FRM         0x002
#define CSR_FCSR        0x003
#define CSR_CYCLE       0xC00
#define CSR_TIME        0xC01
#define CSR_INSTRET     0xC02
#define CSR_SSTATUS     0x100
#define CSR_SIE         0x104
#define CSR_STVEC       0x105
#define CSR_SCOUNTEREN  0x106
#define CSR_SENVCFG     0x10A
#define CSR_SSCRATCH    0x140
#define CSR_SEPC        0x141
#define CSR_SCAUSE      0x142
#define CSR_STVAL       0x143
#define CSR_SIP         0x144
#define CSR_SATP        0x180
#define CSR_MSTATUS     0x300
#define CSR_MISA        0x301
#define CSR_MEDELEG     0x302
#define CSR_MIDELEG     0x303
#define CSR_MIE         0x304
#define CSR_MTVEC       0x305
#define CSR_MCOUNTEREN  0x306
#define CSR_MENVCFG     0x30A
#define CSR_MSCRATCH    0x340
#define CSR_MEPC        0x341
#define CSR_MCAUSE      0x342
#define CSR_MTVAL       0x343
#define CSR_MIP         0x344
#define CSR_PMPCFG0     0x3A0
#define CSR_PMPADDR0    0x3B0
#define CSR_MCYCLE      0xB00
#define CSR_MINSTRET    0xB02
#define CSR_MVENDORID   0xF11
#define CSR_MARCHID     0xF12
#define CSR_MIMPID      0xF13
#define CSR_MHARTID     0xF14

#define MSTATUS_SIE     (1ULL << 1)
#define MSTATUS_MIE     (1ULL << 3)
#define MSTATUS_SPIE    (1ULL << 5)
#define MSTATUS_MPIE    (1ULL << 7)
#define MSTATUS_SPP     (1ULL << 8)
#define MSTATUS_MPP_SH  11
#define MSTATUS_MPP     (3ULL << 11)
#define MSTATUS_FS_SH   13
#define MSTATUS_FS      (3ULL << 13)
#define MSTATUS_MPRV    (1ULL << 17)
#define MSTATUS_SUM     (1ULL << 18)
#define MSTATUS_MXR     (1ULL << 19)
#define MSTATUS_UXL_SH  32
#define MSTATUS_SXL_SH  34
#define MSTATUS_SD      (1ULL << 63)

#define MIP_SSIP        (1ULL << 1)
#define MIP_MSIP        (1ULL << 3)
#define MIP_STIP        (1ULL << 5)
#define MIP_MTIP        (1ULL << 7)
#define MIP_SEIP        (1ULL << 9)
#define MIP_MEIP        (1ULL << 11)

#define CAUSE_MISALIGNED_FETCH  0
#define CAUSE_FAULT_FETCH       1
#define CAUSE_ILLEGAL_INSN      2
#define CAUSE_BREAKPOINT        3
#define CAUSE_MISALIGNED_LOAD   4
#define CAUSE_FAULT_LOAD        5
#define CAUSE_MISALIGNED_STORE  6
#define CAUSE_FAULT_STORE       7
#define CAUSE_USER_ECALL        8
#define CAUSE_SUPERVISOR_ECALL  9
#define CAUSE_MACHINE_ECALL     11
#define CAUSE_FETCH_PAGE_FAULT  12
#define CAUSE_LOAD_PAGE_FAULT   13
#define CAUSE_STORE_PAGE_FAULT  15
#define CAUSE_INT_BIT           (1ULL << 63)

#define TLB_SIZE 256

typedef struct {
    uint64_t vaddr;   /* page-aligned VA, or ~0ULL when invalid */
    uintptr_t host;   /* (uintptr_t)(ram + pa - va) for fast direct access */
} TlbEntry;

typedef struct Machine Machine;

typedef struct {
    uint64_t x[32];
    uint64_t f[32];
    uint64_t pc;
    uint64_t instret;
    uint64_t wfi_count;

    uint64_t mstatus, mie, mip, medeleg, mideleg;
    uint64_t mtvec, mscratch, mepc, mcause, mtval, mcounteren, menvcfg;
    uint64_t stvec, sscratch, sepc, scause, stval, satp, scounteren, senvcfg;
    uint32_t fcsr;
    uint64_t pmpcfg[16];
    uint64_t pmpaddr[64];

    uint64_t lr_addr;
    uint8_t  lr_valid;
    uint8_t  priv;
    uint8_t  halted;
    uint8_t  pending_exit_batch;
    uint32_t exit_code;

    /* Trap state used by slow-path helpers */
    uint8_t  trap_raised;
    uint64_t trap_cause;
    uint64_t trap_tval;

    /* Direct-mapped software TLBs (RAM only) */
    TlbEntry tlb_read[TLB_SIZE];
    TlbEntry tlb_write[TLB_SIZE];
    TlbEntry tlb_code[TLB_SIZE];

    /* Sequential fetch cache inside current 4 KiB page */
    const uint8_t *code_ptr;
    uint64_t code_va_page;
    uintptr_t code_host_base;

    uint32_t trace_traps;
} Cpu;

#define UART_RX_CAP 4096
#define UART_TX_CAP 65536
#define INPUT_CAP   256

typedef struct {
    uint16_t type;
    uint16_t code;
    int32_t  value;
} InputEvent;

struct Machine {
    Cpu cpu;
    uint8_t *ram;
    uint64_t ram_size;

    /* 16550A UART */
    uint8_t uart_lcr, uart_dll, uart_dlm, uart_ier, uart_mcr, uart_scr;
    uint8_t uart_rx[UART_RX_CAP];
    uint32_t uart_rx_head, uart_rx_tail;
    uint8_t uart_tx[UART_TX_CAP];
    uint32_t uart_tx_head, uart_tx_tail;
    void (*on_tx)(void *ctx, uint8_t ch);
    void *tx_ctx;

    /* CLINT */
    uint32_t clint_msip;
    uint64_t clint_mtimecmp;
    uint64_t clint_mtime_offset;

    /* PLIC (64 sources, ctx0=M, ctx1=S) */
    uint32_t plic_prio[64];
    uint32_t plic_enable[2][2];
    uint32_t plic_threshold[2];
    uint32_t plic_claimed[2];

    /* MMIO Input FIFO (IRQ 11) */
    InputEvent input_q[INPUT_CAP];
    uint32_t input_head, input_tail;
};

/* mmu.c */
void tlb_flush_all(Cpu *c);
bool mem_read_slow(Machine *m, uint64_t va, int size, uint64_t *out);
bool mem_write_slow(Machine *m, uint64_t va, int size, uint64_t val);
bool mem_fetch_slow(Machine *m, uint64_t va, uint32_t *out_insn, int *out_len);
bool phys_read(Machine *m, uint64_t pa, int size, uint64_t *out);
bool phys_write(Machine *m, uint64_t pa, int size, uint64_t val);

static inline bool mem_read(Machine *m, uint64_t va, int size, uint64_t *out) {
    if ((va & (uint64_t)(size - 1)) == 0) {
        TlbEntry *e = &m->cpu.tlb_read[(va >> 12) & (TLB_SIZE - 1)];
        if (__builtin_expect(e->vaddr == (va & ~0xFFFULL), 1)) {
            const uint8_t *p = (const uint8_t *)(e->host + va);
            switch (size) {
                case 1: *out = *p; return true;
                case 2: *out = *(const uint16_t *)p; return true;
                case 4: *out = *(const uint32_t *)p; return true;
                case 8: *out = *(const uint64_t *)p; return true;
            }
        }
    }
    return mem_read_slow(m, va, size, out);
}

static inline bool mem_write(Machine *m, uint64_t va, int size, uint64_t val) {
    if ((va & (uint64_t)(size - 1)) == 0) {
        TlbEntry *e = &m->cpu.tlb_write[(va >> 12) & (TLB_SIZE - 1)];
        if (__builtin_expect(e->vaddr == (va & ~0xFFFULL), 1)) {
            uint8_t *p = (uint8_t *)(e->host + va);
            switch (size) {
                case 1: *p = (uint8_t)val; return true;
                case 2: *(uint16_t *)p = (uint16_t)val; return true;
                case 4: *(uint32_t *)p = (uint32_t)val; return true;
                case 8: *(uint64_t *)p = val; return true;
            }
        }
    }
    return mem_write_slow(m, va, size, val);
}

/* rvc.c */
uint32_t rvc_expand(uint16_t insn);

/* csr.c */
bool csr_read(Machine *m, uint32_t csr, uint64_t *out);
bool csr_write(Machine *m, uint32_t csr, uint64_t val);

/* fpu.c */
bool fpu_exec(Machine *m, uint32_t insn);

/* devices.c */
uint64_t clint_mtime(const Machine *m);
void machine_sync_interrupts(Machine *m);
uint64_t mmio_read(Machine *m, uint64_t pa, int size, bool *ok);
bool mmio_write(Machine *m, uint64_t pa, int size, uint64_t val);
void uart_push_rx(Machine *m, uint8_t ch);
size_t uart_pop_tx(Machine *m, uint8_t *buf, size_t max_len);
void input_push_event(Machine *m, uint16_t type, uint16_t code, int32_t value);

/* cpu.c */
void cpu_reset(Cpu *c);
void cpu_raise_trap(Cpu *c, uint64_t cause, uint64_t tval);
void cpu_enter_trap(Machine *m, uint64_t cause, uint64_t tval);
uint32_t rv64_run_batch(Machine *m, uint32_t max_cycles);

/* machine.c */
Machine *machine_create(uint64_t ram_size);
void machine_destroy(Machine *m);
bool machine_load_raw(Machine *m, const void *buf, size_t len, uint64_t paddr);
bool machine_load_elf(Machine *m, const void *buf, size_t len, uint64_t *entry_out);

#endif
