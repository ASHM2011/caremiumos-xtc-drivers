#!/bin/bash
# SPDX-License-Identifier: GPL-2.0
# Build the minimal initramfs used by the QEMU smoke test.
# Usage: build-initramfs.sh [output.cpio.gz]
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-$HERE/initramfs.cpio.gz}"
CROSS="${CROSS_COMPILE:-arm-linux-gnueabi-}"
CC="${CROSS}gcc"
RUNDIR="$(mktemp -d)"
trap 'rm -rf "$RUNDIR"' EXIT
mkdir -p "$RUNDIR"/{proc,sys/kernel/debug,dev,tmp}
if [ -n "${MODULE_DIR:-}" ] && [ -d "$MODULE_DIR" ]; then
	mkdir -p "$RUNDIR/modules"
	for m in xtc_misc.ko xtc_vibrator.ko xtc_hall.ko xtc_msg_hub.ko \
		 xtc_bt_power.ko xtc_bt_lpm.ko \
		 zinitix_bt541.ko cyttsp5.ko snd-soc-aw88261.ko \
		 panel_rm69092.ko pn544_i2c.ko \
		 xtc_bbd.ko sensors_ssc.ko snd-soc-tas2562.ko \
		 snd-soc-tfa98xx.ko; do
		[ -f "$MODULE_DIR/$m" ] && cp "$MODULE_DIR/$m" "$RUNDIR/modules/"
	done
fi
"$CC" -marm -mfloat-abi=soft -O2 -ffreestanding -fno-builtin \
	-fno-stack-protector -nostdlib -c -o "$RUNDIR/init.o" "$HERE/init/init.c"
"${CROSS}ld" -o "$RUNDIR/init" "$RUNDIR/init.o"
rm -f "$RUNDIR/init.o"
( cd "$RUNDIR" && find . -print0 | cpio --null -o -H newc 2>/dev/null | gzip -9 ) > "$OUT"
echo "initramfs: $OUT ($(stat -c %s "$OUT") bytes)"
