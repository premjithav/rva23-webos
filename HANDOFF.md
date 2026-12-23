# RVA23 WebOS — Handoff for UI / Page Theme Redesign

This document captures the complete technical state, architecture, and **do-not-break invariants** for redesigning the browser UI/theme of **RVA23 WebOS** (`browser/public/linux-console.html`) in a fresh session with another model.

---

## 1. Current Repository & Branch State

- **Main repo:** `/home/premjith/riscv-silicon-lab/rva23-webos`
- **Current branch:** `phase-05-gui` (branched from `phase-04-framebuffer` `6d14517`, which branched from `phase-03-js-rv64-linux` `7a04112`)
- **Uncommitted Phase 5 files on `phase-05-gui`:**
  - `emulator-c/` (`riscv.h`, `devices.c`, `main_wasm.c`, `Makefile`) — MMIO input FIFO + `_vm_input_event`
  - `kernel/drivers/rva23_input.c`, `kernel/config/virt.dts`, `scripts/build-linux-inner.sh`
  - `rootfs/overlay/gui/rva23-desktop.c`, `rootfs/overlay/init`
  - `browser/public/vm-worker.js`, `browser/public/linux-console.html`
  - `tools/verify-browser-linux.mjs`, `docs/evidence/phase5-gui-browser.png`
  - `docs/development-log.md`, `docs/development-roadmap.md`
- **Live local preview server:** `http://127.0.0.1:8765/linux-console.html` (serves `browser/public/` with `application/wasm` & `text/javascript` MIME types)
- **Public site repo (for later deployment):** `/home/premjith/riscv-silicon-lab/premjithav.github.io` (`gh-pages` branch, `premjith.in`, `gh` CLI authenticated as `premjithav`)

---

## 2. What Is Working Right Now (Verified)

- **Custom RV64GC WASM Emulator (`emulator-c/`):**
  - Compiled via `emscripten/emsdk:3.1.50` to **`rva23-vm.wasm` (34,341 bytes / ~34 KB)** + `rva23-vm.js` (14 KB).
  - Single-threaded cooperative loop in a Web Worker (`vm-worker.js`) — **zero `SharedArrayBuffer`, zero COOP/COEP headers, zero `coi-serviceworker.js` needed**.
  - Supports RV64IMAFDC, Sv39 MMU (256-entry direct-mapped R/W/X TLB), CLINT, PLIC (IRQ 10 = UART, IRQ 11 = Input), 16550A UART, `simplefb` (`640×480×32bpp a8b8g8r8` at `0x83C00000`), and `rva23,input` MMIO event FIFO (`0x10001000`).
- **Guest OS & Multi-Process GUI:**
  - `fw-shim.elf` (7.1 KB) → **Linux 6.12.0** (`Image` 2.2 MB) + **BusyBox 1.36.1** (`initramfs.cpio.gz` 1.7 MB) + `virt.dtb` (2.5 KB).
  - Total browser boot download: **3.77 MiB**; boots to shell + live desktop GUI in **~5–6 seconds** (~30 MIPS in Chrome).
  - `/usr/bin/rva23-desktop` auto-starts on boot, rendering to `/dev/fb0` and reading `/dev/input/event0` (`EV_ABS` + `BTN_LEFT` + `EV_KEY`), with:
    - Top launcher bar (`Term`, `Files`, `Edit`)
    - Draggable windows
    - **Terminal** backed by a real `/bin/sh` child process via `forkpty()`
    - **Files** (`/root` directory listing, `+ New`, `Refresh`)
    - **Editor** (persistent file save to `/root/`)
  - Serial console (`ttyS0` → `xterm.js`) stays 100% interactive alongside the GUI.

---

## 3. Do-Not-Break Contracts for the Redesign

When redesigning `browser/public/linux-console.html`, **preserve all of the following IDs, globals, canvas attributes, and worker messages** so the VM and automated verification keep working:

