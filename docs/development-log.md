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

## 2026-12-21 — Phase 1: QEMU-WASM build succeeded; browser-validated

**Build** (`scripts/build-qemu-wasm.sh`, submodule pinned `0ef7b4e`):

- Attempt 1: Dockerfile zlib URL 404 → patch `0001` (fossils `.tar.gz`).
- Attempt 2: same step, tar flag still `xJC` for gzip → patch `0001`
  corrected to `xzC`.
- Attempt 3: nested heredocs silently create no file under current
  Docker/BuildKit (minimal repro verified) → patch `0002` replaces
  them with equivalent `printf` commands (contents verified).
- Attempt 4: patch application order bug in our own series
  (0002 had been generated atop 0001) → regenerated clean.
- Attempt 5: Docker image built fully; QEMU configure failed at
  meson `dtc` wrap `git init` inside the read-only source mount →
  script now mounts the submodule writable (documented deviation).
- **Attempt 6: SUCCESS** — `[1432/1432] Linking target
  qemu-system-riscv64`, `BUILD OK`. Artifacts in `emulator/build/`
  (git-ignored): JS glue 223K, **WASM 40M**, worker 5.9K;
  SHA256SUMS recorded in the build log.

**Browser validation (headless Chrome, x86_64 Linux host):**

- Harness adapted from upstream `examples/riscv64` (xterm + xterm-pty),
  bare boot: `-machine virt -m 256M -nographic -nic none`, OpenSBI
  `fw_dynamic` preloaded to `/pack/`.
- Required serving fixes discovered: **COOP/COEP headers**
  (`SharedArrayBuffer is not defined` otherwise) and a **JavaScript
  MIME type for the extensionless glue file**.
- Result: module instantiates, QEMU starts, **OpenSBI boot output
  visible** (Boot HART 0, rv64imafdch, PMP domains, Next Mode S-mode) —
  screenshot `docs/evidence/phase1-opensbi-browser.png`.
- Not yet tested: Firefox, Safari, or a physical desktop Chrome
  session. No Linux kernel was booted (Phase 3).

**Also added:** placeholder console page at `browser/public/index.html`
(deployed copy at premjith.in/rva23/) and CI checks for it here and
in the premjithav.github.io repo.

**Next steps:** Phase 1 PR (this branch → `development`) after review;
then Phase 2 (bare-metal UART firmware + browser console product page).

## 2026-12-21 — Phase 1 approved & merged; Phase 2 started

- PR #2 (`phase-01-qemu-wasm` → `development`) **approved and merged**
  as `0090059`. Known Phase 1 limitation carried forward: browser
  validation was Chrome (headless) only — Firefox/Safari untested.
- Created `phase-02-rv64-firmware` branch from merged `development`.
- Phase 2 scope: bare-metal RV64 test firmware printing to the 16550
  UART, browser keyboard input, VM start/stop/reset controls in the
  product console page (replacing the Phase 1 dummy placeholder).
  No Phase 2 results claimed yet.

## 2026-12-21 — Phase 2: bare-metal RV64 firmware + browser console working

**Firmware** (`firmware/baremetal/`, built by `scripts/build-firmware.sh`
with `riscv64-unknown-elf-gcc`): `_start` at `0x80000000` sets up the
stack, clears BSS, polls the 16550 UART (`0x10000000`): prints a banner +
prompt, echoes input (Enter = newline prompt, backspace handling).
Built ELF: 5.9K, `elf64-littleriscv`.

**Harness validation (headless Chrome):** bare-metal boot via
`-bios none -kernel hello.elf` — banner + prompt screenshot, typed
`HELLO2` echoed by guest with fresh prompt
(`docs/evidence/phase2-baremetal-banner.png`, `phase2-uart-echo.png`).

**Product console** (`browser/public/`, packaged by
`scripts/package-console.sh`): Start/Stop/Reset controls, xterm +
xterm-pty UART bridge, VM status pill. Stop/Reset reload the page for
a fresh VM state (in-place reset is a Phase 7 item).

