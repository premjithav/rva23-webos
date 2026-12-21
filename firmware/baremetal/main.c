/* Bare-metal RV64 UART echo test for QEMU virt (Phase 2).
 * UART0 (16550A) at 0x10000000. Polls LSR; no interrupts, no libc. */
typedef unsigned char u8;
typedef unsigned int u32;

#define UART0 ((volatile u8 *)0x10000000u)
#define RBR (*UART0)
#define THR (*UART0)
#define IER (*(UART0 + 1))
#define FCR (*(UART0 + 2))
#define LCR (*(UART0 + 3))
#define LSR (*(UART0 + 5))

static void uart_init(void) {
    IER = 0x00;          /* disable interrupts */
    LCR = 0x83;          /* DLAB on, 8n1 */
    UART0[0] = 0x01;     /* DLL = 1 */
    UART0[1] = 0x00;     /* DLM = 0 */
    LCR = 0x03;          /* DLAB off, 8n1 */
    FCR = 0x01;          /* enable FIFO */
}

static void putc_(char c) {
    while ((LSR & 0x20) == 0) { /* THRE empty */
    }
    THR = (u8)c;
}

static void puts_(const char *s) {
    while (*s) {
        if (*s == '\n') putc_('\r');
        putc_(*s++);
    }
}

static char getc_(void) {
    while ((LSR & 0x01) == 0) { /* data ready */
    }
    return (char)RBR;
}

int main(void) {
    uart_init();
    puts_("\nRV64 bare-metal test (Phase 2)\n");
    puts_("Type something - I echo it back. Enter = newline.\n> ");
    for (;;) {
        char c = getc_();
        if (c == '\r' || c == '\n') {
            puts_("\n> ");
        } else if (c == 0x7f || c == 0x08) {
            puts_("\b \b");
        } else {
            putc_(c);
        }
    }
    return 0;
}
