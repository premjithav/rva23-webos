#!/usr/bin/env bash
# Build Phase 3 Linux images (OpenSBI, M-shim, kernel, BusyBox
# initramfs, DTB) inside ubuntu:22.04. See build-linux-inner.sh.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
[ -d "$ROOT/kernel/linux" ] || { echo "error: kernel/linux missing - clone pinned kernel first (see docs)" >&2; exit 1; }
[ -f "$ROOT/firmware/opensbi/Makefile" ] || { echo "error: firmware/opensbi submodule missing - git submodule update --init firmware/opensbi" >&2; exit 1; }
docker run --rm -v "$ROOT:/work" -w /work ubuntu:22.04 bash scripts/build-linux-inner.sh