**GitHub Pages COOP/COEP problem — solved & verified:** the pthread
WASM build needs `SharedArrayBuffer`; GitHub Pages cannot send
COOP/COEP headers. `coi-serviceworker.js` (small original service
worker adding the headers same-origin) + register-and-reload-once
snippet verified end-to-end on a plain headerless local server:
cross-origin isolation achieved, Start → `running`, guest banner,
`HELLO2` echo, Reset → idle (`docs/evidence/phase2-product-*.png`).
Artifacts are packaged renamed (`out.js`/`out.wasm`/`out.worker.js`,
filename strings rewritten in glue/worker) because static hosts serve
the extensionless glue with a non-JS MIME type that browsers reject
for module scripts.

**Limits:** Chrome (headless) only — Firefox/Safari untested; guest
is bare-metal only (no OpenSBI/Linux — Phase 3); firmware ELF is
regenerated by script/CI, WASM artifacts by `build-qemu-wasm.sh`.

## 2026-12-21 — Phase 2 approved & merged; Phase 3 pivoted to lightweight JS emulator

- PR #3 merged as `d4e8a7e` (Phase 2). Direction change approved:
  QEMU-WASM (40 MB) is too heavy — homepage card removed from
  premjith.in (verified live), QEMU route frozen unlisted, work
  pivots in this repo to a pure-JavaScript RV64IMA emulator on branch
  `phase-03-js-rv64-linux`, targeting a minimal kernel.org Linux
  console first, then framebuffer, then minimal X11.
- `emulator-js/cpu.js` + `machine.js`: RV64I+M+A (LR/SC + AMOs),
  M-mode CSRs/traps, 16 MiB RAM, 16550 UART, ELF loader. No C ext —
  firmware variant built `-march=rv64ima`.
- `node --test tests/js-emulator.test.mjs`: **6/6 pass** (arithmetic,
  mul/div-by-zero, lb/lbu sign handling, CSRs, illegal-instruction
  trap to mtvec, full firmware boot + UART echo).
- Browser proof (`browser/public/js-console.html`): banner + `HELLO2`
  echo in Chrome (`docs/evidence/phase3a-js-*.png`).
- **Measured throughput: ~0.9 MIPS** (Node, 3M-step polling loop).
  Fine for bare-metal/UI; a Linux boot would take minutes at this
  rate — Phase 3B/3C go/no-go: optimize the core (or WASM hot loop)
  before attempting the kernel, based on measured instruction counts.
- CI: firmware build + JS emulator tests in `validate` workflow.

## 2026-12-23 — Phase 3C: `emulator-c/` RV64GC WASM core + Linux 6.12 console boot verified

**Root-cause diagnosis of prior Phase 3C hang**

- `CONFIG_EFI=y` forced `select RISCV_ISA_C` (`arch/riscv/Kconfig:1033`), so `vmlinux` began at `0x80200000` with 16-bit compressed instruction `5a4d` (`li s4, -13`), trapping into `fw-shim`'s silent `mtrap_loop` (`0x80000278`).
- Additional latent blockers fixed: `CONFIG_SERIAL_OF_PLATFORM` and `CONFIG_SERIAL_EARLYCON_RISCV_SBI` were unset; `virt.dts` lacked `interrupt-controller;` / `#interrupt-cells = <1>;` on `plic@c000000`, `reserved-memory` for firmware, and `"f", "d"` in `riscv,isa-extensions`; `fw-shim` had broken SBI `BASE`/`sPI` return conventions and placed `_stack_top = 0x81000000` inside usable DRAM.

**New lightweight RV64GC core (`emulator-c/`)**

- Built an original TinyEMU-style C core (`emulator-c/`: `riscv.h`, `mmu.c`, `rvc.c`, `csr.c`, `fpu.c`, `devices.c`, `cpu.c`, `machine.c`, `main_cli.c`, `main_wasm.c`): RV64IMAFDC + Sv39 (256-entry direct-mapped R/W/X TLB + sequential fetch cache) + CLINT + PLIC + 16550A UART + SiFive test finisher.
- Compiled natively (`gcc -O3`) and to single-threaded WASM (`emscripten/emsdk:3.1.50`): **`rva23-vm.wasm` = 33 KB**, `rva23-vm.js` = 13 KB (no `pthreads`, no `SharedArrayBuffer`, no COOP/COEP headers).

