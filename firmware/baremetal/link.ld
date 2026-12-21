ENTRY(_start)

SECTIONS {
    . = 0x80000000;
    .text.boot : { *(.text.boot) }
    .text      : { *(.text) *(.text.*) }
    .rodata    : { *(.rodata) *(.rodata.*) }
    .data      : { *(.data) *(.data.*) }
    .bss       : {
        __bss_start = .;
        *(.bss) *(.bss.*) *(COMMON)
        __bss_end = .;
    }
    /* Stack near the bottom of DRAM; guest RAM is >= 256 MiB. */
    PROVIDE(_stack_top = 0x81000000);
}
