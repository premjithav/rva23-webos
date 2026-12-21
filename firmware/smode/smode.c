/* S-mode test payload: Sv39 identity gigapages + SBI timer interrupts. */
typedef unsigned char u8;
typedef unsigned long u64;

#define UART0 ((volatile u8 *)0x10000000u)
#define LCR (*(UART0 + 3))
#define LSR (*(UART0 + 5))

static void uart_init(void) {
    UART0[1] = 0x00;
    LCR = 0x83;
    UART0[0] = 0x01;
    UART0[1] = 0x00;
    LCR = 0x03;
    UART0[2] = 0x01;
}
static void putc_(char c) {
    while ((LSR & 0x20) == 0) {}
    *UART0 = (u8)c;
}
static void puts_(const char *s) {
    while (*s) { if (*s == '\n') putc_('\r'); putc_(*s++); }
}

__attribute__((aligned(4096))) static u64 pt[512];
volatile int ticks = 0;

static u64 rdtime(void) {
    u64 v;
    __asm__ volatile("csrr %0, time" : "=r"(v));
    return v;
}

static long sbi_time_set(u64 deadline) {
    register u64 a0 asm("a0") = deadline;
    register u64 a6 asm("a6") = 0;
    register u64 a7 asm("a7") = 0x54494D45ULL; /* TIME */
    __asm__ volatile("ecall" : "+r"(a0) : "r"(a6), "r"(a7) : "memory");
    return (long)a0;
}

extern void strap(void);

void strap_c(void) {
    u64 scause;
    __asm__ volatile("csrr %0, scause" : "=r"(scause));
    if (scause >> 63) {
        ticks++;
        if (ticks >= 3) {
            u64 sie;
            __asm__ volatile("csrr %0, sie" : "=r"(sie));
            sie &= ~(1ULL << 5);
            __asm__ volatile("csrw sie, %0" :: "r"(sie));
            puts_("TIMER OK\n");
        } else {
            sbi_time_set(rdtime() + 20000);
        }
    }
}

void smode_main(void) {
    uart_init();
    puts_("S-mode hello\n");

    /* Identity gigapages: VA 0x0 -> PA 0x0 and VA 0x80000000 -> PA same. */
    const u64 flags = 0xCFULL; /* V|R|W|X|A|D */
    pt[0] = flags;
    pt[2] = ((0x80000000ULL >> 12) << 10) | flags;
    u64 satp = (8ULL << 60) | ((u64)pt >> 12);
    __asm__ volatile("csrw satp, %0\nsfence.vma" :: "r"(satp) : "memory");
    puts_("paging on\n");

    __asm__ volatile("la t0, strap\ncsrw stvec, t0" ::: "t0");
    ticks = 0;
    sbi_time_set(rdtime() + 20000);
    __asm__ volatile("csrs sie, %0" :: "r"(1ULL << 5) : "memory");   /* STIE */
    __asm__ volatile("csrsi sstatus, 0x2" ::: "memory");              /* SIE */
    while (ticks < 3) {
        __asm__ volatile("wfi" ::: "memory");
    }
    puts_("done\n");
    for (;;) { __asm__ volatile("wfi" ::: "memory"); }
}