**Executed verification**

- `emulator-c/test_c.c` under ASan+UBSan: **ALL PASS**; `firmware/smode/smode.elf` under ASan+UBSan: **PASS** (40.9 MIPS).
- Native Linux 6.12 + BusyBox 1.36.1 boot (`rva23-vm --bios firmware/build/fw-shim.elf --auto-test`): **PASS** (`93.6M` steps, **1.751 s**, **53.5 MIPS**). Captured in-guest: `uname -a` (`Linux (none) 6.12.0 ... riscv64 GNU/Linux`), `/proc/cpuinfo` (`rv64imafdc_zicsr_zifencei_zca_zcd`, `sv39`), `/proc/meminfo` (`MemTotal: 60276 kB`), `/proc/interrupts` (`SiFive PLIC 10 Edge ttyS0`, `RISC-V INTC 5 Edge riscv-timer`), `ls /`, `free`.
- Headless Chrome (`tools/verify-browser-linux.mjs` on plain headerless HTTP server): **PASS** — `3.18 MiB` total boot payload, **3.5 s** (`102.3M` insns, **29.4 MIPS**), `uname -a` and `free` verified (`docs/evidence/phase3c-linux-browser.png`).
- Existing JS emulator tests (`node --test tests/js-emulator.test.mjs`): **7/7 pass**.
- Limits: Chrome (headless) verified; Firefox/Safari untested. OpenSBI `fw_jump.bin` hit an unimplemented CSR (`0x30d`) in early probe — deferred until needed.

## 2026-12-23 — Phase 4: `simplefb` framebuffer + browser `<canvas>` verified

**Changes**

