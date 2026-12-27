# Development Roadmap

Rules: one phase at a time; a phase merges to `development` only when
its acceptance criteria have *executed evidence*; blockers are recorded
here, not worked around silently.

| Phase | Goal | Status | Acceptance criteria (evidence required) |
|---|---|---|---|
| 0 | Repository analysis & architecture | **Complete — merged 2026-12-21 (PR #1, merge `4f05d02`)** | `repository-evaluation.md`, `architecture.md`, `bootflow.md`, `memory-map.md`, `isa-support.md`, this roadmap, pinned revisions, risk list (R1–R6) |
| 1 | QEMU-WASM build at pinned `0ef7b4e` (QEMU 8.2, Emscripten 3.1.50) | **Complete — merged 2026-12-21 (PR #2, merge `0090059`); Chrome-validated, Firefox/Safari not yet tested** | Clean-machine Docker build from repo instructions; WASM+JS artifacts produced; module loads in desktop Chrome/Firefox/Safari; QEMU starts without crashing; build log committed to dev log |
| 2 | RV64 bare-metal execution | **Complete 2026-12-21 (Chrome-validated; Firefox/Safari untested) — PR pending** | Browser console shows guest firmware output; keyboard input reaches guest; VM start/stop/reset controls work repeatedly |
| 3 | Real Linux boot | **Complete — Chrome-validated 2026-12-23 (Firefox/Safari untested); `emulator-c/` 33 KB WASM + `fw-shim.elf` + Linux 6.12 + BusyBox** | Kernel init; DTB correct; initramfs mounts; BusyBox shell; in-guest `uname -a`, `/proc/cpuinfo`, `/proc/meminfo`, `/proc/interrupts`, `ls /`, `free` captured |
| 4 | Framebuffer | **Complete — Chrome-validated 2026-12-23 (Firefox/Safari untested); `simplefb` 640×480 `a8b8g8r8` over reserved RAM + `<canvas>`** | Linux graphical output in browser canvas; `fb0: simplefb registered!`; `fb-demo` pixel-verified on `<canvas>`; serial console unaffected |
| 5 | Lightweight GUI | **Complete — Chrome-validated 2026-12-23 (Firefox/Safari untested); `rva23-desktop` + PTY `/bin/sh` + File Manager + Editor over `/dev/fb0` & `/dev/input/event0`** | Real Linux processes power desktop/launcher/terminal/file-manager/editor; file ops persist in guest |
| 6 | Incremental RVA23 | Not started | Extension manifest with per-extension test evidence against RVA23U64 then RVA23S64; upstream-QEMU rebase decision recorded; **no compliance claim without ACT evidence** |
| 7 | Engineering debugger | Not started | Read-only regs/PC/privilege/CSRs/SATP/memory/IRQs/SBI trace/boot timeline from live guest |
| 8 | Optimization & release | Not started | Measured boot time/size budgets, browser matrix, regression CI, GitHub Pages live demo, known-limitations doc |

## Known blockers / open decisions

- **D1 (Phase 1):** Docker/Emscripten build of the 2025-pinned
  qemu-wasm may need host fixes — resolve inside Phase 1 scope only.
- **D2 (Phase 4):** framebuffer device choice (virtio-gpu vs custom
  MMIO + simplefb) — decide from a Phase 4 spike, record in
  `memory-map.md`.
- **D3 (Phase 6):** rebase target — upstream QEMU release to pin for
  RVA23 profiles (v11.1.x at time of writing), and how much of the
  ktock patch set still applies. Go/no-go gate before Phase 6 coding.
