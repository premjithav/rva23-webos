#!/usr/bin/env bash
# Package the Phase 2 browser console into browser/public/:
# QEMU-WASM artifacts (from emulator/build/) + bare-metal firmware
# packed as the Emscripten preloaded filesystem (/pack/hello.elf).
# Generated artifacts are git-ignored; run build scripts first:
#   bash scripts/build-qemu-wasm.sh   (once, Docker)
#   bash scripts/build-firmware.sh
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/browser/public"
IMG="rva23-webos/qemu-wasm-build:0ef7b4e"

for f in qemu-system-riscv64 qemu-system-riscv64.wasm qemu-system-riscv64.worker.js; do
  [ -f "$ROOT/emulator/build/$f" ] || { echo "error: missing emulator/build/$f - run build-qemu-wasm.sh first" >&2; exit 1; }
done
[ -f "$ROOT/firmware/baremetal/hello.elf" ] || bash "$ROOT/scripts/build-firmware.sh"
docker image inspect "$IMG" >/dev/null 2>&1 || { echo "error: docker image $IMG missing - run build-qemu-wasm.sh first" >&2; exit 1; }

mkdir -p "$OUT/vendor" "$(mktemp -d)/pack"
PACK="$(mktemp -d)/pack"; mkdir -p "$PACK"
cp "$ROOT/firmware/baremetal/hello.elf" "$PACK/"
# The Emscripten glue is extensionless (qemu-system-riscv64), which
# static hosts serve as application/octet-stream — browsers then refuse
# it as a module script. Package renamed copies (out.js/out.wasm/
# out.worker.js) with the two baked-in filename strings rewritten;
# verified against the glue/worker contents (only .wasm/.worker.js
# references, plus the worker's fallback import).
sed 's/qemu-system-riscv64\.wasm/out.wasm/g; s/qemu-system-riscv64\.worker\.js/out.worker.js/g' \
  "$ROOT/emulator/build/qemu-system-riscv64" > "$OUT/out.js"
sed 's|\./qemu-system-riscv64|./out.js|g' \
  "$ROOT/emulator/build/qemu-system-riscv64.worker.js" > "$OUT/out.worker.js"
cp "$ROOT/emulator/build/qemu-system-riscv64.wasm" "$OUT/out.wasm"
cp "$ROOT/emulator/qemu-wasm/examples/riscv64/src/htdocs/vendor/xterm.css" "$OUT/vendor/"

docker run --rm -v "$PACK:/pack" -v "$OUT:/out" "$IMG" \
  python3 /emsdk/upstream/emscripten/tools/file_packager.py \
  /out/out.data --preload /pack > "$OUT/load.js"

echo "packaged console -> $OUT"
ls -lh "$OUT"
