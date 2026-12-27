#!/usr/bin/env bash
# Build the Phase 2 bare-metal RV64 UART test firmware.
# Requires a riscv64 bare-metal GCC (riscv64-unknown-elf-gcc).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$ROOT/firmware/baremetal"
CC="${RISCV_CC:-riscv64-unknown-elf-gcc}"
command -v "$CC" >/dev/null || { echo "error: $CC not found (set RISCV_CC)" >&2; exit 1; }

MARCH="${MARCH:-rv64imac}"
OUT="${OUT:-$SRC/hello.elf}"
"$CC" -march="$MARCH" -mabi=lp64 -mcmodel=medany -nostdlib -nostartfiles -static \
  -T "$SRC/link.ld" -o "$OUT" "$SRC/start.S" "$SRC/main.c"

echo "built $OUT (-march=$MARCH)"
"${CC%gcc}objdump" -h "$OUT" 2>/dev/null | head -20 || true
ls -lh "$OUT"
sha256sum "$OUT"
