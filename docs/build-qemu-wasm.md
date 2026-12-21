# Building QEMU-WASM (Phase 1)

Pinned input: `ktock/qemu-wasm` submodule at
`0ef7b4e2814b231705d8371dd7997f5b72e70baf` (QEMU **8.2.0**,
Emscripten **3.1.50** via the submodule's own `Dockerfile`).

## Recipe

```bash
git submodule update --init          # emulator/qemu-wasm @ pinned commit
bash scripts/build-qemu-wasm.sh 2>&1 | tee phase1-build.log
```

The script follows upstream's documented riscv64 recipe
(`emulator/qemu-wasm/README.md`): Docker image from the submodule
Dockerfile (glib/zlib/libffi/pixman built with Emscripten), then
`emconfigure … --target-list=riscv64-softmmu --cpu=wasm32` with
upstream's flags (`-pthread -sPROXY_TO_PTHREAD=1 -sASYNCIFY=1
-sTOTAL_MEMORY=2300MB -sWASM_BIGINT -sMALLOC=mimalloc`, xterm-pty JS
library), then `emmake make qemu-system-riscv64`.

Adaptations vs upstream README: parallel jobs capped via `JOBS`
(default 6), artifacts copied to `emulator/build/` (git-ignored)
with a `SHA256SUMS` manifest, and the source mounted **writable**
instead of `:ro` — QEMU 8.2's meson `dtc` wrap runs `git init dtc`
inside the source tree at configure time and fails on a read-only
mount (verified in build attempt 5, 2026-12-21). Source patches go in
`emulator/patches/` as a numbered series applied by the build script:

- `0001-fix-zlib-download-url.patch` — the pinned Dockerfile fetches
  `zlib-1.3.1.tar.xz` from `zlib.net`, which now returns 404 (verified
  2026-12-21; build failed at that step). The patch switches to the
  same release at `zlib.net/fossils/zlib-$ZLIB_VERSION.tar.gz`
  (verified HTTP 200, application/x-gzip) and the tar flag to `xzC`.
- `0002-replace-nested-heredocs-with-printf.patch` — the Dockerfile's
  three nested-heredoc `RUN` blocks (glib stub, meson wrapper,
  cross file) silently create **no file** under current Docker/
  BuildKit (verified with a minimal repro; build then fails at
  `emcc -c res_query.c`). The patch replaces them with `printf`
  commands producing identical contents (verified locally).

## Verification (Phase 1 acceptance)

1. Script exits 0 and prints `BUILD OK`; artifacts + SHA256SUMS exist.
2. Browser loads the module (`emulator/build/qemu-system-riscv64` +
   `.wasm` + `.worker.js`) and QEMU starts without crashing —
   evidence: browser console log + screenshot, recorded in
   `docs/development-log.md`. A bare `-machine virt -nographic` run
   reaching OpenSBI/MROM output counts for Phase 1; a full Linux boot
   is Phase 3.
3. Re-running the script from a clean Docker image reproduces the
   build (Docker layer cache allowed; recorded in the dev log).
