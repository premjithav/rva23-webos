#!/usr/bin/env bash
# Phase 1: build qemu-system-riscv64 (WebAssembly) from the pinned
# ktock/qemu-wasm submodule, following upstream's documented recipe
# (emulator/qemu-wasm/README.md) with only these adaptations:
#   - parallel jobs capped (JOBS env, default 6) for typical 16 GiB hosts
#   - artifacts copied to emulator/build/ (git-ignored, not committed)
# Build log goes to stdout; redirect to a file to keep evidence, e.g.:
#   bash scripts/build-qemu-wasm.sh 2>&1 | tee phase1-build.log
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$ROOT/emulator/qemu-wasm"
OUT="$ROOT/emulator/build"
IMAGE="rva23-webos/qemu-wasm-build:0ef7b4e"
CONT="rva23-webos-build"
PINNED="0ef7b4e2814b231705d8371dd7997f5b72e70baf"
JOBS="${JOBS:-6}"

actual="$(git -C "$SRC" rev-parse HEAD)"
if [ "$actual" != "$PINNED" ]; then
  echo "error: submodule is at $actual, expected pinned $PINNED" >&2
  echo "fix: git -C emulator/qemu-wasm checkout $PINNED" >&2
  exit 1
fi
mkdir -p "$OUT"
echo "== qemu-wasm @ $actual (QEMU $(cat "$SRC/VERSION")) =="

echo "== applying emulator/patches/*.patch =="
for p in "$ROOT"/emulator/patches/*.patch; do
  [ -e "$p" ] || continue
  if git -C "$SRC" apply --check "$p" 2>/dev/null; then
    git -C "$SRC" apply "$p"; echo "applied: $(basename "$p")"
  elif git -C "$SRC" apply --reverse --check "$p" 2>/dev/null; then
    echo "already applied: $(basename "$p")"
  else
    echo "error: patch does not apply cleanly: $p" >&2; exit 1
  fi
done

echo "== docker build $IMAGE =="
docker build -t "$IMAGE" "$SRC"

docker rm -f "$CONT" >/dev/null 2>&1 || true
# NOTE: upstream README mounts :ro, but QEMU 8.2's meson dtc wrap does a
# `git init dtc` inside the source tree during configure and fails on a
# read-only mount (verified in attempt 5). Mount writable instead; the
# dtc wrap download lands as untracked content in the submodule tree.
docker run -d --name "$CONT" -v "$SRC:/qemu" "$IMAGE" >/dev/null

# Upstream riscv64 recipe flags (README "For building qemu-system-riscv64").
EXTRA_CFLAGS="-O3 -g -Wno-error=unused-command-line-argument -matomics -mbulk-memory -DNDEBUG -DG_DISABLE_ASSERT -D_GNU_SOURCE -sASYNCIFY=1 -pthread -sPROXY_TO_PTHREAD=1 -sFORCE_FILESYSTEM -sALLOW_TABLE_GROWTH -sTOTAL_MEMORY=2300MB -sWASM_BIGINT -sMALLOC=mimalloc --js-library=/build/node_modules/xterm-pty/emscripten-pty.js -sEXPORT_ES6=1 -sASYNCIFY_IMPORTS=ffi_call_js"
EXTRA_LDFLAGS="-sEXPORTED_RUNTIME_METHODS=getTempRet0,setTempRet0,addFunction,removeFunction,TTY,FS"

echo "== configure (riscv64-softmmu, wasm32) =="
docker exec -e EXTRA_CFLAGS="$EXTRA_CFLAGS" -e EXTRA_LDFLAGS="$EXTRA_LDFLAGS" "$CONT" \
  emconfigure /qemu/configure --static --target-list=riscv64-softmmu --cpu=wasm32 \
  --cross-prefix= --without-default-features --enable-system \
  --with-coroutine=fiber --enable-virtfs \
  --extra-cflags="$EXTRA_CFLAGS" --extra-cxxflags="$EXTRA_CFLAGS" \
  --extra-ldflags="$EXTRA_LDFLAGS"

echo "== make qemu-system-riscv64 (-j$JOBS) =="
docker exec "$CONT" emmake make -j"$JOBS" qemu-system-riscv64

echo "== copying artifacts to emulator/build/ =="
for f in qemu-system-riscv64 qemu-system-riscv64.wasm qemu-system-riscv64.worker.js; do
  docker cp "$CONT:/build/$f" "$OUT/$f"
done
ls -lh "$OUT"
sha256sum "$OUT"/* | tee "$OUT/SHA256SUMS"
echo "BUILD OK"
