# ISA Support / RVA23 Profile

Source of truth: `riscv/riscv-isa-manual` `src/profiles/rva23.adoc`
(RVA23U64 + RVA23S64), cross-checked against QEMU v11.1.4
`target/riscv/cpu.c` profile tables during Phase 0.

**Current status: nothing is implemented or validated yet.**
This document is the Phase 6 target manifest.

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

## Implementation status

| Item | QEMU 8.2 (ktock pin) | QEMU v11.1.4 (upstream ref) | This project |
|---|---|---|---|
| RV64I/M/A/F/D/C baseline | present (verify in Ph.1) | present | Not started |
| RVA22U64/S64 named profiles | partial (8.2-era) | present in `cpu.c` | Not started |
| RVA23U64 profile | absent | present in `cpu.c` | Not started |
| RVA23S64 profile (incl. Sha, Sstc, Svnapot, Ssnpm) | absent | present in `cpu.c` | Not started |
| ACT4 arch-test validation | n/a | n/a | Phase 6/8, not run |

## Rules

- The string "RVA23" in this repo names the *target profile*, never a
  compliance claim, until Phase 6 validation evidence exists.
- Linux booting on an RV64 model does **not** imply RVA23 compliance.
- Phase 6 must produce an extension-by-extension manifest with a
  per-extension evidence link (test name + result), generated from
  actual runs — not copied from QEMU documentation.
