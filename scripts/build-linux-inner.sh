#!/usr/bin/env bash
# Runs INSIDE ubuntu:22.04 (see scripts/build-linux-images.sh).
# Builds: OpenSBI fw_dynamic/fw_jump (v1.9 submodule), M-shim ELF,
# Linux Image (tinyconfig-based, RV64IMAC), BusyBox initramfs, DTB.
# Outputs in firmware/build/, kernel/build/, rootfs/build/ (all git-ignored).
set -euo pipefail
cd /work
JOBS="${JOBS:-6}"
export DEBIAN_FRONTEND=noninteractive

echo "== apt toolchain =="
apt-get update -qq
apt-get install -y -qq gcc-riscv64-linux-gnu gcc-riscv64-unknown-elf \
  make flex bison bc libelf-dev perl python3 device-tree-compiler \
  cpio gzip wget bzip2 file > /dev/null
mkdir -p firmware/build kernel/build rootfs/build

echo "== OpenSBI fw_dynamic / fw_jump (generic) =="
make -C firmware/opensbi PLATFORM=generic CROSS_COMPILE=riscv64-linux-gnu- -j"$JOBS" > /tmp/opensbi.log 2>&1 || { tail -30 /tmp/opensbi.log; exit 1; }
cp firmware/opensbi/build/platform/generic/firmware/fw_dynamic.bin firmware/build/
cp firmware/opensbi/build/platform/generic/firmware/fw_jump.bin firmware/build/
cp firmware/opensbi/build/platform/generic/firmware/fw_dynamic.elf firmware/build/ 2>/dev/null || true

echo "== M-shim (linuxboot) =="
riscv64-linux-gnu-gcc -march=rv64ima_zicsr_zifencei -mabi=lp64 -mcmodel=medany \
  -nostdlib -nostartfiles -static -T firmware/linuxboot/link.ld \
  -o firmware/build/fw-shim.elf firmware/linuxboot/start.S

echo "== Linux kernel (tinyconfig + virt options, RV64IMAC) =="
K=kernel/linux
cp kernel/drivers/rva23_input.c "$K/drivers/input/misc/rva23_input.c"
grep -q 'rva23_input.o' "$K/drivers/input/misc/Makefile" || echo 'obj-y += rva23_input.o' >> "$K/drivers/input/misc/Makefile"
make -C "$K" ARCH=riscv CROSS_COMPILE=riscv64-linux-gnu- tinyconfig >/dev/null
"$K/scripts/config" --file "$K/.config" \
  -e 64BIT -d 32BIT \
  -e MMU -e PRINTK -e TTY -e SERIAL_8250 -e SERIAL_8250_CONSOLE \
  -e SERIAL_8250_16550A_VARIANTS -e SERIAL_8250_DEPRECATED_OPTIONS \
  -e SERIAL_OF_PLATFORM -e SERIAL_EARLYCON -e SERIAL_EARLYCON_RISCV_SBI \
  -e BLK_DEV_INITRD -e RD_GZIP -e DEVTMPFS -e DEVTMPFS_MOUNT \
  -e PROC_FS -e SYSFS -e TMPFS -e BINFMT_ELF -e BINFMT_SCRIPT \
  -e RISCV_INTC -e SIFIVE_PLIC -e RISCV_SBI -e RISCV_ISA_C -e FPU \
  -e FB -e FB_SIMPLE -e FRAMEBUFFER_CONSOLE -e VT -e VT_CONSOLE -e FONT_8x16 -e LOGO -e LOGO_LINUX_CLUT224 \
  -e INPUT_EVDEV -e INPUT_MISC -e UNIX98_PTYS -e DEVPTS_FS \
  -d EFI -d EFI_STUB -d EFI_EARLYCON \
  -d SMP -d PCI -d NET \
  -d RISCV_ISA_ZBA -d RISCV_ISA_ZBB -d RISCV_ISA_ZBS -d RISCV_ISA_ZFH \
  -d RISCV_ISA_ZICBOZ -d RISCV_ISA_ZICBOP -d RISCV_ISA_ZICBOM \
  -d RISCV_ERRATA_ANDES -d RISCV_ERRATA_SIFIVE -d RISCV_ERRATA_THEAD \
  -d CRYPTO -d KEYS 2>/dev/null || true
make -C "$K" ARCH=riscv CROSS_COMPILE=riscv64-linux-gnu- olddefconfig >/dev/null
make -C "$K" ARCH=riscv CROSS_COMPILE=riscv64-linux-gnu- -j"$JOBS" Image > /tmp/kernel.log 2>&1 || { tail -40 /tmp/kernel.log; exit 1; }
cp "$K/arch/riscv/boot/Image" kernel/build/Image

