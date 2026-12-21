#!/usr/bin/env bash
# Build the Phase 2 bare-metal RV64 UART test firmware.
# Requires a riscv64 bare-metal GCC (riscv64-unknown-elf-gcc).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$ROOT/firmware/baremetal"
CC="${RISCV_CC:-riscv64-unknown-elf-gcc}"
command -v "$CC" >/dev/null || { echo "error: $CC not found (set RISCV_CC)" >&2; exit 1; }

"$CC" -march=rv64imac -mabi=lp64 -mcmodel=medany -nostdlib -nostartfiles -static \
  -T "$SRC/link.ld" -o "$SRC/hello.elf" "$SRC/start.S" "$SRC/main.c"

echo "built $SRC/hello.elf"
"$CC" -dumpmachine >/dev/null 2>&1 || true
"${CC%gcc}objdump" -h "$SRC/hello.elf" 2>/dev/null | head -20 || true
ls -lh "$SRC/hello.elf"
sha256sum "$SRC/hello.elf"
