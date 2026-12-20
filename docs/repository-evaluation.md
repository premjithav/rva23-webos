# Repository Evaluation (Phase 0)

Investigated 2026-12-20. Revisions are as accessed on that date.
"Verified" means read from the actual tree/configs of the pinned
revision — not assumed from upstream documentation.

## Summary table

| Repository | Revision used | Role in project | Verdict |
|---|---|---|---|
| ktock/qemu-wasm | `master` @ `0ef7b4e2814b231705d8371dd7997f5b72e70baf` (2025-09-04) | Browser build base | **Usable, with major version risk** |
| qemu/qemu | tag `v11.1.4` (investigation reference) | Long-term upstream target | Has full RVA23 profiles |
| riscv-software-src/opensbi | tag `v1.9` (`master` @ `c1f992f`, 2026-12-20) | M-mode firmware | Ready |
| riscv/riscv-isa-manual | `main` @ accessed 2026-12-20 | RVA23 profile spec | Source of truth for Phase 6 |
| riscv-non-isa/riscv-arch-test | default branch `act4` @ accessed 2026-12-20 | Architectural compliance tests (Phase 6/8) | Usable via ACT4 framework, heavyweight |

## 1. ktock/qemu-wasm (`0ef7b4e`, QEMU **8.2.0** base)

Verified from tree/Dockerfile/README at that revision:

