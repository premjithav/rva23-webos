# ISA Support / RVA23 Profile

Source of truth: `riscv/riscv-isa-manual` `src/profiles/rva23.adoc`
(RVA23U64 + RVA23S64), cross-checked against QEMU v11.1.4
`target/riscv/cpu.c` profile tables during Phase 0.

**Current status (Step 6): RV64GC core implemented and Linux-boot-validated;
RVA23 profile extensions beyond RV64GC are not implemented. See the
implementation-status table below for the per-extension evidence.

## RVA23U64 mandatory (summary)

- Base: RV64I, little-endian
- From RVA22U64: M, A, F, D, C, B, U; Zicsr, Zicntr, Zihpm, Zic64b,
  Zicbom, Zicbop, Zicboz, Zicond is *new* (below), Zihintpause,
  Zihintntl is *new*, Zfhmin, Zkt; named cache features
  Ziccif/Ziccrse/Ziccamoa/Zicclsm/Za64rs
- New in RVA23U64: **V**, Zvfhmin, Zvbb, Zvkt, Zihintntl, Zicond,
  Zimop, Zcmop, Zcb, Zfa, Zawrs, Supm (pointer masking PMLEN 0 and 7)

## RVA23S64 mandatory (summary, on top of RVA23U64)

- Base: RV64I; privileged spec **Ss1p13**; satp: Svbare + Sv39
- From RVA22S64: Svade, Svpbmt, Svinval; named Ssccptr, Sstvecd,
  Sstvala, Sscounterenw
- New in RVA23S64: Zifencei (unprivileged), **Svnapot**, **Sstc**,
  Sscofpmf, Ssnpm (PMLEN 0/7 via senvcfg/henvcfg), Ssu64xl, **Sha**
  (augmented hypervisor extension)

## Implementation status (actual, 2026-12-27)

The product core is the custom C RV64GC emulator in `emulator-c/`
(compiled to a single-threaded ~37 KiB WASM module; native CLI build
`build/rva23-vm` from the same sources). It boots kernel.org Linux
6.12 + BusyBox to a shell and a simplefb desktop. **It is not
RVA23-compliant** and must not be described as such.

| Item | Status | Evidence |
|---|---|---|
| RV64I base | implemented | native CLI `--auto-test` PASS; browser boot |
| M extension | implemented | same runs (kernel uses mul/div) |
| A extension | implemented (LR/SC reservation) | kernel atomic paths during boot |
| F + D extensions | implemented (`fpu.c`, incl. FCSR) | guest binaries use FP ABI (lp64d) |
| C extension | implemented (`rvc.c`) | kernel `RISCV_ISA_C=y` boots |
| Zicsr / Zifencei | implemented | CSR-rich S-mode kernel + shim |
| Privilege M/S/U, Sv39 MMU | implemented | Linux boots in S-mode under the M-shim |
| CLINT, PLIC (32 src), 16550 UART | implemented | IRQs 10/11 + timer work in guest |
| Counters (cycle/time/instret) | implemented, gated by mcounteren/scounteren | vDSO `rdtime` works after shim sets scounteren (Step 3) |
| SBI (BASE/TIME/sPI/DBCN/HSM/SRST) | implemented in M-shim (`firmware/linuxboot/start.S`) | kernel `RISCV_SBI=y` boots |
| B extension (Zba/Zbb/Zbs, Zicond, ...) | **not implemented** | guest must be built for the RV64GC baseline (`-march=rv64imafdc...`); kernel config disables ZBA/ZBB/ZBKB etc. |
| V (vector), Zvfhmin, Zvbb | not implemented | — |
| Svnapot, Sstc, Svpbmt, Svinval, Sha, Sscofpmf, Ssnpm/Supm | not implemented | timer via CLINT+SBI TIME instead of Sstc |
| ACT4 riscv-arch-test validation | not run | no ACT4 ELF set in this environment; closest evidence is the native CLI auto-test (6 guest commands) + full Linux boot in Chrome/Firefox-layout checks |

Performance reference (measured): browser ~35 MIPS, native CLI
78.2 MIPS (`::VERDICT:: PASS steps=162000000 seconds=2.072`).

## Rules

- The string "RVA23" in this repo names the *target profile*, never a
  compliance claim, until Phase 6 validation evidence exists.
- Linux booting on an RV64 model does **not** imply RVA23 compliance.
- Phase 6 must produce an extension-by-extension manifest with a
  per-extension evidence link (test name + result), generated from
  actual runs — not copied from QEMU documentation.
