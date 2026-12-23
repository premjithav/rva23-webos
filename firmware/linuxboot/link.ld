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
        . = ALIGN(16);
        . += 0x4000; /* 16 KiB M-mode trap stack inside reserved 0x80000000..0x80200000 */
        _mstack_top = .;
        __bss_end = .;
    }
}
