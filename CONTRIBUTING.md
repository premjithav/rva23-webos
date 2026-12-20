# Contributing

## Branch strategy

- `development` — integration branch. Never commit phase work directly.
- `phase-00-architecture`, `phase-01-qemu-wasm`, `phase-02-rv64-firmware`,
  `phase-03-linux-boot`, `phase-04-framebuffer`, `phase-05-linux-gui`,
  `phase-06-rva23-support`, `phase-07-debugger`, `phase-08-release` —
  one branch per phase.
- A phase branch merges into `development` by PR **only** when its
  acceptance criteria in `docs/development-roadmap.md` pass with
  executed evidence (build logs, in-guest command output, screenshots
  where relevant). No force-pushes; no history rewrites.

## Commit messages

Conventional style, e.g.:

```
feat(emulator): add RV64 QEMU WebAssembly build
feat(firmware): integrate OpenSBI generic platform
feat(kernel): add minimal Linux boot configuration
feat(browser): implement UART terminal bridge
feat(display): add framebuffer rendering
docs: update RVA23 compliance status
```

## Engineering rules (non-negotiable)

1. One phase at a time; never skip acceptance criteria.
2. Never fabricate build/test results. Mark anything unverified
   explicitly as *not verified*.
3. Pin all critical dependencies (full commit SHA or release tag).
4. Keep emulator patches minimal, numbered, and documented in
   `emulator/patches/` — prefer zero patches and upstream configs.
5. Guest execution stays 100% in-browser; no remote execution service.
6. "RVA23" names the target profile only — no compliance claim
   without Phase 6 validation evidence.
7. Update `docs/development-log.md` and `docs/development-roadmap.md`
   in the same PR as the work they describe.
