    .section .text.boot
    .globl _start
/* M-mode shim for Linux boot: delegate traps/IRQs to S-mode, provide a
 * minimal SBI (BASE/TIME/sPI), then jump to the kernel at 0x80200000
 * with a0=hartid, a1=DTB address (0x88000000). */
_start:
    la   sp, _stack_top
    la   t0, _stack_top
    li   t1, 0x10000
    sub  t0, t0, t1
    csrw mscratch, t0        # dedicated M-handler stack
    la   t0, __bss_start
    la   t1, __bss_end
1:  beq  t0, t1, 2f
    sd   zero, 0(t0)
    addi t0, t0, 8
    j    1b
2:  la   t0, mtrap
    csrw mtvec, t0
    li   t0, 0xB1F3          # medeleg (not ecall-from-S bit9, not ecall-from-M bit11)
    csrw medeleg, t0
    li   t0, 0x222           # mideleg: SSIP | STIP | SEIP
    csrw mideleg, t0
    li   t0, -1
    csrw mcounteren, t0
    li   t0, (1 << 7)        # mie.MTIE
    csrs mie, t0
    li   t0, (1 << 11) | (1 << 7)   # MPP=S, MPIE=1
    csrw mstatus, t0
    li   t0, 0x80200000      # kernel entry
    csrw mepc, t0
    csrr a0, mhartid
    li   a1, 0x88000000      # DTB address (fixed layout, see README/docs)
    mret

    .align 4
    .globl mtrap
mtrap:
    csrrw sp, mscratch, sp
    addi sp, sp, -256
    sd x1, 0(sp)
    sd x5, 40(sp)
    sd x6, 48(sp)
    sd x7, 56(sp)
    sd x10, 64(sp)
    sd x11, 72(sp)
    sd x12, 80(sp)
    sd x13, 88(sp)
    sd x14, 96(sp)
    sd x15, 104(sp)
    sd x16, 112(sp)
    sd x17, 120(sp)
    sd x18, 128(sp)
    sd x19, 136(sp)
    sd x20, 144(sp)
    sd x21, 152(sp)
    sd x22, 160(sp)
    sd x23, 168(sp)
    sd x24, 176(sp)
    sd x25, 184(sp)
    sd x26, 192(sp)
    sd x27, 200(sp)
    sd x28, 208(sp)
    sd x29, 216(sp)
    sd x30, 224(sp)
    sd x31, 232(sp)

    csrr t0, mcause
    bltz t0, mtrap_interrupt
    li   t1, 9
    bne  t0, t1, mtrap_loop
    li   t0, 0x54494D45      # TIME
    beq  a7, t0, sbi_time
    li   t0, 0x42415345      # BASE
    beq  a7, t0, sbi_base
    li   t0, 0x73504903      # sPI
    beq  a7, t0, sbi_ipi
    j    sbi_notsup
sbi_time:
    bnez a6, sbi_time_get
    li   t0, 0x2004000       # CLINT mtimecmp (a0 = deadline)
    sd   a0, 0(t0)
    csrr t1, mip
    li   t2, -33             # ~STIP
    and  t1, t1, t2
    csrw mip, t1
    li   a0, 0
    li   a1, 0
    j    ecall_done
sbi_time_get:
    li   t0, 1
    bne  a6, t0, sbi_notsup
    li   t0, 0x200BFF8       # CLINT mtime
    ld   t1, 0(t0)
    mv   a0, t1
    srli a1, t1, 32
    j    ecall_done
sbi_base:
    bnez a6, sbi_base_probe
    li   a0, (3 << 24)       # SBI spec version 3.0
    li   a1, 0
    j    ecall_done
sbi_base_probe:
    li   t0, 1               # probe: a0 = extension id; support TIME/BASE/sPI
    beq  a6, t0, sbi_notsup  # (func ids other than get_vedor_ext handled below)
    li   t0, 0x54494D45
    beq  a0, t0, sbi_probe_ok
    li   t0, 0x42415345
    beq  a0, t0, sbi_probe_ok
    li   t0, 0x73504903
    beq  a0, t0, sbi_probe_ok
    j    sbi_notsup
sbi_probe_ok:
    li   a0, 0
    li   a1, 0
    j    ecall_done
sbi_ipi:
    bnez a6, sbi_notsup
    li   t0, 1
    and  t0, a0, t0          # hartmask bit0 only (single hart)
    beqz t0, sbi_ipi_done
    li   t1, 0x2000000       # CLINT msip for hart0
    li   t2, 1
    sw   t2, 0(t1)
sbi_ipi_done:
    li   a0, 0
    li   a1, 0
    j    ecall_done
sbi_notsup:
    li   a0, -2
    li   a1, 0
ecall_done:
    sd   a0, 64(sp)
    sd   a1, 72(sp)
    csrr t0, mepc
    addi t0, t0, 4
    csrw mepc, t0
    j    mtrap_done
mtrap_interrupt:
    andi t0, t0, 0xff
    li   t1, 7               # machine timer
    bne  t0, t1, mtrap_loop
    li   t2, 32              # STIP
    csrs mip, t2
    li   t2, -1
    li   t1, 0x2004000
    sd   t2, 0(t1)
    j    mtrap_done
mtrap_loop:
    j    mtrap_loop
mtrap_done:
    ld x1, 0(sp)
    ld x5, 40(sp)
    ld x6, 48(sp)
    ld x7, 56(sp)
    ld x10, 64(sp)
    ld x11, 72(sp)
    ld x12, 80(sp)
    ld x13, 88(sp)
    ld x14, 96(sp)
    ld x15, 104(sp)
    ld x16, 112(sp)
    ld x17, 120(sp)
    ld x18, 128(sp)
    ld x19, 136(sp)
    ld x20, 144(sp)
    ld x21, 152(sp)
    ld x22, 160(sp)
    ld x23, 168(sp)
    ld x24, 176(sp)
    ld x25, 184(sp)
    ld x26, 192(sp)
    ld x27, 200(sp)
    ld x28, 208(sp)
    ld x29, 216(sp)
    ld x30, 224(sp)
    ld x31, 232(sp)
    addi sp, sp, 256
    csrrw sp, mscratch, sp
    mret
