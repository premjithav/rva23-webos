#include "riscv.h"
#include <string.h>

uint64_t clint_mtime(const Machine *m) {
    return (m->cpu.instret / 10ULL) + m->clint_mtime_offset;
}

static bool uart_irq_asserted(const Machine *m) {
    bool rx_ready = (m->uart_rx_head != m->uart_rx_tail) && (m->uart_ier & 1);
    bool tx_ready = (m->uart_ier & 2) != 0; /* THR is always ready */
    return rx_ready || tx_ready;
}

static bool input_irq_asserted(const Machine *m) {
    return m->input_head != m->input_tail;
}

static uint32_t plic_pending_mask(const Machine *m) {
    uint32_t mask = 0;
    if (uart_irq_asserted(m)) mask |= (1U << 10);
    if (input_irq_asserted(m)) mask |= (1U << 11);
    return mask;
}

static uint32_t plic_claim_candidate(const Machine *m, int ctx) {
    if (ctx < 0 || ctx > 1) return 0;
    uint32_t pend = plic_pending_mask(m) & ~m->plic_claimed[ctx] & m->plic_enable[ctx][0];
    for (uint32_t src = 1; src < 32; src++) {
        if ((pend & (1U << src)) && m->plic_prio[src] > m->plic_threshold[ctx]) return src;
    }
    return 0;
}

void input_push_event(Machine *m, uint16_t type, uint16_t code, int32_t value) {
    uint32_t next = (m->input_head + 1) % INPUT_CAP;
    if (next == m->input_tail) return;
    m->input_q[m->input_head].type = type;
    m->input_q[m->input_head].code = code;
    m->input_q[m->input_head].value = value;
    m->input_head = next;
    m->cpu.pending_exit_batch = 1;
}

void machine_sync_interrupts(Machine *m) {
    uint64_t mip = m->cpu.mip & ~(MIP_MSIP | MIP_MTIP | MIP_SEIP);
    if (m->clint_msip & 1U) mip |= MIP_MSIP;
    if (clint_mtime(m) >= m->clint_mtimecmp) mip |= MIP_MTIP;
    if (plic_claim_candidate(m, 1) != 0) mip |= MIP_SEIP;
    m->cpu.mip = mip;
}

void uart_push_rx(Machine *m, uint8_t ch) {
    uint32_t next = (m->uart_rx_head + 1) % UART_RX_CAP;
    if (next == m->uart_rx_tail) return; /* drop if full */
    m->uart_rx[m->uart_rx_head] = ch;
    m->uart_rx_head = next;
    m->cpu.pending_exit_batch = 1;
}

size_t uart_pop_tx(Machine *m, uint8_t *buf, size_t max_len) {
    size_t n = 0;
    while (n < max_len && m->uart_tx_tail != m->uart_tx_head) {
        buf[n++] = m->uart_tx[m->uart_tx_tail];
        m->uart_tx_tail = (m->uart_tx_tail + 1) % UART_TX_CAP;
    }
    return n;
}

static uint8_t uart_read(Machine *m, uint32_t off) {
    switch (off) {
        case 0: /* RBR / DLL */
            if (m->uart_lcr & 0x80) return m->uart_dll;
            if (m->uart_rx_head != m->uart_rx_tail) {
                uint8_t b = m->uart_rx[m->uart_rx_tail];
                m->uart_rx_tail = (m->uart_rx_tail + 1) % UART_RX_CAP;
                return b;
            }
            return 0;
        case 1: /* IER / DLM */
            return (m->uart_lcr & 0x80) ? m->uart_dlm : m->uart_ier;
        case 2: /* IIR (FIFO disabled, priority: RX=0x04 > THRE=0x02 > none=0x01) */
            if ((m->uart_rx_head != m->uart_rx_tail) && (m->uart_ier & 1)) return 0x04;
            if (m->uart_ier & 2) return 0x02;
            return 0x01;
        case 3: return m->uart_lcr;
        case 4: return m->uart_mcr;
        case 5: { /* LSR: THRE | TEMT | DR */
            uint8_t v = 0x60;
            if (m->uart_rx_head != m->uart_rx_tail) v |= 0x01;
            return v;
        }
        case 6: return 0xB0; /* MSR: DCD | DSR | CTS */
        case 7: return m->uart_scr;
        default: return 0;
    }
}

static void uart_write(Machine *m, uint32_t off, uint8_t val) {
    switch (off) {
        case 0:
            if (m->uart_lcr & 0x80) { m->uart_dll = val; break; }
            if (m->on_tx) m->on_tx(m->tx_ctx, val);
            uint32_t next = (m->uart_tx_head + 1) % UART_TX_CAP;
            if (next != m->uart_tx_tail) {
                m->uart_tx[m->uart_tx_head] = val;
                m->uart_tx_head = next;
            }
            break;
        case 1:
            if (m->uart_lcr & 0x80) m->uart_dlm = val;
            else { m->uart_ier = val; m->cpu.pending_exit_batch = 1; }
            break;
        case 3: m->uart_lcr = val; break;
        case 4: m->uart_mcr = val; break;
        case 7: m->uart_scr = val; break;
        default: break; /* FCR etc. */
    }
}

static uint32_t plic_read32(Machine *m, uint32_t off) {
    if (off < 0x1000) {
        uint32_t idx = off >> 2;
        return idx < 64 ? m->plic_prio[idx] : 0;
    }
    if (off < 0x2000) {
        if (off == 0x1000) return plic_pending_mask(m);
        return 0;
    }
    if (off < 0x200000) {
        uint32_t rel = off - 0x2000;
        uint32_t ctx = rel / 0x80;
        uint32_t word = (rel % 0x80) >> 2;
        if (ctx < 2 && word < 2) return m->plic_enable[ctx][word];
        return 0;
    }
    uint32_t rel = off - 0x200000;
    uint32_t ctx = rel / 0x1000;
    uint32_t reg = rel % 0x1000;
    if (ctx > 1) return 0;
    if (reg == 0) return m->plic_threshold[ctx];
    if (reg == 4) {
        uint32_t src = plic_claim_candidate(m, (int)ctx);
        if (src != 0) m->plic_claimed[ctx] |= (1U << src);
        return src;
    }
    return 0;
}