- **CPU/module:** `wasm32` target, Emscripten **3.1.50** pinned in the
  Dockerfile (`EMSDK_VERSION_QEMU=3.1.50`, comment: *"TODO: support
  recent version"*). glib 2.75.0, zlib 1.3.1, pixman 0.42.2 built in the
  same Dockerfile.
- **TCG in browser:** README build flags include `-pthread`,
  `-sPROXY_TO_PTHREAD=1`, `-sASYNCIFY=1`, `-sTOTAL_MEMORY=2300MB`,
  `-sWASM_BIGINT`, mimalloc, xterm-pty JS library, ES6 export.
  Multi-threaded TCG (MTTCG) is *supported by the port* but the bundled
  riscv64 example runs single-threaded by default
  (`-accel tcg,tb-size=500`; `thread=multi,smp=4` is commented out).
- **RISC-V 64 support:** `configs/targets/riscv64-softmmu.mak` exists
  (`TARGET_ARCH=riscv64`, `TARGET_SUPPORTS_MTTCG=y`, FDT enabled).
  A complete `examples/riscv64/` demo exists: Linux **v6.1** kernel
  (`linux_rv64_config`), BusyBox **1.36.1** static rootfs as an ext2
  image on virtio (`/dev/vda`, `root=/dev/vda`), launched with
  `-machine virt -m 512M -nographic -nic none -kernel Image -append console=ttyS0`.
  So a browser-booted RISC-V Linux has already been demonstrated by
  this fork — but pinned to old components.
- **Missing / limitations:**
  - QEMU **8.2.0 predates the RVA23 CPU profiles** (upstream added
    `rva22u64/s64` around 8.2-era named features and `rva23u64/s64`
    later; the v11.1.4 `target/riscv/cpu.c` inspected for Phase 0 has
    all four profiles). A stock ktock build therefore **cannot claim
    RVA23** and offers older CPU models only.
  - Emscripten 3.1.50 is old; modernising it is untested territory.
  - No framebuffer/GUI example for riscv64 (x86_64/AArch64 examples
    use VGA/virtio-gpu paths that do not transfer directly).
  - `TOTAL_MEMORY=2300MB` in upstream examples is far above our
    Phase 2/3 needs and must be reduced/measured, not copied blindly.
- **Reusable:** Docker build recipe, riscv64 example boot recipe
  (kernel config + BusyBox `rcS` + launch args) as the Phase 1/3
  starting point, xterm-pty terminal integration pattern.
- **Required patches (expected):** minimal — first try *zero* patches
  and reproduce the riscv64 example; patch only what the pinned build
  proves necessary. Any rebase onto modern QEMU is a separate,
  explicitly-risk-assessed effort (Phase 6 prerequisite).

## 2. qemu/qemu (`v11.1.4` reference)

- `target/riscv/cpu.c` defines `RVA22U64`, `RVA22S64`, `RVA23U64`,
  `RVA23S64` profiles (parent-chained named-feature sets) — i.e.
  upstream ≥ this version models the RVA23 profile names and enables
  their mandatory extensions in TCG. This is the long-term target for
  Phase 6; compliance still requires arch-test validation, profile
  presence in `-cpu help`/property defaults is not proof.
- `hw/riscv/virt.c` memory map verified (see `memory-map.md`):
  CLINT/ACLINT, PLIC (or APLIC/IMSIC with AIA), 16550 UART at
  `0x10000000`, virtio-mmio, flash, PCIe ECAM/MMIO, DRAM at
  `0x80000000`.
- KVM/AIA paths exist upstream but are irrelevant in-browser (TCG only).

## 3. riscv-software-src/opensbi (`v1.9`)

- Version in-tree reports **1.9** (`OPENSBI_VERSION_MINOR 9`).
- `firmware/fw_dynamic.*` present — the payload firmware QEMU `virt`
  loads by default (from `pc-bios/opensbi-riscv64-generic-fw_dynamic.bin`)
  and the one we will build/pin ourselves for reproducibility.
- `platform/generic` is the DT-driven generic platform used by QEMU
  `virt`; no board-specific porting is needed.
- Library (`lib/sbi`) covers SBI console/timer/IPI/hart-extension —
  everything Phase 3 needs. No patches anticipated.

## 4. riscv/riscv-isa-manual (`main`)

- `src/profiles/rva23.adoc` is the normative RVA23U64/RVA23S64
  definition used for `isa-support.md`. Key mandates cross-checked
  against QEMU's profile tables: V + Zvfhmin/Zvbb/Zvkt/Zicond/Zimop/
  Zcmop/Zcb/Zfa/Zawrs/Supm (U64); Svpadpot→Svnapot, Sstc, Sscofpmf,
  Ssnpm, Ssu64xl, Sha, Ss1p13, Sv39/Svbare/Svade/Svpbmt/Svinval (S64).

## 5. riscv-non-isa/riscv-arch-test (`act4`)

- ACT4 framework: generates self-checking ELFs for a DUT from a UDB
  config + `rvmodel_macros.h` + linker script; expected results from
  the Sail reference model; a dedicated RVA23 certification doc exists.
- **Not a Phase 0–3 dependency.** It becomes relevant in Phase 6/8 and
  is heavyweight (large repo, Sail model build). Budget it as its own
  work package; do not gate early phases on it.

## Risk assessment

| # | Risk | Severity | Mitigation |
|---|---|---|---|
| R1 | ktock base is QEMU 8.2.0 — no RVA23 profiles; rebasing its patches to modern QEMU may be large | **High** | Phase 1 reproduces the proven 8.2 riscv64 example first; treat the modern-QEMU port as a separately-scoped Phase 6 task with its own go/no-go |
| R2 | Emscripten 3.1.50 vs modern toolchains (clang/meson/glib) bit-rot | Medium | Pin the Dockerfile exactly as-is for Phase 1; upgrade only with a dedicated patch series |
| R3 | Browser memory/pthread limits (WASM memory growth, `PROXY_TO_PTHREAD`, ASYNCIFY stack) | Medium | Start single-threaded, 256 MiB guest RAM; measure before enabling MTTCG |
| R4 | No display device on `virt` by default for a framebuffer desktop | Medium | Phase 4 evaluates virtio-gpu-pci/simpledrm vs a custom MMIO framebuffer; decide from evidence |
| R5 | Kernel/UFS rootfs sizing for GitHub Pages (demo must load reasonably fast) | Medium | initramfs (compressed cpio) preferred over ext2 image for Phase 3; measure artifact sizes |
| R6 | ACT4/Sail toolchain weight for compliance claims | Low (late) | Defer to Phase 6/8; never claim compliance without it |

## Phase 0 conclusion

A credible path exists: **pin ktock/qemu-wasm @ `0ef7b4e` (QEMU 8.2.0)
and reproduce its riscv64 Linux example (Phase 1→3)**, in parallel
tracking upstream QEMU v11.1.x as the Phase 6 RVA23 target. Proceed to
Phase 1 only after approval of this evaluation.
