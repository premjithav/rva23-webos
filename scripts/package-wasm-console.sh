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
# Device trees are regenerated from virt.dts so that linux,initrd-end
# always matches the packaged initramfs size (a stale prebuilt DTB
# would truncate the initrd and corrupt guest binaries). The 800x600
# variant only patches the simplefb node; the reserved region at
# 0x83c00000 (0x200000) still covers 800*600*4 = 0x1d4c00.
INITRD_SIZE=$(stat -c%s "$OUT/assets/initramfs.cpio.gz")
printf -v _END_HEX '0x%x' $((0x82000000 + INITRD_SIZE))
if command -v dtc >/dev/null 2>&1; then
  sed "s/__INITRD_END__/$_END_HEX/" "$ROOT/kernel/config/virt.dts" > /tmp/virt-pkg.dts
  dtc -I dts -O dtb -o "$OUT/assets/virt.dtb" /tmp/virt-pkg.dts
  sed -e "s/__INITRD_END__/$_END_HEX/" \
      -e 's/0x83c00000 0x00000000 0x0012c000/0x83c00000 0x00000000 0x001d4c00/' \
      -e 's/width = <640>/width = <800>/' \
      -e 's/height = <480>/height = <600>/' \
      -e 's/stride = <2560>/stride = <3200>/' \
      "$ROOT/kernel/config/virt.dts" > /tmp/virt800-pkg.dts
  dtc -I dts -O dtb -o "$OUT/assets/virt-800.dtb" /tmp/virt800-pkg.dts
else
  cp "$ROOT/kernel/build/virt.dtb" "$OUT/assets/"
  cp "$ROOT/kernel/build/virt-800.dtb" "$OUT/assets/"
fi

WASM_BYTES=$(stat -c%s "$OUT/rva23-vm.wasm")
if [ "$WASM_BYTES" -gt 204800 ]; then
  echo "ERROR: rva23-vm.wasm too large ($WASM_BYTES bytes > 200 KiB)" >&2
  exit 1
fi

TOTAL_BYTES=$(du -sb "$OUT/rva23-vm.js" "$OUT/rva23-vm.wasm" "$OUT/assets/fw_jump.bin" "$OUT/assets/Image" "$OUT/assets/initramfs.cpio.gz" "$OUT/assets/virt.dtb" "$OUT/assets/virt-800.dtb" | awk '{s+=$1} END{print s}')
echo "rva23-vm.wasm: $WASM_BYTES bytes"
echo "Total Linux boot payload: $TOTAL_BYTES bytes ($(awk "BEGIN{printf \"%.2f\", $TOTAL_BYTES/1048576}") MiB)"
if [ "$TOTAL_BYTES" -gt 5242880 ]; then
  echo "ERROR: total payload exceeds 5 MiB ($TOTAL_BYTES bytes)" >&2
  exit 1
fi
echo "WASM CONSOLE PACKAGED OK"
