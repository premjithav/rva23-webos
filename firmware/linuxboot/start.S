    .section .text.boot
    .globl _start
/* M-mode shim for Linux boot: delegate traps/IRQs to S-mode, provide
 * SBI v2.0 (BASE/TIME/sPI/DBCN/HSM/SRST + legacy putchar), then jump to
 * the kernel at 0x80200000 with a0=hartid, a1=DTB address (0x83800000). */
_start:
    la   t0, __bss_start
    la   t1, __bss_end
1:  bgeu t0, t1, 2f
    sd   zero, 0(t0)
    addi t0, t0, 8
    j    1b
2:  la   sp, _mstack_top
    csrw mscratch, sp        # dedicated M-handler stack inside reserved 0x80000000..0x80200000
    la   t0, mtrap
    csrw mtvec, t0
    li   t0, 0xB1FF          # medeleg: delegate exceptions except ecall-from-S (9) & ecall-from-M (11)
    csrw medeleg, t0
    li   t0, 0x222           # mideleg: SSIP | STIP | SEIP
    csrw mideleg, t0
    li   t0, -1
    csrw mcounteren, t0
    csrw scounteren, t0        # like OpenSBI: let S/U-mode read cycle/time/instret (vDSO rdtime)
    li   t0, (1 << 7)        # mie.MTIE
    csrs mie, t0
    li   t0, (1 << 11) | (1 << 7)   # MPP=S, MPIE=1
    csrw mstatus, t0
    li   t0, 0x80200000      # kernel entry
    csrw mepc, t0
    csrr a0, mhartid
    li   a1, 0x83800000      # DTB address (inside 64 MiB layout)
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
    li   t1, 9               # ecall from S-mode
    bne  t0, t1, mtrap_fault

    li   t0, 0x01            # legacy console putchar
    beq  a7, t0, sbi_legacy_putchar
    li   t0, 0x10            # BASE
    beq  a7, t0, sbi_base
    li   t0, 0x54494D45      # TIME
    beq  a7, t0, sbi_time
    li   t0, 0x735049        # sPI
    beq  a7, t0, sbi_ipi
    li   t0, 0x4442434E      # DBCN
    beq  a7, t0, sbi_dbcn
    li   t0, 0x48534D        # HSM
    beq  a7, t0, sbi_hsm
    li   t0, 0x53525354      # SRST
    beq  a7, t0, sbi_srst
    j    sbi_notsup

sbi_legacy_putchar:
    li   t0, 0x10000000
    sb   a0, 0(t0)
    li   a0, 0
    li   a1, 0
    j    ecall_done

sbi_base:
    li   t0, 0
    beq  a6, t0, sbi_base_spec
    li   t0, 1
    beq  a6, t0, sbi_base_impl_id
    li   t0, 2
    beq  a6, t0, sbi_base_impl_ver
    li   t0, 3
    beq  a6, t0, sbi_base_probe
    li   t0, 6
    ble  a6, t0, sbi_ret_zero  # mvendorid/marchid/mimpid -> 0
    j    sbi_notsup
sbi_base_spec:
    li   a0, 0
    li   a1, (2 << 24)       # SBI v2.0
    j    ecall_done
sbi_base_impl_id:
    li   a0, 0
    li   a1, 0x52563233
    j    ecall_done
sbi_base_impl_ver:
    li   a0, 0
    li   a1, 1
    j    ecall_done
sbi_base_probe:
    li   t0, 0x10
    beq  a0, t0, sbi_probe_yes
    li   t0, 0x54494D45
    beq  a0, t0, sbi_probe_yes
    li   t0, 0x735049
    beq  a0, t0, sbi_probe_yes
    li   t0, 0x4442434E
    beq  a0, t0, sbi_probe_yes
    li   t0, 0x48534D
    beq  a0, t0, sbi_probe_yes
    li   t0, 0x53525354
    beq  a0, t0, sbi_probe_yes
    li   a0, 0
    li   a1, 0
    j    ecall_done
sbi_probe_yes:
    li   a0, 0
    li   a1, 1
    j    ecall_done

sbi_time:
    bnez a6, sbi_notsup
    li   t0, 0x2004000       # CLINT mtimecmp
    sd   a0, 0(t0)
    li   t2, 32              # clear STIP (bit 5)
    csrc mip, t2
    j    sbi_ret_zero

sbi_ipi:
    bnez a6, sbi_notsup
    li   t0, 1
    and  t0, a0, t0
    beqz t0, sbi_ret_zero
    li   t1, 0x2000000       # CLINT msip hart0
    li   t2, 1
    sw   t2, 0(t1)
    j    sbi_ret_zero

sbi_dbcn:
    li   t0, 2               # FID 2: debug_console_write_byte
    beq  a6, t0, sbi_dbcn_byte
    bnez a6, sbi_notsup      # FID 0: debug_console_write (a0=num_bytes, a1=addr_lo, a2=addr_hi)
    beqz a0, sbi_ret_zero
    mv   t0, a1              # phys addr
    mv   t1, a0              # count
    li   t2, 0x10000000
1:  lbu  t3, 0(t0)
    sb   t3, 0(t2)
    addi t0, t0, 1
    addi t1, t1, -1
    bnez t1, 1b
    mv   a1, a0              # bytes written
    li   a0, 0
    j    ecall_done
sbi_dbcn_byte:
    li   t0, 0x10000000
    sb   a0, 0(t0)
    j    sbi_ret_zero

sbi_hsm:
    li   t0, 2               # FID 2: hart_get_status
    bne  a6, t0, sbi_notsup
    bnez a0, sbi_hsm_inv
    li   a0, 0
    li   a1, 0               # STARTED
    j    ecall_done
sbi_hsm_inv:
    li   a0, -3              # SBI_ERR_INVALID_PARAM
    li   a1, 0
    j    ecall_done

sbi_srst:
    bnez a6, sbi_notsup
    li   t0, 0x100000        # SiFive test finisher
    li   t1, 0x5555
    sw   t1, 0(t0)
1:  wfi
    j    1b

sbi_ret_zero:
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
    bne  t0, t1, mtrap_fault
    li   t2, 32              # STIP
    csrs mip, t2
    li   t2, -1
    li   t1, 0x2004000
    sd   t2, 0(t1)
    j    mtrap_done

mtrap_fault:
    /* Print "[MTRAP]\n" to UART so no fault can ever hang silently */
    li   t0, 0x10000000
    li   t1, '['; sb t1, 0(t0)
    li   t1, 'M'; sb t1, 0(t0)
    li   t1, 'T'; sb t1, 0(t0)
    li   t1, 'R'; sb t1, 0(t0)
    li   t1, 'A'; sb t1, 0(t0)
    li   t1, 'P'; sb t1, 0(t0)
    li   t1, ']'; sb t1, 0(t0)
    li   t1, '\n'; sb t1, 0(t0)
    li   t0, 0x100000        # signal failure exit if SiFive test finisher is mapped
    li   t1, 0x3333
    sw   t1, 0(t0)
1:  wfi
    j    1b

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
