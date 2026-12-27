#!/usr/bin/env bash
# Package the lightweight WASM RV64 Linux console into browser/public/
# (no QEMU, no SharedArrayBuffer/COOP/COEP). Enforces payload size gates.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/browser/public"

make -C "$ROOT/emulator-c" wasm

mkdir -p "$OUT/assets" "$OUT/vendor"
cp "$ROOT/emulator-c/build/rva23-vm.js" "$OUT/"
cp "$ROOT/emulator-c/build/rva23-vm.wasm" "$OUT/"
cp "$ROOT/firmware/build/fw_jump.bin" "$OUT/assets/"
cp "$ROOT/firmware/build/fw-shim.elf" "$OUT/assets/"
cp "$ROOT/kernel/build/Image" "$OUT/assets/"
cp "$ROOT/rootfs/build/initramfs.cpio.gz" "$OUT/assets/"
cp "$ROOT/kernel/build/virt.dtb" "$OUT/assets/"

WASM_BYTES=$(stat -c%s "$OUT/rva23-vm.wasm")
if [ "$WASM_BYTES" -gt 204800 ]; then
  echo "ERROR: rva23-vm.wasm too large ($WASM_BYTES bytes > 200 KiB)" >&2
  exit 1
fi

TOTAL_BYTES=$(du -sb "$OUT/rva23-vm.js" "$OUT/rva23-vm.wasm" "$OUT/assets/fw_jump.bin" "$OUT/assets/Image" "$OUT/assets/initramfs.cpio.gz" "$OUT/assets/virt.dtb" | awk '{s+=$1} END{print s}')
echo "rva23-vm.wasm: $WASM_BYTES bytes"
echo "Total Linux boot payload: $TOTAL_BYTES bytes ($(awk "BEGIN{printf \"%.2f\", $TOTAL_BYTES/1048576}") MiB)"
if [ "$TOTAL_BYTES" -gt 5242880 ]; then
  echo "ERROR: total payload exceeds 5 MiB ($TOTAL_BYTES bytes)" >&2
  exit 1
fi
echo "WASM CONSOLE PACKAGED OK"
