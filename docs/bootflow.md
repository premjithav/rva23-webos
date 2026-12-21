# Boot Flow

Target: QEMU `virt` machine, OpenSBI direct Linux boot (no U-Boot) —
the same shape as the verified ktock/qemu-wasm riscv64 example.
Phase 3 modifies only the rootfs strategy (initramfs instead of the
example's ext2-on-virtio image).

```
Reset ──► MROM (QEMU virt boot ROM, 0x1000)
            │  jumps to firmware in DRAM-flash window / -bios image
            ▼
OpenSBI fw_dynamic (M-mode, linked at 0x80000000)
  • hart bring-up, CLINT/ACLINT timer+IPI init
  • builds/uses DTB passed by QEMU (a1 = DTB address)
  • SBI console/timer/IPI services for the supervisor
            │  fw_dynamic payload entry = kernel entry
            ▼
Linux kernel Image (S-mode, entered at DRAM + 0x200000)
  • earlycon/UART0 console (16550 @ 0x10000000)
  • parses DTB: memory size, PLIC/clint, CPU node, cmdline
  • initramfs unpacked as rootfs (Phase 3 target)
            ▼
BusyBox init (/etc/init.d/rcS)
  • mounts proc/sys/dev, starts shell on console
            ▼
Interactive shell ──► (Phase 4/5) framebuffer + GUI on top
```

## Stepwise detail

1. **Reset:** QEMU `virt` starts the hart at the MROM; with a firmware
   image present (`-bios fw_dynamic.bin` or QEMU's bundled OpenSBI in
   `pc-bios`), control reaches OpenSBI at `0x80000000`.
2. **OpenSBI:** initialises M-mode, sets up PMP/t delegation per
   `fw_dynamic` payload info, registers SBI timer/IPI extensions, then
   jumps to the payload (kernel) with `a0 = hartid`, `a1 = DTB pointer`.
3. **Kernel:** RISC-V Linux head code relocates as needed, parses the
   DTB (RAM size from `-m`, PLIC/CLINT topology from the generated FDT),
   initialises the 8250/16550 UART driver for `console=ttyS0`.
4. **Rootfs:** Phase 3 goal is a compressed initramfs (BusyBox) so no
   block device is required; the ktock example instead uses an ext2
   `rootfs.bin` on `/dev/vda` (virtio) — kept as fallback.
5. **Init:** BusyBox `init` runs `/etc/init.d/rcS`, mounts `/proc`,
   `/sys`, `/dev`, and spawns the interactive shell.
6. **GUI (Phase 5):** only after the console shell is proven; the
   framebuffer device is a Phase 4 deliverable (see `memory-map.md`).

## Acceptance evidence (Phase 3)

Boot is only reported successful when these run *inside the guest*:
`uname -a`, `cat /proc/cpuinfo`, `cat /proc/meminfo`,
`cat /proc/interrupts`, `ls /`, `free`.