static void plic_write32(Machine *m, uint32_t off, uint32_t val) {
    if (off < 0x1000) {
        uint32_t idx = off >> 2;
        if (idx > 0 && idx < 64) m->plic_prio[idx] = val & 7U;
        return;
    }
    if (off < 0x2000) return;
    if (off < 0x200000) {
        uint32_t rel = off - 0x2000;
        uint32_t ctx = rel / 0x80;
        uint32_t word = (rel % 0x80) >> 2;
        if (ctx < 2 && word < 2) {
            m->plic_enable[ctx][word] = val;
            m->cpu.pending_exit_batch = 1;
        }
        return;
    }
    uint32_t rel = off - 0x200000;
    uint32_t ctx = rel / 0x1000;
    uint32_t reg = rel % 0x1000;
    if (ctx > 1) return;
    if (reg == 0) { m->plic_threshold[ctx] = val & 7U; m->cpu.pending_exit_batch = 1; }
    else if (reg == 4) {
        if (val < 32) m->plic_claimed[ctx] &= ~(1U << val);
        m->cpu.pending_exit_batch = 1;
    }
}

uint64_t mmio_read(Machine *m, uint64_t pa, int size, bool *ok) {
    *ok = true;
    if (pa >= UART_BASE && pa < UART_BASE + UART_SIZE) {
        return uart_read(m, (uint32_t)(pa - UART_BASE));
    }
    if (pa >= INPUT_BASE && pa < INPUT_BASE + INPUT_SIZE) {
        uint32_t o = (uint32_t)(pa - INPUT_BASE);
        if (m->input_head == m->input_tail) return 0;
        const InputEvent *ev = &m->input_q[m->input_tail];
        if (o == 0x00) return 1;
        if (o == 0x04) return ev->type;
        if (o == 0x08) return ev->code;
        if (o == 0x0C) {
            uint32_t v = (uint32_t)ev->value;
            m->input_tail = (m->input_tail + 1) % INPUT_CAP;
            m->cpu.pending_exit_batch = 1;
            return v;
        }
        return 0;
    }
    if (pa >= CLINT_BASE && pa < CLINT_BASE + CLINT_SIZE) {
        uint32_t o = (uint32_t)(pa - CLINT_BASE);
        uint64_t v = 0;
        if (o < 4) v = m->clint_msip;
        else if (o >= 0x4000 && o < 0x4008) {
            v = m->clint_mtimecmp >> ((o - 0x4000) * 8);
        } else if (o >= 0xBFF8 && o < 0xC000) {
            v = clint_mtime(m) >> ((o - 0xBFF8) * 8);
        }
        if (size == 8) return v;
        return v & ((1ULL << (size * 8)) - 1ULL);
    }
    if (pa >= PLIC_BASE && pa < PLIC_BASE + PLIC_SIZE) {
        uint32_t o = (uint32_t)(pa - PLIC_BASE);
        uint32_t w = plic_read32(m, o & ~3U);
        if (size == 4) return w;
        return (w >> ((o & 3U) * 8)) & ((1ULL << (size * 8)) - 1ULL);
    }
    if (pa >= SIFIVE_TEST_BASE && pa < SIFIVE_TEST_BASE + SIFIVE_TEST_SIZE) {
        return 0;
    }
    *ok = false;
    return 0;
}

bool mmio_write(Machine *m, uint64_t pa, int size, uint64_t val) {
    if (pa >= UART_BASE && pa < UART_BASE + UART_SIZE) {
        uart_write(m, (uint32_t)(pa - UART_BASE), (uint8_t)val);
        return true;
    }
    if (pa >= CLINT_BASE && pa < CLINT_BASE + CLINT_SIZE) {
        uint32_t o = (uint32_t)(pa - CLINT_BASE);
        if (o == 0) {
            m->clint_msip = (uint32_t)(val & 1U);
            m->cpu.pending_exit_batch = 1;
        } else if (o >= 0x4000 && o < 0x4008) {
            if (size == 8 && o == 0x4000) {
                m->clint_mtimecmp = val;
            } else {
                uint32_t shift = (o - 0x4000) * 8;
                uint64_t mask = (size == 8) ? ~0ULL : (((1ULL << (size * 8)) - 1ULL) << shift);
                m->clint_mtimecmp = (m->clint_mtimecmp & ~mask) | ((val << shift) & mask);
            }
            m->cpu.pending_exit_batch = 1;
        }
        return true;
    }
    if (pa >= PLIC_BASE && pa < PLIC_BASE + PLIC_SIZE) {
        if (size == 4) plic_write32(m, (uint32_t)(pa - PLIC_BASE), (uint32_t)val);
        return true;
    }
    if (pa >= SIFIVE_TEST_BASE && pa < SIFIVE_TEST_BASE + SIFIVE_TEST_SIZE) {
        uint32_t cmd = (uint32_t)(val & 0xFFFFU);
        if (cmd == 0x5555 || cmd == 0x3333 || cmd == 0x7777) {
            m->cpu.halted = 1;
            m->cpu.exit_code = (cmd == 0x3333) ? ((uint32_t)(val >> 16) | 1U) : 0U;
            m->cpu.pending_exit_batch = 1;
        }
        return true;
    }
    return false;
}
