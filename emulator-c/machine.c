#include "riscv.h"
#include <stdlib.h>
#include <string.h>

Machine *machine_create(uint64_t ram_size) {
    Machine *m = (Machine *)calloc(1, sizeof(Machine));
    if (!m) return NULL;
    m->ram = (uint8_t *)calloc(1, ram_size);
    if (!m->ram) { free(m); return NULL; }
    m->ram_size = ram_size;
    m->uart_dll = 1;
    m->clint_mtimecmp = ~0ULL;
    cpu_reset(&m->cpu);
    return m;
}

void machine_destroy(Machine *m) {
    if (!m) return;
    free(m->ram);
    free(m);
}

bool machine_load_raw(Machine *m, const void *buf, size_t len, uint64_t paddr) {
    if (paddr < RAM_BASE) return false;
    uint64_t off = paddr - RAM_BASE;
    if (off > m->ram_size || len > m->ram_size - off) return false;
    memcpy(m->ram + off, buf, len);
    return true;
}

bool machine_load_elf(Machine *m, const void *buf, size_t len, uint64_t *entry_out) {
    const uint8_t *b = (const uint8_t *)buf;
    if (len < 64) return false;
    if (b[0] != 0x7F || b[1] != 'E' || b[2] != 'L' || b[3] != 'F') return false;
    if (b[4] != 2) return false; /* ELF64 */

    uint64_t entry = 0, phoff = 0;
    uint16_t phentsize = 0, phnum = 0;
    memcpy(&entry, b + 24, 8);
    memcpy(&phoff, b + 32, 8);
    memcpy(&phentsize, b + 54, 2);
    memcpy(&phnum, b + 56, 2);

    for (uint16_t i = 0; i < phnum; i++) {
        size_t off = (size_t)phoff + (size_t)i * phentsize;
        if (off + 56 > len) return false;
        uint32_t type = 0;
        memcpy(&type, b + off, 4);
        if (type != 1) continue; /* PT_LOAD */
        uint64_t poff = 0, paddr = 0, filesz = 0, memsz = 0;
        memcpy(&poff, b + off + 8, 8);
        memcpy(&paddr, b + off + 24, 8);
        memcpy(&filesz, b + off + 32, 8);
        memcpy(&memsz, b + off + 40, 8);
        if (poff + filesz > len) return false;
        if (paddr < RAM_BASE) return false;
        uint64_t dst = paddr - RAM_BASE;
        if (dst + memsz > m->ram_size) return false;
        memcpy(m->ram + dst, b + poff, (size_t)filesz);
        if (memsz > filesz) memset(m->ram + dst + filesz, 0, (size_t)(memsz - filesz));
    }
    if (entry_out) *entry_out = entry;
    m->cpu.pc = entry;
    return true;
}
