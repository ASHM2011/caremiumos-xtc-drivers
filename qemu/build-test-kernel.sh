#!/bin/bash
# SPDX-License-Identifier: GPL-2.0
# Build a minimal Linux ARM QEMU-virt kernel (4.9.193 or 5.4.210) with the
# kernel features required by the ten clean XTC driver modules.  The driver
# modules themselves are built separately with the top-level Makefile and are
# loaded from the test initramfs.
#
# Prerequisites:
#   - Linux 4.9.193 or 5.4.210 source tree (KSRC)
#   - arm-linux-gnu- cross toolchain in PATH (or set CROSS_COMPILE)
#   - flex, bison, bc, openssl headers on the build host
#
# Usage:
#   KSRC=/path/to/linux-5.4.210 OUT=/path/to/out54 \
#     ./build-test-kernel.sh
#
# Linux 4.9 needs HOSTCFLAGS=-fcommon with modern host compilers; the script
# adds it automatically.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
KSRC="${KSRC:?set KSRC to a Linux 4.9.193/5.4.210 source tree}"
OUT="${OUT:-$KSRC/../out-build}"
CROSS_COMPILE="${CROSS_COMPILE:-arm-linux-gnu-}"
JOBS="${JOBS:-$(nproc 2>/dev/null || echo 2)}"
export ARCH=arm CROSS_COMPILE

KVER="$(awk '/^VERSION =/{v=$3} /^PATCHLEVEL =/{p=$3} /^SUBLEVEL =/{s=$3} END{print v"."p"."s}' "$KSRC/Makefile")"
case "$KVER" in
4.9.*)
	HOSTCFLAGS_ARG='HOSTCFLAGS=-fcommon'
	# 4.9 needs an assembler-syntax fix for modern binutils and a prompt-
	# visible DRM bridge driver to select the hidden DRM_PANEL/DRM_MIPI_DSI
	# symbols (Linux 5.4 selects them directly).
	find "$KSRC/arch/arm" -name '*.S' -print0 | \
		xargs -0 sed -i \
		-e 's/,[[:space:]]*#alloc,[[:space:]]*#execinstr/,"ax"/g' \
		-e 's/,[[:space:]]*#alloc/,"a"/g'
	EXTRA_DRM_OPTS='DRM_NXP_PTN3460'
	# Linux 4.9 hides REMOTEPROC behind a prompt-less symbol selected by
	# SoC drivers; give it a prompt so the module-only test kernel can
	# enable it on ARCH_VIRT.
	sed -i '/^config REMOTEPROC$/,/^$/ s/^	tristate$/	tristate "Remote processor framework"/' \
		"$KSRC/drivers/remoteproc/Kconfig"
	;;
*)
	HOSTCFLAGS_ARG=''
	EXTRA_DRM_OPTS=''
	;;
esac

mkdir -p "$OUT"
make -s -C "$KSRC" O="$OUT" $HOSTCFLAGS_ARG vexpress_defconfig
for opt in ARCH_VIRT ARM_AMBA GPIO_PL061 SERIAL_AMBA_PL011 \
	   SERIAL_AMBA_PL011_CONSOLE DEBUG_FS \
	   INPUT_FF INPUT_EVDEV INPUT_TOUCHSCREEN DEVTMPFS DEVTMPFS_MOUNT \
	   BLK_DEV_INITRD RD_GZIP PROC_FS SYSFS TMPFS MODULES MODULE_UNLOAD \
	   CRC_ITU_T CRC8 CRC32 LIBCRC32C CRC_CCITT \
	   SND_SOC REGMAP_I2C I2C I2C_GPIO SPI SPI_GPIO REMOTEPROC \
	   RFKILL RFKILL_INPUT \
	   NFC NFC_HCI NFC_SHDLC DRM DRM_MIPI_DSI $EXTRA_DRM_OPTS \
	   DRM_PANEL_SAMSUNG_S6E8AA0; do
	"$KSRC/scripts/config" --file "$OUT/.config" -e "$opt"
done
make -s -C "$KSRC" O="$OUT" $HOSTCFLAGS_ARG olddefconfig
make -C "$KSRC" O="$OUT" $HOSTCFLAGS_ARG -j"$JOBS" zImage
echo "zImage: $OUT/arch/arm/boot/zImage"
