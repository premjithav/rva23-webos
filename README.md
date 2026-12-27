# RV64GC WebOS

A browser-based RISC-V application processor that boots a real Linux
operating system inside a desktop web browser, using QEMU compiled to
WebAssembly. The guest runs entirely on the visitor's machine — there is
no remote Linux server.

**Status: Phase 0 (repository investigation & architecture) complete,
pending approval.** No emulator, firmware, or kernel code is implemented
yet. Nothing in this project is RVA23-compliant yet, and it will not be
labelled as such until the full RVA23S64 profile is implemented and
validated (see `docs/isa-support.md`).

## Vision

1. Open the project website.
2. Download the VM artifacts (QEMU-WASM module, OpenSBI, Linux kernel, rootfs).
3. Click **Start Virtual Machine**.
4. OpenSBI initialises the machine, Linux boots, BusyBox starts userspace.
5. A framebuffer desktop appears; keyboard/mouse interact with the guest.
6. An optional engineering dashboard exposes registers, CSRs, memory,
   interrupts and the boot flow.

## Architecture (summary)

```
Browser page (HTML/CSS/JS, Web Worker)
  └─ QEMU system-riscv64 compiled to WebAssembly (TCG, single-threaded first)
       ├─ OpenSBI firmware (fw_dynamic)          — M-mode
       ├─ Linux RISC-V kernel                    — S-mode
       ├─ BusyBox initramfs                      — U-mode
       └─ virt machine: CLINT/ACLINT, PLIC, 16550 UART, virtio
```

## Phased plan

| Phase | Goal | Status |
|---|---|---|
| 0 | Repository analysis & architecture | **Complete — awaiting approval** |
| 1 | QEMU WebAssembly build (pinned) | Not started |
| 2 | RV64 bare-metal execution + UART console | Not started |
| 3 | Real Linux boot (OpenSBI + kernel + BusyBox) | Not started |
| 4 | Framebuffer display + input | Not started |
| 5 | Lightweight graphical environment | Not started |
| 6 | Incremental RVA23 implementation & validation | Not started |
| 7 | Engineering debugger dashboard | Not started |
| 8 | Optimization & public release | Not started |

See `docs/development-roadmap.md` for acceptance criteria per phase and
`docs/repository-evaluation.md` for the evidence behind the strategy.

## Development

- Target machine: QEMU `virt`, 1×RV64 CPU initially, 256 MiB RAM,
  800×600 framebuffer target (Phase 4), UART serial console.
- Emulator base under evaluation: `ktock/qemu-wasm` master
  `0ef7b4e` (QEMU 8.2.0) — see evaluation for the RVA23 upgrade risk.
- Branches: `development` integration branch; one `phase-NN-*` branch
  per phase, merged via PR only after acceptance criteria pass.
- Every result reported in the docs is backed by an executed build/test;
  unverified items are explicitly marked *not verified*.

## License

MIT — see `LICENSE`. Upstream components keep their own licenses
(QEMU GPL-2.0, OpenSBI BSD-2-Clause, Linux GPL-2.0, BusyBox GPL-2.0).
