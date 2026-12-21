    .section .text.boot
    .globl _start
_start:
    la   sp, _stack_top
    la   t0, _stack_top
    li   t1, 0x10000
    sub  t0, t0, t1
    csrw mscratch, t0        # dedicated M-handler stack, clear of the S stack
    la   t0, __bss_start
    la   t1, __bss_end
1:  beq  t0, t1, 2f
    sd   zero, 0(t0)
    addi t0, t0, 8
    j    1b
2:  la   t0, mtrap
    csrw mtvec, t0
    li   t0, 0xB1F3          # medeleg: exceptions except ecall-from-S/M
    csrw medeleg, t0
    li   t0, 0x222           # mideleg: SSIP | STIP | SEIP
    csrw mideleg, t0
    li   t0, -1
    csrw mcounteren, t0
    li   t0, (1 << 7)        # mie.MTIE: let CLINT timer reach the M handler
    csrs mie, t0
    li   t0, (1 << 11) | (1 << 7)   # MPP=S-mode, MPIE=1
    csrw mstatus, t0
    la   t0, smode_main
    csrw mepc, t0
    csrr a0, mhartid
    li   a1, 0               # no DTB in this bare-metal test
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
    # ---- SBI ecall from S-mode: a7=ext, a6=func, args a0.. ----
    li   t0, 0x54494D45      # TIME
    beq  a7, t0, sbi_time
    li   t0, 0x42415345      # BASE
    beq  a7, t0, sbi_base
    li   a0, -2              # SBI_ERR_NOT_SUPPORTED
    li   a1, 0
    j    mepc_advance
sbi_time:
    bnez a6, sbi_notsup
    li   t0, 0x2004000       # CLINT mtimecmp
    sd   a0, 0(t0)
    csrr t1, mip
    li   t2, -33             # ~STIP (bit5)
    and  t1, t1, t2
    csrw mip, t1             # clear STIP: new deadline in the future
    li   a0, 0
    li   a1, 0
    j    ecall_done
sbi_base:
    bnez a6, sbi_base_probe
    li   a0, (3 << 24)       # SBI spec version 3.0
    li   a1, 0
    j    ecall_done
sbi_base_probe:
    li   t0, 3               # probe extension id in a0
    bne  a0, t0, sbi_notsup  # only TIME (3) is probed by our test hub
    li   a0, 0
    li   a1, 0
    j    mepc_advance
sbi_notsup:
    li   a0, -2
    li   a1, 0
ecall_done:
    sd   a0, 64(sp)          # preserve SBI return values across reg restore
    sd   a1, 72(sp)
mepc_advance:
    csrr t0, mepc
    addi t0, t0, 4
    csrw mepc, t0
    j    mtrap_done
mtrap_interrupt:
    andi t0, t0, 0xff
    li   t1, 7               # machine timer interrupt
    bne  t0, t1, mtrap_loop
    li   t2, 32              # STIP bit
    csrs mip, t2             # inject supervisor timer interrupt
    li   t2, -1
    li   t1, 0x2004000
    sd   t2, 0(t1)           # disarm CLINT until next set_timer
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

    .align 4
    .globl strap
strap:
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
    call strap_c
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
    sret