### Required DOM IDs & Attributes
- `#btnStart` — starts/boots the VM
- `#btnReset` — restarts the VM
- `#btnStop` — stops the worker
- `#statusText` — status pill (worker updates with `running (3.77 MiB loaded)`, `stopped`, `halted`, etc.)
- `#statsText` — performance pill (`188.1M insns · 6.3s · 29.7 MIPS`)
- `#terminal` — container for `xterm.js` (`Terminal`)
- `#fbCanvas` — `<canvas id="fbCanvas" width="640" height="480" tabindex="0">`:
  - **Internal resolution MUST remain `width="640" height="480"`** (matches guest `/dev/fb0` `simplefb` stride `2560`).
  - CSS scaling is fine (`width: 100%; height: auto; aspect-ratio: 4/3`) because `canvasXY(ev)` maps `clientX/clientY` via `fbCanvas.getBoundingClientRect()`.
  - Keep `tabindex="0"` and `fbCanvas.focus()` on `mousedown` so keyboard events route to `/dev/input/event0` when the canvas is focused and to `xterm.js` when the terminal is focused.

### Required Window Globals (used by `tools/verify-browser-linux.mjs`)
- `window.__rvaTerm = term;`
- `window.__rvaReady = true;`

### Web Worker Protocol (`browser/public/vm-worker.js`)
- **Main → Worker:**
  - `{ type: 'start', config: { ramMb: 64, biosUrl: './assets/fw-shim.elf', kernelUrl: './assets/Image', initrdUrl: './assets/initramfs.cpio.gz', dtbUrl: './assets/virt.dtb' } }`
  - `{ type: 'rx', data: Uint8Array }` (with transferable buffer)
  - `{ type: 'input', events: [[type, code, value], ...] }`
  - `{ type: 'stop' }`
- **Worker → Main:**
  - `{ type: 'tx', data: Uint8Array }`
  - `{ type: 'fb', data: Uint8Array }` (`640 * 480 * 4` RGBA bytes, transferred at 20 FPS)
  - `{ type: 'status', text: string }`
  - `{ type: 'started', totalBytes: number }`
  - `{ type: 'stats', instret: number, elapsed: number, mips: number, halted: boolean }`
  - `{ type: 'halted' }` | `{ type: 'error', message: string }`

---

## 4. Theme Redesign Ideas & Guidelines

- **Goal:** Promote RISC-V with a polished, modern, high-craft web showcase aesthetic (e.g. crisp dark hardware/silicon lab theme or sleek split-pane workstation feel, clear visual hierarchy, responsive mobile/desktop layout, unobtrusive quick-action hints like `uname -a`, `cat /proc/cpuinfo`, `ps`, `ls /root`).
- **Avoid:**
  - Do NOT add `coi-serviceworker.js` or `SharedArrayBuffer` dependencies.
  - Do NOT claim RVA23 compliance in copy (no ACT4 evidence yet — label accurately as `RV64GC` / `rv64imafdc` + `Sv39` + `Linux 6.12`).
  - Keep `browser/public/index.html` (frozen Phase 2 QEMU page) untouched unless explicitly asked; redesign `browser/public/linux-console.html` (and any CSS/JS assets it uses).
  - Note: `browser/public/rva23-vm.js`, `browser/public/rva23-vm.wasm`, and `browser/public/assets/` are git-ignored build artifacts generated by `bash scripts/package-wasm-console.sh`.

---

## 5. Verification Commands (Run After Redesign)

```bash
cd /home/premjith/riscv-silicon-lab/rva23-webos

# 1. Automated headless Chrome end-to-end check (boots Linux, checks ps, clicks + New on canvas, verifies /root/note-2.txt, captures screenshot):
node tools/verify-browser-linux.mjs

# 2. Docs integrity check:
bash scripts/check-docs.sh
```

- Inspect the generated screenshot at `docs/evidence/phase5-gui-browser.png` after running `verify-browser-linux.mjs`.
- If you move `#fbCanvas` or change layout drastically, note that `verify-browser-linux.mjs` calculates click coordinates dynamically from `fbCanvas.getBoundingClientRect()`, so as long as `#fbCanvas` is visible in the viewport (`1360×780`), the test will click the exact right spot!
