#define _POSIX_C_SOURCE 199309L
#include "riscv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint8_t *slurp(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); return NULL; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf || fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        fclose(f); free(buf); return NULL;
    }
    fclose(f);
    *out_len = (size_t)sz;
    return buf;
}

typedef struct {
    FILE *logf;
    char *acc;
    size_t len, cap;
} Capture;

static void on_tx(void *ctx, uint8_t ch) {
    Capture *cap = (Capture *)ctx;
    putchar(ch);
    if (cap->logf) fputc(ch, cap->logf);
    if (cap->len + 1 >= cap->cap) {
        cap->cap = cap->cap ? cap->cap * 2 : 65536;
        cap->acc = (char *)realloc(cap->acc, cap->cap);
    }
    cap->acc[cap->len++] = (char)ch;
    cap->acc[cap->len] = '\0';
}

static bool tail_contains(const Capture *cap, size_t from, const char *needle) {
    if (from >= cap->len) return false;
    return strstr(cap->acc + from, needle) != NULL;
}

int main(int argc, char **argv) {
    const char *bios = NULL, *kernel = NULL, *initrd = NULL, *dtb = NULL, *log_path = NULL;
    uint64_t ram_mb = 64;
    uint64_t max_steps = 500000000ULL;
    uint32_t trace_traps = 0;
    bool auto_test = false;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--bios") && i + 1 < argc) bios = argv[++i];
        else if (!strcmp(argv[i], "--kernel") && i + 1 < argc) kernel = argv[++i];
        else if (!strcmp(argv[i], "--initrd") && i + 1 < argc) initrd = argv[++i];
        else if (!strcmp(argv[i], "--dtb") && i + 1 < argc) dtb = argv[++i];
        else if (!strcmp(argv[i], "--log") && i + 1 < argc) log_path = argv[++i];
        else if (!strcmp(argv[i], "--ram-mb") && i + 1 < argc) ram_mb = strtoull(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--max-steps") && i + 1 < argc) max_steps = strtoull(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--trace-traps") && i + 1 < argc) trace_traps = (uint32_t)strtoul(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--auto-test")) auto_test = true;
    }

    if (!bios) {
        fprintf(stderr, "Usage: %s --bios <elf|bin> [--kernel Image] [--initrd cpio.gz] [--dtb virt.dtb] [--auto-test]\n", argv[0]);
        return 2;
    }

    Machine *m = machine_create(ram_mb * 1024ULL * 1024ULL);
    if (!m) { fprintf(stderr, "alloc failed\n"); return 2; }
    m->cpu.trace_traps = trace_traps;

    Capture cap = {0};
    if (log_path) cap.logf = fopen(log_path, "wb");
    m->on_tx = on_tx;
    m->tx_ctx = &cap;

    size_t sz = 0;
    uint8_t *buf = slurp(bios, &sz);
    if (!buf) return 2;
    uint64_t entry = RAM_BASE;
    if (sz >= 4 && buf[0] == 0x7F && buf[1] == 'E' && buf[2] == 'L' && buf[3] == 'F') {
        if (!machine_load_elf(m, buf, sz, &entry)) { fprintf(stderr, "bad bios elf\n"); return 2; }
    } else {
        if (!machine_load_raw(m, buf, sz, RAM_BASE)) { fprintf(stderr, "bad bios bin\n"); return 2; }
        entry = RAM_BASE;
    }
    free(buf);

    if (kernel) {
        buf = slurp(kernel, &sz);
        if (!buf || !machine_load_raw(m, buf, sz, 0x80200000ULL)) return 2;
        free(buf);
    }
    if (initrd) {
        buf = slurp(initrd, &sz);
        if (!buf || !machine_load_raw(m, buf, sz, 0x82000000ULL)) return 2;
        free(buf);
    }
    if (dtb) {
        buf = slurp(dtb, &sz);
        if (!buf || !machine_load_raw(m, buf, sz, 0x83800000ULL)) return 2;
        free(buf);
    }

    m->cpu.pc = entry;
    m->cpu.x[10] = 0;           /* a0 = hartid */
    m->cpu.x[11] = 0x83800000ULL; /* a1 = DTB addr (for OpenSBI fw_jump.bin) */

    struct { const char *feed; const char *expect; } cmds[] = {
        { "uname -a\n", "Linux" },
        { "cat /proc/cpuinfo\n", "processor" },
        { "cat /proc/meminfo\n", "MemTotal" },
        { "cat /proc/interrupts\n", "CPU0" },
        { "ls /\n", "proc" },
        { "free\n", "Mem:" },
    };
    const int ncmds = 6;
    int stage = 0;
    size_t stage_mark = 0;

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);

    uint64_t total = 0;
    while (total < max_steps && !m->cpu.halted) {
        uint32_t step = rv64_run_batch(m, 100000);
        total += step;
        if (auto_test && cap.acc) {
            if (stage == 0) {
                if (strstr(cap.acc, "/ # ") || strstr(cap.acc, "~ # ")) {
                    stage_mark = cap.len;
                    for (const char *p = cmds[0].feed; *p; p++) uart_push_rx(m, (uint8_t)*p);
                    stage = 1;
                }
            } else if (stage <= ncmds) {
                if (tail_contains(&cap, stage_mark, cmds[stage - 1].expect)) {
                    if (stage == ncmds) {
                        for (const char *p = "poweroff\n"; *p; p++) uart_push_rx(m, (uint8_t)*p);
                        /* Give kernel a brief slice to halt, or break */
                        for (int k = 0; k < 20 && !m->cpu.halted; k++) total += rv64_run_batch(m, 100000);
                        break;
                    }
                    stage_mark = cap.len;
                    for (const char *p = cmds[stage].feed; *p; p++) uart_push_rx(m, (uint8_t)*p);
                    stage++;
                }
            }
        }
    }

    clock_gettime(CLOCK_MONOTONIC, &t1);
    double secs = (t1.tv_sec - t0.tv_sec) + (t1.tv_nsec - t0.tv_nsec) / 1e9;
    double mips = secs > 0 ? (total / 1e6) / secs : 0;

    bool ok = !auto_test || (stage == ncmds && cap.acc && tail_contains(&cap, 0, "Mem:"));
    fprintf(stderr, "\n::VERDICT:: %s steps=%llu seconds=%.3f mips=%.1f halted=%u pc=0x%llx\n",
            ok ? "PASS" : "FAIL", (unsigned long long)total, secs, mips,
            m->cpu.halted, (unsigned long long)m->cpu.pc);

    if (cap.logf) fclose(cap.logf);
    free(cap.acc);
    machine_destroy(m);
    return ok ? 0 : 1;
}
