# Development Log

## 2026-12-20 — Phase 0: repository investigation & architecture

**Work completed**

- Inspected `ktock/qemu-wasm` at `master` `0ef7b4e2814b231705d8371dd7997f5b72e70baf`
  (2025-09-04): verified QEMU **8.2.0** base (`VERSION`), Emscripten
  **3.1.50** pin in `Dockerfile`, `riscv64-softmmu` target config, and
  the bundled `examples/riscv64` Linux demo (Linux v6.1, BusyBox 1.36.1
  ext2 rootfs on virtio, `-m 512M -machine virt`, serial console).
  Full shallow clone (195 MB) inspected locally.
- Inspected upstream `qemu/qemu` tag **v11.1.4**:
  `target/riscv/cpu.c` defines RVA22U64/S64 and RVA23U64/S64 profiles;
  `hw/riscv/virt.c` memory map extracted into `memory-map.md`.
- Cloned `riscv-software-src/opensbi` (HEAD `c1f992f`, 2026-12-20;
  in-tree version **1.9**): `firmware/fw_dynamic.*` and
  `platform/generic` present, SBI library complete.
- Read `riscv/riscv-isa-manual` `src/profiles/rva23.adoc` (RVA23U64/S64
  mandates) and `riscv-non-isa/riscv-arch-test` README (ACT4 framework
  + RVA23 certification doc) via GitHub API/raw — the arch-test repo is
  ~600 MB so it was evaluated without a full clone.
- Wrote Phase 0 docs: `repository-evaluation.md`, `architecture.md`,
  `bootflow.md`, `memory-map.md`, `isa-support.md`, this log, roadmap,
  README, CONTRIBUTING, CI validation workflow.
- Git: initialised on `development`, created `phase-00-architecture`.

**Build/test results:** none applicable — no code built in Phase 0 by
design. Doc validation via `scripts/check-docs.sh` (see CI).

**Problems encountered**

- ktock base (QEMU 8.2) predates RVA23 profiles; upstream rebase is
  the project's top risk (R1 in the evaluation).
- IEEE/Semantic-Scholar style endpoints were not needed in Phase 0;
  LinkedIn-style bot walls encountered only in unrelated prior work.

**Next steps:** approval of Phase 0 findings → Phase 1 (Docker build
environment + reproduce qemu-wasm riscv64 build at the pinned revision).

## 2026-12-21 — Phase 0 approved & merged; Phase 1 started

- Phase 0 findings **approved by project lead**; PR #1
  (`phase-00-architecture` → `development`) merged as `4f05d02`.
  CI (`validate`) passed on the phase branch.
- Created `phase-01-qemu-wasm` branch from merged `development`.
- Phase 1 scope (next): Docker/Emscripten 3.1.50 environment at the
  pinned qemu-wasm revision `0ef7b4e`, then build
  `qemu-system-riscv64` (riscv64-softmmu) and validate it loads/runs
  in a desktop browser. No build results claimed yet.