- [kernel/config/virt.dts](file:///home/premjith/riscv-silicon-lab/rva23-webos/kernel/config/virt.dts): added `chosen/framebuffer@83c00000` (`simple-framebuffer`, `640x480`, `stride=2560`, `format=a8b8g8r8`) over `reserved-memory` (`no-map`, `0x83c00000..0x83e00000`) and `console=tty0 console=ttyS0`.
- [scripts/build-linux-inner.sh](file:///home/premjith/riscv-silicon-lab/rva23-webos/scripts/build-linux-inner.sh): enabled `CONFIG_FB`, `CONFIG_FB_SIMPLE`, `CONFIG_FRAMEBUFFER_CONSOLE`, `CONFIG_VT`, `CONFIG_VT_CONSOLE`, `CONFIG_FONT_8x16`, `CONFIG_LOGO`, `CONFIG_LOGO_LINUX_CLUT224`; compiled static `/usr/bin/fb-demo` ([rootfs/overlay/fb-demo.c](file:///home/premjith/riscv-silicon-lab/rva23-webos/rootfs/overlay/fb-demo.c)) into initramfs.
- [emulator-c/main_wasm.c](file:///home/premjith/riscv-silicon-lab/rva23-webos/emulator-c/main_wasm.c), [browser/public/vm-worker.js](file:///home/premjith/riscv-silicon-lab/rva23-webos/browser/public/vm-worker.js), [browser/public/linux-console.html](file:///home/premjith/riscv-silicon-lab/rva23-webos/browser/public/linux-console.html): exported `vm_ram_ptr`, streamed 640×480 RGBA frames from `0x83c00000` at 20 FPS to `<canvas id="fbCanvas">` alongside the `xterm.js` serial console.

**Executed verification**

- `scripts/package-wasm-console.sh`: `rva23-vm.wasm` = `33,796` bytes (~33 KB); total payload = `3.79 MiB`.
- Native Linux boot (`--auto-test`): **PASS** in `2.031 s` (`68.5 MIPS`) — `simple-framebuffer 83c00000.framebuffer: fb0: simplefb registered!`.
- Headless Chrome (`node tools/verify-browser-linux.mjs` on plain headerless HTTP server): **PASS** (`3.49 MiB` loaded, `5.1 s`, `31.9 MIPS`); verified `uname -a`, `free`, `fb-demo: drew 640x480 (32 bpp) to /dev/fb0`, and `<canvas>` pixel `(100,395) = [36, 56, 132, 255]` (`docs/evidence/phase4-framebuffer-browser.png`).
- Limits: Chrome (headless) verified; Firefox/Safari untested. Graphical keyboard/mouse input (evdev/virtio-input) is not yet wired (serial console handles input in Phase 4).

## 2026-12-23 — Phase 5: Multi-process Linux GUI + `/dev/input/event0` mouse/keyboard verified

**Changes**

- [emulator-c/riscv.h](file:///home/premjith/riscv-silicon-lab/rva23-webos/emulator-c/riscv.h), [emulator-c/devices.c](file:///home/premjith/riscv-silicon-lab/rva23-webos/emulator-c/devices.c), [emulator-c/main_wasm.c](file:///home/premjith/riscv-silicon-lab/rva23-webos/emulator-c/main_wasm.c): added MMIO input FIFO (`0x10001000`, PLIC IRQ 11) and `_vm_input_event`.
- [kernel/drivers/rva23_input.c](file:///home/premjith/riscv-silicon-lab/rva23-webos/kernel/drivers/rva23_input.c), [kernel/config/virt.dts](file:///home/premjith/riscv-silicon-lab/rva23-webos/kernel/config/virt.dts), [scripts/build-linux-inner.sh](file:///home/premjith/riscv-silicon-lab/rva23-webos/scripts/build-linux-inner.sh): added `rva23,input` platform driver (`EV_KEY`, `EV_ABS`, `BTN_LEFT`), `CONFIG_INPUT_EVDEV=y`, `CONFIG_UNIX98_PTYS=y`.
- [rootfs/overlay/gui/rva23-desktop.c](file:///home/premjith/riscv-silicon-lab/rva23-webos/rootfs/overlay/gui/rva23-desktop.c) & [rootfs/overlay/init](file:///home/premjith/riscv-silicon-lab/rva23-webos/rootfs/overlay/init): multi-process `/usr/bin/rva23-desktop` over `/dev/fb0` + `/dev/input/event0` with launcher bar, draggable windows, PTY-backed `/bin/sh` Terminal, `/root` File Manager, and persistent Text Editor.
- [browser/public/vm-worker.js](file:///home/premjith/riscv-silicon-lab/rva23-webos/browser/public/vm-worker.js) & [browser/public/linux-console.html](file:///home/premjith/riscv-silicon-lab/rva23-webos/browser/public/linux-console.html): wired `<canvas>` mouse (`EV_ABS` + `BTN_LEFT`) and keyboard (`EV_KEY`) forwarding.

**Executed verification**

- `scripts/package-wasm-console.sh`: `rva23-vm.wasm` = `34,341` bytes (~34 KB); total payload = `4.07 MiB`.
- Headless Chrome ([tools/verify-browser-linux.mjs](file:///home/premjith/riscv-silicon-lab/rva23-webos/tools/verify-browser-linux.mjs)): **PASS** (`3.77 MiB` loaded, `6.3 s`, `29.7 MIPS`) — verified `rva23-desktop` in `ps`, real mouse click on `+ New` inside `<canvas>` creating `/root/note-2.txt` in `ls /root`, and screenshot [phase5-gui-browser.png](file:///home/premjith/riscv-silicon-lab/rva23-webos/docs/evidence/phase5-gui-browser.png).
- Limits: Chrome (headless) verified; Firefox/Safari untested. Live local server remains running at `http://127.0.0.1:8765/linux-console.html`.

## 2026-12-23 — Stabilization: RV64GC rename + guest BTN_LEFT root cause fixed

- **Rename:** user-visible name is now **RV64GC WebOS** (host page title/hero,
  guest desktop topbar + welcome file, README). Repo name unchanged; RVA23
  remains the long-term target profile only, no compliance claim.
- **BTN_LEFT root cause (host page, not emulator/guest):** the canvas
  `pointerdown` handler called `fbCanvas.focus()` *before* computing guest
  coordinates; focusing scrolled the page (~74px), shifting
  `getBoundingClientRect()` so every click landed ~74 guest-pixels too low
  and missed the `+ New` button. Proven by evdev capture (`od` on
  `/dev/input/event0` showed ABS_Y=147 instead of 73 in the click batch,
  BTN_LEFT 0x110 arriving correctly) and by the pre-redesign page failing
  identically. Fix: compute coordinates first, then
  `focus({preventScroll:true})`.
- **Verification:** `tools/verify-browser-linux.mjs` **PASS ×3 consecutive**
  (188M insns · ~5.3 s · ~35 MIPS; `note-2.txt` created via canvas click,
  Editor shows `/root/note-2.txt Saved`). Screenshot
  `docs/evidence/phase5-gui-browser.png` shows renamed host + guest UI.
- All Phase 5 working state committed on `phase-05-gui` (emulator-c input,
  kernel driver, guest desktop, worker, verify script, docs).

## 2026-12-27 — Step 1 (speed): dirty-rect fb, idle backoff, winsize sync, boot progress

- **Baseline (before):** boot to prompt 5.0s / ~172M insns / ~35 MIPS;
  idle burn **30.9M insns/s** (guest WFI fast-forward makes virtual time
  race at full speed in the worker loop).
- **Dirty-rectangle framebuffer:** worker compares frames row-by-row and
  transfers only changed bands (`{type:'fb', y, h, data}`); page draws
  bands with `putImageData`. Idle/static desktop = zero fb traffic.
- **Idle backoff (worker):** after the shell prompt has been seen
  (`{type:'booted'}` from the page), 20 consecutive silent batches
  (no TX/input) ramp inter-batch delay to 50 ms with a 50k-step budget;
  any TX/input wakes instantly. (WFI-count-based detection was tried
  first and abandoned: guest idle executes ~0 WFI instructions in this
  build — idle jiffies race via printk/timer paths instead. The
  `_vm_wfi_count` export remains for future stats.)
  **After: idle 1.34M insns/s (23x less), boot unchanged 5.0s.**
- **Terminal winsize:** host fit computes cols; on resize (debounced,
  prompt-guarded) the page injects `stty cols N rows 24` into the guest
  serial shell; initial sync 700ms after first prompt.
- **Boot progress:** asset fetches report % (firmware/kernel/initramfs/
  device tree) into a thin progress bar under the control bar; status
  text shows stage + percent.
- Verification: `verify-browser-linux.mjs` PASS (186.9M insns, 5.3s,
  35.0 MIPS; canvas pixel + note-2.txt creation intact).

## 2026-12-27 — Step 2: snapshot/restore + IndexedDB + service worker

- Emulator C exports `vm_snapshot_size/write/restore_snapshot`
  (CPU+CSRs, UART/CLINT/PLIC/input state, full RAM; TLBs/fetch cache
  flushed on restore). WASM grew 34,341 -> 37,337 bytes.
- Worker: snapshots keyed by SHA-256 of the four boot assets are saved
  to IndexedDB (`rva23-webos` db) — auto-saved 3s after the shell
  prompt first appears, and on Stop. On start, a matching snapshot is
  restored instead of cold-booting (assets still fetched for the key;
  any mismatch/error falls back to cold boot).
- Verified in headless Chrome: first boot auto-snapshots (key in IDB),
  reload restores in ~2.2s to the live desktop (screenshot
  `docs/evidence/step2-snapshot-restored.png`), serial shell still
  interactive after restore (`echo SNAPTEST` echoed).
- Page: "Reset disk" button deletes the snapshot DB and reloads.
- `sw.js`: cache-first service worker (`rv64gc-v1`) precaches page,
  WASM, worker and boot assets for offline/repeat visits.
- Note: stats pill after restore divides cumulative instret by
  post-restore elapsed (cosmetic MIPS inflation until it converges).

## 2026-12-27 — Step 3: guest desktop redesign + selectable 800x600

- **Desktop v2** (`rootfs/overlay/gui/rva23-desktop.c` rewritten):
  gradient wallpaper with circuit traces, top bar with launchers and
  Day/Night theme toggle, desktop icons, taskbar (Menu button, window
  buttons with minimize state, uptime + FPS), start menu (apps / theme /
  about), window chrome with minimize/maximize/close, edge snap on
  drag-end, 160ms open animation, dark/light themes. Resolution is read
  from the guest framebuffer at runtime. Files window kept at (410,40)
  so the verify click target is stable in both resolutions.
- **Selectable resolution:** an 800x600 DTB variant (`virt-800.dtb`,
  simplefb 800x600 stride 3200 reg 0x1d4c00; reserved region unchanged)
  is generated by `scripts/package-wasm-console.sh` and
  `scripts/build-linux-inner.sh`. Page gains a Display selector
  (640x480 default / 800x600, also `?res=800x600`); canvas size, spec
  pill and pointer mapping follow the booted framebuffer. Snapshot keys
  include the DTB, so each resolution restores its own snapshot.
  Measured (headless Chrome, cold boot): 640x480 prompt 4.9s/161.6M/
  33.1 MIPS, idle 1.51M insns/s; 800x600 prompt 4.1s/144.9M/35.6 MIPS,
  idle 2.18M insns/s (+44% idle, no boot gain) — **default stays
  640x480**, 800x600 is opt-in. Payload 4.08 MiB incl. both DTBs.
- **Bug fixed en route (vDSO rdtime SIGILL):** the redesigned desktop's
  `clock_gettime()` calls crashed with SIGILL because the kernel vDSO
  executes `rdtime` (CSR 0xC01) in user mode, which requires
  `scounteren.TM`. Real OpenSBI firmware sets `scounteren=-1` from
  M-mode; our shim only set `mcounteren`. `firmware/linuxboot/start.S`
  now sets both. Any guest program using vDSO time benefited.
- **Packaging fix:** package script now regenerates BOTH DTBs from
  `virt.dts` with `linux,initrd-end` computed from the actual packaged
  initramfs (a stale prebuilt DTB truncated the initrd -> corrupt
  guest binaries -> SIGILL in /bin/sh). Desktop must be built with the
  canonical Ubuntu gcc-riscv64-linux-gnu (the GCC 16 toolchain image
  also triggers SIGILL-class incompatibilities here).
- Verification: `verify-browser-linux.mjs` PASS (187.2M insns, 5.3s,
  35.0 MIPS); menu open + theme toggle exercised via canvas clicks;
  800x600 cold boot measured and screenshotted
  (`docs/evidence/step3-800x600.png`, `step3-menu-taskbar.png`).

## 2026-12-27 — Step 4: guest apps, neofetch, missions/XP, CPU peek, guided tour

- **Guest apps** (desktop generalized 3 -> 7 windows; icons, start menu
  and taskbar now cover all apps):
  - **SysMon**: live CPU% (from /proc/stat deltas), memory% (meminfo),
    loadavg, uptime; refreshes 1x/s while open.
  - **Calculator**: button grid + keyboard (+ - * / = C, integers and
    %.6g decimal results).
  - **Snake**: arrow keys/WASD, score, food respawn, wall/self collision,
    Restart button. Stepping is monotonic-time based (50ms virtual) —
    loop-iteration counting proved unreliable under the worker's idle
    backoff (virtual loop rate != wall rate).
  - **Paint**: 8-colour palette + eraser, drag to draw (button-held ABS
    moves plot cells), Clear button.
  - **neofetch**: `/usr/bin/neofetch` BusyBox-sh script (OS, kernel, CPU,
    memory from /proc/meminfo, uptime). Verified in the guest shell.
  - 2048/Tetris and the TinyCC spike are deferred (not in this step).
- **Host page**: CPU-peek `<details>` (live instret/elapsed/MIPS,
  idleDelay, booted/halted, WFI delta, fb size; updated only while open
  so it costs nothing when closed), Missions strip with XP (boot 10,
  prompt 10, display click 10, type 15, snapshot 15, restore 20; badge
  at 80 XP when all complete), and a Guided tour (4 highlight steps:
  display, terminal, quick commands, missions) with Next/Close.
- Verification (headless Chrome): apps opened via icon clicks and
  screenshotted (`docs/evidence/step4-*.png`); Snake turned with WASD;
  `neofetch` and `uname -a` ran in the guest shell; XP progressed
  20 -> 30 -> 60 across boot/click/type+snapshot events; CPU peek showed
  `idleDelay 50ms`; tour opened/stepped/closed. Regression:
  `verify-browser-linux.mjs` PASS (187.8M insns, 5.4s, 35.1 MIPS).

## 2026-12-27 — Step 5: sharing, import/export, clipboard, on-screen keyboard, sound

- **Screenshot**: "Save screenshot" downloads the guest canvas as PNG.
- **Deep links**: quick commands are remembered; "Copy link" copies a
  URL with `?cmd=` which the page runs once at the first shell prompt
  (sanitized single line, 120 chars). `?res=` composition preserved.
- **Import**: dropping a file on the display sends it to the guest as
  base64 chunks over the serial shell (`printf %s >>/root/.import.b64`
  then `base64 -d > /root/<name>`), capped at 64 KiB, name sanitized.
- **Export**: "Export /root file…" prompts for a name, captures the
  `base64` output between `__EXPSTART__`/`__EXPEND__` markers from the
  TX stream, decodes and downloads it.
- **Clipboard**: Copy (terminal selection) / Paste (clipboard -> guest)
  buttons in the ttyS0 header with browser-permission fallbacks.
- **On-screen keyboard**: "Keys" toggle shows touch key rows that send
  evdev key events to the guest desktop (verified: typed `uname` into
  the guest Terminal window from the on-screen keys).
- **Sound**: off by default; toggle enables a short WebAudio beep on
  mission completion.
- **a11y**: aria-labels on new buttons, `aria-live=polite` on the
  status pill, keyboard toggle is a real button operable by touch.
- Verification (headless Chrome): `?cmd=uname%20-a` auto-ran at prompt;
  synthetic drop import of `hello.txt` then `cat` showed its content;
  export of `welcome.txt` downloaded (114 B); kbd `uname` ran in the
  guest window; screenshot/sound toggles responded. Regression:
  `verify-browser-linux.mjs` PASS (188.7M insns, 5.3s, 35.5 MIPS).
  Screenshot: `docs/evidence/step5-share-import-kbd.png`.

## 2026-12-27 — Step 6: smoke tests, native CLI evidence, browser matrix, deploy

- **Native CLI auto-test** (`emulator-c/build/rva23-vm --auto-test` with
  the packaged shim/kernel/initramfs/DTB): `::VERDICT:: PASS
  steps=162000000 seconds=2.072 mips=78.2` — guest commands `uname -a`,
  `cat /proc/cpuinfo`, `cat /proc/meminfo`, `cat /proc/interrupts`,
  `ls /`, `free` all verified against expected output (2.1x the
  ~35 MIPS browser/WASM rate).
- **Smoke script** `tools/verify-step6-smoke.mjs` (new, run alongside
  the canonical verify): 11/11 PASS — prompt reached, guest `neofetch`
  output, missions/CPU-peek/tour/screenshot elements present, on-screen
  keyboard hidden initially, XP >= 20 after boot (35 with the neofetch
  typing), tour open/close, canvas pixel check.
- **Firefox matrix**: headless Firefox renders the full layout and
  starts auto-boot (screenshot evidence); a CSS bug found by this check
  (`#kbd{display:flex}` overriding `hidden`) is fixed. Full boot under
  Firefox was **not** machine-verified: the screenshot method captures
  ~2s after load (virtual-time budget expires before the ~190M-insn
  boot finishes) and this environment's snap geckodriver fails session
  creation (`Invalid symbol 45` marionette error). Safari: not tested
  (no Safari on Linux). Chrome remains the verified reference browser.
- **Deploy**: the new console replaces the frozen QEMU Phase 2 page at
  premjith.in/rva23/ (41 MiB QEMU payload -> ~4.1 MiB; COI service
  worker / SharedArrayBuffer no longer needed). Offline cache bumped
  to `rv64gc-v3` so returning visitors do not get the Step 3 page from
  the cache-first worker.
- `docs/isa-support.md` rewritten to the actual RV64GC implementation
  status with per-item evidence (RVA23 = future target only; no
  compliance claim; ACT4 arch-test still not run).
