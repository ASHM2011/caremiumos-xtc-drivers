#!/bin/bash
# SPDX-License-Identifier: GPL-2.0
# Boot a Linux/ARM kernel under QEMU "virt" with the XTC clean drivers and the
# smoke-test initramfs.
#
# Required environment:
#   KERNEL_IMAGE  path to a built arm zImage (QEMU virt, modules enabled)
#   QEMU_MODULE_DIR  directory with the prebuilt .ko modules
# Optional:
#   QEMU          qemu-system-arm binary (default: qemu-system-arm)
#   QEMU_LIB      value for qemu -L (firmware dir), if needed
#   QEMU_OVERLAY  device-tree overlay (default dts/qemu-virt-overlay.dts)
#   CROSS_COMPILE cross prefix with libgcc-free gcc (default arm-linux-gnueabi-)
#   LOG           serial log path (default qemu-smoke.log next to this script)
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
KERNEL_IMAGE="${KERNEL_IMAGE:?set KERNEL_IMAGE to the built arm zImage}"
QEMU_MODULE_DIR="${QEMU_MODULE_DIR:?set QEMU_MODULE_DIR to the prebuilt .ko dir}"
QEMU="${QEMU:-qemu-system-arm}"
QEMU_LIB_OPT=""
[ -n "${QEMU_LIB:-}" ] && QEMU_LIB_OPT="-L $QEMU_LIB"
CROSS="${CROSS_COMPILE:-arm-linux-gnueabi-}"
LOG="${LOG:-$HERE/qemu-smoke.log}"
OVERLAY="${QEMU_OVERLAY:-$ROOT/dts/qemu-virt-overlay.dts}"

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

# 1. dump the QEMU virt DTB (nodefaults avoids needing EDK2 option ROMs)
$QEMU $QEMU_LIB_OPT -M virt,dumpdtb="$WORK/virt.dtb" -nodefaults \
	-cpu cortex-a15 -m 256
# 2. build and apply the XTC overlay
dtc -@ -I dts -O dtb -o "$WORK/xtc.dtbo" "$OVERLAY" 2>/dev/null
fdtoverlay -i "$WORK/virt.dtb" -o "$WORK/virt+xtc.dtb" "$WORK/xtc.dtbo"
# 3. build initramfs
MODULE_DIR="$QEMU_MODULE_DIR" CROSS_COMPILE="$CROSS" "$HERE/build-initramfs.sh" "$WORK/initramfs.cpio.gz"

echo "Running QEMU (log: $LOG)"
timeout 40 $QEMU $QEMU_LIB_OPT \
	-M virt -nodefaults -cpu cortex-a15 -m 256 \
	-nographic -monitor none -serial stdio -no-reboot \
	-kernel "$KERNEL_IMAGE" \
	-initrd "$WORK/initramfs.cpio.gz" \
	-dtb "$WORK/virt+xtc.dtb" \
	-append "console=ttyAMA0,115200 loglevel=8 ignore_loglevel rdinit=/init panic=-1" \
	2>&1 | tee "$LOG"
echo "QEMU exit: ${PIPESTATUS[0]}"