echo "== BusyBox initramfs =="
BB=busybox-1.36.1
if [ ! -d "/tmp/$BB" ]; then
  wget -q https://busybox.net/downloads/$BB.tar.bz2 -O /tmp/$BB.tar.bz2
  tar -xjf /tmp/$BB.tar.bz2 -C /tmp
fi
make -C "/tmp/$BB" ARCH=riscv CROSS_COMPILE=riscv64-linux-gnu- defconfig >/dev/null
sed -i 's/^# CONFIG_STATIC is not set/CONFIG_STATIC=y/' "/tmp/$BB/.config"
grep -q '^CONFIG_STATIC=y' "/tmp/$BB/.config" || echo 'CONFIG_STATIC=y' >> "/tmp/$BB/.config"
yes "" | make -C "/tmp/$BB" ARCH=riscv CROSS_COMPILE=riscv64-linux-gnu- oldconfig >/dev/null 2>&1 || true
grep -q '^CONFIG_STATIC=y' "/tmp/$BB/.config" || { echo "busybox CONFIG_STATIC not set"; exit 1; }
make -C "/tmp/$BB" ARCH=riscv CROSS_COMPILE=riscv64-linux-gnu- -j"$JOBS" > /tmp/busybox.log 2>&1 || { tail -30 /tmp/busybox.log; exit 1; }
ROOTFS=/work/rootfs/build/rootfs
rm -rf "$ROOTFS"; mkdir -p "$ROOTFS"
make -C "/tmp/$BB" ARCH=riscv CROSS_COMPILE=riscv64-linux-gnu- CONFIG_PREFIX="$ROOTFS" install >/dev/null 2>&1
cp rootfs/overlay/init "$ROOTFS/init"; chmod +x "$ROOTFS/init"
mkdir -p "$ROOTFS/usr/bin"
riscv64-linux-gnu-gcc -O2 -static -o "$ROOTFS/usr/bin/fb-demo" rootfs/overlay/fb-demo.c
riscv64-linux-gnu-gcc -O2 -static -o "$ROOTFS/usr/bin/rva23-desktop" rootfs/overlay/gui/rva23-desktop.c -lutil
cp rootfs/overlay/neofetch "$ROOTFS/usr/bin/neofetch"; chmod +x "$ROOTFS/usr/bin/neofetch"
mkdir -p "$ROOTFS/proc" "$ROOTFS/sys" "$ROOTFS/dev"
( cd "$ROOTFS" && find . -print0 | cpio --null -o --format=newc 2>/dev/null | gzip -9 > /work/rootfs/build/initramfs.cpio.gz )

echo "== DTB (initrd-end patched to actual size) =="
INITRD_SIZE=$(stat -c%s rootfs/build/initramfs.cpio.gz)
INITRD_END=$((0x82000000 + INITRD_SIZE))
printf -v INITRD_END_HEX '0x%x' "$INITRD_END"
sed "s/__INITRD_END__/$INITRD_END_HEX/" kernel/config/virt.dts > /tmp/virt-patched.dts
dtc -I dts -O dtb -o kernel/build/virt.dtb /tmp/virt-patched.dts
# 800x600 variant DTB (simplefb only; reserved region unchanged)
sed -e 's/0x83c00000 0x00000000 0x0012c000/0x83c00000 0x00000000 0x001d4c00/' \
    -e 's/width = <640>/width = <800>/' \
    -e 's/height = <480>/height = <600>/' \
    -e 's/stride = <2560>/stride = <3200>/' \
    /tmp/virt-patched.dts > /tmp/virt800-patched.dts
dtc -I dts -O dtb -o kernel/build/virt-800.dtb /tmp/virt800-patched.dts

echo "== ELF ISA sanity check =="
readelf -h "$K/vmlinux" | grep -E 'Class|Flags|Entry'
readelf -h "$ROOTFS/bin/busybox" | grep -E 'Class|Flags|Entry'

echo "== artifacts =="
ls -lh firmware/build/fw_jump.bin firmware/build/fw-shim.elf kernel/build/Image kernel/build/virt.dtb rootfs/build/initramfs.cpio.gz
( cd /work && sha256sum firmware/build/fw_jump.bin firmware/build/fw_dynamic.bin firmware/build/fw-shim.elf kernel/build/Image kernel/build/virt.dtb rootfs/build/initramfs.cpio.gz ) | tee kernel/build/SHA256SUMS
echo "IMAGES BUILD OK"
