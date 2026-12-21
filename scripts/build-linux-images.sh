#!/usr/bin/env bash
# Build Phase 3 Linux images (OpenSBI, M-shim, kernel, BusyBox
# initramfs, DTB) inside ubuntu:22.04. See build-linux-inner.sh.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
if [ ! -f "$ROOT/kernel/linux/Makefile" ]; then
  echo "== fetching linux-6.12.tar.xz from kernel.org =="
  mkdir -p "$ROOT/kernel/linux"
  curl -L --retry 3 -o /tmp/linux-6.12.tar.xz https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-6.12.tar.xz
  tar -xJf /tmp/linux-6.12.tar.xz -C "$ROOT/kernel/linux" --strip-components=1
fi
[ -f "$ROOT/firmware/opensbi/Makefile" ] || { echo "error: firmware/opensbi submodule missing - git submodule update --init firmware/opensbi" >&2; exit 1; }
docker run --rm -v "$ROOT:/work" -w /work ubuntu:22.04 bash scripts/build-linux-inner.sh
