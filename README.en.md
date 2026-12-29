# CaremiumOS XTC Z9 (ND01) Clean Drivers

[中文](README.md) | [English](README.en.md)

Out-of-tree Linux drivers for the XiaoTianCai Z9 smartwatch (XTC ND01, `msm8937_32go_nd01`, SDM429W, Android 8.1, vendor kernel Linux 4.9.193-perf). Every module builds cleanly against both **Linux 4.9.193** and **Linux 5.4.210** (ARM) and has been smoke-tested under QEMU ARM `virt`.

> The repository contains two kinds of drivers:
> 1. Drivers ported/backported from public GPL-2.0 upstream sources (AW88261, TAS2562, TFA98xx, CYTTSP5, Zinitix BT541, BBD/BCM4775, PN553/PN544, sensors_ssc, etc.);
> 2. Clean-room implementations rewritten from the ND01 device tree, live system ABI observations, and protocol analysis of vendor binaries (`xtc_misc`, `xtc_msg_hub`, `xtc_vibrator`, `xtc_hall`, `xtc_bt_power`, `xtc_bt_lpm`, BBD sensorhub extensions, BT541 vendor sysfs extensions, etc.).
>
> Original copyright and SPDX/license headers are preserved in every source file. Decompiled binaries were used only to reconstruct protocols and ABI; no vendor source code was copied into the clean-room modules.

## Status

- **Modules**: 15 (one subdirectory per module under `drivers/`).
- **Dual-kernel builds**: clean builds for Linux 4.9.193 and 5.4.210 ARM with no warnings or errors.
- **Prebuilt artifacts**: 15 `.ko` files in each of `prebuilt/linux-4.9.193-arm/` and `prebuilt/linux-5.4.210-arm/`, with vermagic matching the target kernel.
- **QEMU smoke tests**: all 6 logs contain no FAIL / WARNING / BUG / Call Trace.
- **On-device status**: sysfs/proc/dev/DT ABI was verified on the connected watch in read-only mode. The watch shell has no root, so **these `.ko` files have not been loaded on the real device**. QEMU validation covers module loading, ABI paths, ioctls, Netlink, and protocol-frame parsing; it is not equivalent to electrical timing or real firmware interaction validation.

## Repository Layout

```text
.
├── README.md                     # Chinese README
├── README.en.md                  # English README (this file)
├── LICENSE                       # GPL-2.0
├── Makefile                      # Top-level build entry
├── include/
│   └── xtc_compat.h              # Linux 4.9 / 5.4 compatibility shims
├── drivers/                      # 15 driver modules (one per subdirectory)
│   ├── xtc_misc/                 # /sys/class/xtc class and link helpers
│   ├── xtc_msg_hub/              # XTC message hub (sysfs + Netlink 23)
│   ├── xtc_vibrator/             # Vibrator motor
│   ├── xtc_hall/                 # Hall sensor
│   ├── xtc_bt_power/             # BCM430132 Bluetooth power/reset
│   ├── xtc_bt_lpm/               # BCM430132 Bluetooth LPM (BlueSleep)
│   ├── bbdpl/                    # Broadcom BBD / BCM4775 GPS + sensorhub
│   ├── sensors_ssc/              # Qualcomm SSC / SLPI interface
│   ├── zinitix_bt541/            # Zinitix BT541 touchscreen
│   ├── cyttsp5/                  # Cypress/Parade CYTTSP5 touchscreen (alternate)
│   ├── aw88261/                  # Awinic AW88261 Smart PA
│   ├── audio_nxp9874/            # NXP TFA98xx / TFA9896 (with official LICENSE)
│   ├── tas2562/                  # TI TAS2562/TAS2564/TAS2110
│   ├── pn544/                    # NXP PN553/PN544/PN548 NFC
│   └── panel_rm69092/            # Tianma RM69092 DSI panel table and driver
├── dts/
│   ├── nd01-xtc-drivers.dtsi     # ND01 board fragment (GPIO127/129, touch, ...)
│   ├── qemu-virt-overlay.dts     # QEMU platform-driver overlay
│   ├── qemu-virt-bbd-overlay.dts # QEMU BBD/BCM4775 overlay
│   └── qemu-virt-nfc-overlay.dts # QEMU PN553 overlay
├── prebuilt/
│   ├── linux-4.9.193-arm/        # Prebuilt 4.9.193 modules (15 .ko files)
│   └── linux-5.4.210-arm/        # Prebuilt 5.4.210 modules (15 .ko files)
└── qemu/
    ├── init/init.c               # Freestanding (no libc) smoke-test init
    ├── build-initramfs.sh        # Build the test initramfs
    ├── build-test-kernel.sh      # Helper script to build the test kernel
    ├── run-qemu.sh               # Boot QEMU and run the tests
    └── qemu-smoke*.log           # 6 verification logs
```

## Module Overview

| Directory | Module | Function and userspace ABI | Device-tree match / bindings | Verification |
| --- | --- | --- | --- | --- |
| `drivers/xtc_misc` | `xtc_misc.ko` | Creates `/sys/class/xtc` and exports `xtc_sysfslink_register_name()` / `xtc_sysfslink_unregister()` for BBD/touch `<name>` links; must be loaded first | None | QEMU BBD `/sys/class/xtc/accel` link test PASS |
| `drivers/xtc_msg_hub` | `xtc_msg_hub.ko` | `/sys/kernel/xtc_msg_hub/{msg_hub,msg_switch}`; Netlink protocol 23; `msg_hub` reads daemon state (`-1` initially, `1` after handshake), accepts a `0x124`-byte struct `{int type; char module[16]; char submodule[16]; char payload[256]}` for forwarding; driver replies `"ack"` (4 bytes) to daemon messages; `msg_switch` reads `0/1`, accepts `on/off` | None | QEMU handshake ack, 292-byte forwarding, switch read/write all PASS; vendor `bbk_softdog` auto-reboot intentionally omitted |
| `drivers/xtc_vibrator` | `xtc_vibrator.ko` | Input force-feedback device `xtc_vibrator` (`FF_CONSTANT`), sysfs `play`, `xtc_vib`, debugfs `/sys/kernel/debug/xtc_vibrator/enable`, module parameter `shutdown_position` | `xtc,vibrator` + `vibrator-gpios`/`gpios`; legacy `xtc_vibrator` + `pin`/`active_low`/`xtc,shutdown-position-mode`; ND01 uses GPIO129 | QEMU sysfs/debugfs/input FF tests pass; both kernels build cleanly |
| `drivers/xtc_hall` | `xtc_hall.ko` | `/proc/xtchall` (0444); level 0 → key code `0xfc` + `HALL_MSG=KEY_HIGH`, level 1 → `0xfd` + `HALL_MSG=KEY_LOW`; polling fallback when no IRQ is available | `xtc,hall-sensor` + `hall-gpios`/`gpios`, `debounce-ms`, `xtc,key-raw0-code`/`raw1-code`, `wakeup-source`; compatible `xtc_hall`; legacy GPIO127 fallback when no DT node is present | QEMU init and proc/input tests pass; both kernels compile. Note: vendor firmware has a GPIO127 conflict with `gpio-keys` `function_1` |
| `drivers/xtc_bt_power` | `xtc_bt_power.ko` | Platform driver `bt_power`; `/dev/btpower` misc device; ioctls `0xbfad` (`BT_CMD_PWR_CTRL`), `0xbfae` (`BT_CMD_CHIP_VERS`), `0xbfac` unsupported; optional rfkill; optional regulators `vddio`/`vddxtal`/`vddcore`/`vddpa`/`vddldo`/`chippwd` and clock; power-on reset low 50 ms → high 50 ms, power-off low 100 ms | `qca,bcm430132` (legacy `qca,bt-reset-gpio`); `xtc,bt-power` + `reset-gpios`, etc. | QEMU ioctl and rfkill/regulator paths pass; both kernels compile |
| `drivers/xtc_bt_lpm` | `xtc_bt_lpm.ko` | Platform driver `brcm_lpm`; `/proc/bluetooth/sleep/{lpm,proto,btwake,btwrite,hostwake,asleep}` (optional `triggerio`); 500 ms wake timer and host-wake IRQ | `brcm,bt_lpm_ctrl` (legacy `bt_host_wake_gpio`/`bt_wake_gpio`); `xtc,bt-lpm` + `host-wake-gpios`/`bt-wake-gpios`/`trigger-gpios` | QEMU procfs read/write and wake path tests pass; both kernels compile |
| `drivers/bbdpl` | `xtc_bbd.ko` | Broadcom BBD + BCM4775 GPS/sensorhub: `/dev/{bbd_shmd,bbd_sensor,bbd_control,bbd_patch,bbd_send}`, `/dev/MODULE_{GPS,SEN,SPH,SMT,TES,UTI,FPD}`, `/dev/ttyBCM`; 26 sensor input devices (`Bbd * Sensor`), per-sensor `enable`/`polling_rate` sysfs and `/sys/class/xtc/<sensor>` links; `/sys/bbd/*` vendor attributes (`camera_mode_ctrl`, `mcu_eis_ctrl`, `mcu_ois_ctrl`, `mcu_ois_gain_x/y`, `mcu_xy_ois_gain`, `mcu_log_switch`, `mcu_wakeup`, `mcu_sync_time`, `mcu_uploadlog`, `pressure_measurement_flag`, `sensor_listen_bigdata`, `wifi_fw_choose`, `wifi_custom_scan`, `mcuCrashBigData`, `pm_inf`, `gps_test_config`, `bbd`, `pl`); HSI framing/CRC; debugfs `rx_inject` | `ssp,bcm4775` (legacy `ssp-host-req`, `ssp-mcu-req`, `ssp-mcu-resp`, `gps-nstandby`, `ap-status`; standard `*-gpios` also supported) | QEMU BBD suite **PASS=10 FAIL=0** on both kernels (device nodes, MODULE_GPS frame, sensor enable frame, `/sys/class/xtc` link, sysfs frame, HSI parsing) |
| `drivers/sensors_ssc` | `sensors_ssc.ko` | `/dev/sensors`, ioctl `_IOR(0x64,3,u32)` (`0x80046403`, DSPS read slow timer); `/sys/kernel/boot_slpi/{boot,ssr}` (write 1); class `ssc`; uses mainline remoteproc API instead of vendor-private calls | `qcom,msm-ssc-sensors`; optional `qcom,rproc`, `qcom,firmware-name` | QEMU `/dev/sensors` open, ioctl, and boot_slpi path tests pass; prints SLPI boot disabled when `qcom,rproc` is absent (safe fallback) |
| `drivers/zinitix_bt541` | `zinitix_bt541.ko` | Zinitix BT541 touchscreen: input name `sec_touchscreen`, `/sys/class/xtc/tp`; vendor sysfs attributes `bigobject_off`, `camera_waterdetect`, `fw_ver`, `multiorder`, `pdwaterstate`, `resumecount_bigdata`, `short_test`, `underwater_detect_face_threshold`; short-test and water-detection register flows; mutually exclusive with CYTTSP5 via input class name checks | `zinitix,bt541`, `zinitix,bt541_ts_device`, `zinitix,bt532`; `zinitix,x_resolution`/`y_resolution`; regulators `vdd`+`vcc_i2c` (also `vddo`/`vcca`); ND01: i2c_4@0x20, reset GPIO64, IRQ GPIO65, 319×359 | QEMU module load and both-kernel builds pass; real touch behavior has not been loaded/validated on the watch |
| `drivers/cyttsp5` | `cyttsp5.ko` | Parade/Cypress TrueTouch Gen5 alternate touchscreen driver; checks input names `sec_touchscreen`/`Zinitix Capacitive TouchScreen`/`cyttsp5` to avoid double-binding with BT541; creates `/sys/class/xtc/tp` | `cypress,tt21000`, `cy,cyttsp5_i2c_adapter` | QEMU module load and both-kernel builds pass |
| `drivers/aw88261` | `snd-soc-aw88261.ko` | Awinic AW88261 Smart PA ASoC driver, DAI names `aw88261-aif` and `smartPA-aif`; firmware from `firmware-name`, default `aw882xx_acf.bin`; `dvdd` optional; legacy `reset-gpio`, `irq-gpio`, `awinic,audio-channel`, `awinic,sync-flag` supported | `awinic,aw88261`, `awinic,aw882xx_smartpa` | QEMU module load and both-kernel builds pass |
| `drivers/audio_nxp9874` | `snd-soc-tfa98xx.ko` | NXP TFA98xx official GPL source v6.21.0 (supports TFA9896), ASoC codec; `trace_printk` allocation disabled for 4.9/5.4 compatibility; official `LICENSE` kept | `nxp,tfa98xx` and `tfa,*` family; ND01 I2C address 0x37 | QEMU log shows `TFA98XX driver version v6.21.0`; both kernels compile |
| `drivers/tas2562` | `snd-soc-tas2562.ko` | TI TAS2562/TAS2564/TAS2110 ASoC amplifier driver; legacy `ti,reset-gpio` property supported | `ti,tas2562`, `ti,tas2564`, `ti,tas2110` | QEMU module load and both-kernel builds pass |
| `drivers/pn544` | `pn544_i2c.ko` | NXP PN553/PN544/PN548 I2C NFC; `/dev/pn553`; ioctls including `PN544_SET_PWR`, `P61_GET_PWR_STATUS`, `P61_SET_SPI_PWR`, `P61_SET_WIRED_ACCESS` and the eSE power/access state machine | `nxp,pn544`, `nxp,pn548`, `nxp,pn553`; properties `nxp,pn544-irq`, `-ven`, `-fw-dwnld`, `-ese-pwr`, `-iso-pwr-rst` | QEMU NFC suite **PASS=2 FAIL=0** on both kernels (`P61_GET_PWR_STATUS`, `PN544_SET_PWR(0/1)`); module loads |
| `drivers/panel_rm69092` | `panel_rm69092.ko` | Tianma RM69092 320×360 QVGA DSI command-mode panel: on/off/eyeshield/scancode/idle/dcnode command tables extracted verbatim from the ND01 DT; registers a DRM panel driver under `CONFIG_DRM_MIPI_DSI` | `qcom,mdss_dsi_tianma_rm69092_qvga_cmd`, `xtc,panel-rm69092` | QEMU module load and both-kernel builds pass; no hardware DSI validation |

## Key ABI (read-only on-device ND01 checks)

- `/sys/class/xtc/<name>`: symlinks to input device directories, e.g. `/sys/class/xtc/accel -> .../input/input2`; actual attribute paths are `/sys/class/xtc/accel/accel/enable`, `/sys/class/xtc/tp/fw_ver`.
- `/sys/kernel/xtc_msg_hub/{msg_hub,msg_switch}` (not the old `/sys/kernel/msg_hub/*` path).
- `/sys/devices/platform/soc/soc:xtc_vibrator/xtc_vib`; debugfs `/sys/kernel/debug/xtc_vibrator/enable`.
- `/proc/xtchall`; the ND01 hall sensor has no DT node and the vendor driver hardcodes GPIO127.
- `/sys/kernel/boot_slpi/{boot,ssr}`, `/sys/class/ssc/sensors`, `/dev/sensors`.
- `/proc/bluetooth/sleep/*`, `/dev/btpower`; live platform driver names are `bt_power`, `brcm_lpm`, `sensors-ssc`, `xtc_vibrator`.
- Touch input name `sec_touchscreen`; BT541 vendor sysfs attributes: `bigobject_off`, `camera_waterdetect`, `fw_ver`, `multiorder`, `pdwaterstate`, `resumecount_bigdata`, `short_test`, `underwater_detect_face_threshold`.
- The ND01 AW88261 DT node has no `dvdd-supply`, but has `reset-gpio` and `irq-gpio`; firmware is `aw882xx_acf.bin` (1012 bytes); the vendor machine driver expects DAI name `smartPA-aif`.

## Building

Requirements: a configured target kernel build tree and an ARM cross toolchain (GNU make and gcc).

```bash
# Linux 5.4.210
make -j1 KDIR=/path/to/linux-5.4.210/out \
    ARCH=arm CROSS_COMPILE=arm-linux-gnu-

# Linux 4.9.193 (requires HOSTCFLAGS=-fcommon)
make -j1 KDIR=/path/to/linux-4.9.193/out \
    ARCH=arm CROSS_COMPILE=arm-linux-gnu- HOSTCFLAGS=-fcommon
```

Notes:

- Build serially (`-j1`) to avoid overwriting artifacts between 4.9 and 5.4 builds.
- Each module directory also provides standalone `Makefile`, `Kconfig`, and `dkms.conf`.
- Prebuilt `.ko` files only match the corresponding 4.9.193 / 5.4.210 kernel configuration; rebuild against your target kernel tree for other kernels.
- Load order: load `xtc_misc.ko` first (creates `/sys/class/xtc`), then modules depending on it (BBD/touch).
- Pick one touch driver: do not load both `zinitix_bt541.ko` and `cyttsp5.ko` on the same input device (the drivers check for this and return `-ENODEV`).
- The `xtc_hall` legacy fallback uses GPIO127, which conflicts with `gpio-keys` `function_1` on the vendor firmware; resolve pin ownership before integrating the board DTS.

## QEMU Verification

`qemu/init/init.c` is a freestanding init with no libc dependency. It loads all 15 modules in order on QEMU ARM `virt` and runs sysfs/proc/dev/ioctl/Netlink smoke tests.

```bash
# Base test (Linux 5.4.210 example)
KERNEL_IMAGE=/path/to/zImage \
QEMU_MODULE_DIR=$PWD/prebuilt/linux-5.4.210-arm \
QEMU_OVERLAY=$PWD/dts/qemu-virt-overlay.dts \
LOG=$PWD/qemu/base.log \
qemu/run-qemu.sh

# BBD / BCM4775 test
KERNEL_IMAGE=/path/to/zImage \
QEMU_MODULE_DIR=$PWD/prebuilt/linux-5.4.210-arm \
QEMU_OVERLAY=$PWD/dts/qemu-virt-bbd-overlay.dts \
LOG=$PWD/qemu/bbd.log \
qemu/run-qemu.sh

# NFC / SSC test
KERNEL_IMAGE=/path/to/zImage \
QEMU_MODULE_DIR=$PWD/prebuilt/linux-5.4.210-arm \
QEMU_OVERLAY=$PWD/dts/qemu-virt-nfc-overlay.dts \
LOG=$PWD/qemu/nfc.log \
qemu/run-qemu.sh
```

The host needs `qemu-system-arm`, `dtc`, `fdtoverlay`, and an ARM cross compiler (default prefix `arm-linux-gnueabi-`, overridable with `CROSS_COMPILE`).

### Results (logs in this repository)

| Log file | Kernel | Coverage | Result |
| --- | --- | --- | --- |
| `qemu/qemu-smoke.log` | 5.4.210 | All module loads, msg_hub, bt_power/lpm, vibrator, hall, sensors_ssc | PASS=2, FAIL=0 |
| `qemu/qemu-smoke-4.9.log` | 4.9.193 | Same as above | PASS=2, FAIL=0 |
| `qemu/qemu-smoke-bbd.log` | 5.4.210 | BBD/BCM4775 device nodes, MODULE_GPS frame, sensor enable, `/sys/class/xtc` link, BBD sysfs, HSI parsing | PASS=10, FAIL=0 |
| `qemu/qemu-smoke-bbd-4.9.log` | 4.9.193 | Same as above | PASS=10, FAIL=0 |
| `qemu/qemu-smoke-nfc.log` | 5.4.210 | PN553 ioctls, sensors_ssc device and ioctl | PASS=2, FAIL=0 |
| `qemu/qemu-smoke-nfc-4.9.log` | 4.9.193 | Same as above | PASS=2, FAIL=0 |

None of the six logs contains `WARNING`, `BUG`, `Call Trace`, or `FAIL`. The base logs also contain many successful `init_module` and sysfs/proc/dev operations (not counted as explicit `PASS` lines). These are smoke tests proving the ABI and protocol paths run; **they do not constitute complete real-hardware behavior validation**.

## Vendor Stacks Not Ported

The following drivers are not included because they depend on Qualcomm/Broadcom private ABIs, irreplaceable firmware, or lack public protocol/source documentation; a clean port requires vendor source, protocol documentation, or hardware data:

- `camera_msm`: MSM CCI/ISP and `qcom,camera` private ABI; mainline 5.4 only has generic sensors such as `ov5675`, and the ND01 DT does not bind via mainline sensor compatibles.
- `emmc_hcgc`: depends on msm `mmc_send_cmd56` and `mmc_blk_data` private extensions; no live hcgc sysfs attributes to compare against.
- `pm660_power` / `xtc_battery`: Qualcomm SMB2/FG gen3 and vendor votable power stack with no complete mainline equivalent.
- `wifi_bcmdhd` / `wifi_pronto`: Broadcom/QCA private WLAN stack and irreplaceable firmware.
- `audio_fs19xx`: roughly 6.4k lines of decompiled logic, no public GPL source or protocol documentation, and not actually bound on ND01.
- `audio_qcom` / ADSP / WCD audio framework: depends on the complete Qualcomm vendor audio stack.
- `xtc_lastkmsg`: depends on fixed reserved bootlog physical memory and vendor partition format.

## Evidence Sources

- ND01 device tree and runtime DT (GPIOs, touch, and panel parameters in `nd01-xtc-drivers.dtsi`).
- Read-only checks on the connected watch: `/sys`, `/proc`, `/dev`, `/sys/class/xtc`, input device names, sysfs attributes, and dmesg.
- Disassembly and protocol analysis of vendor kernel binaries (`vmlinux` and vendor `.ko` files).
- Public GPL-2.0 upstream and vendor-open-source drivers (origins are recorded in file headers and Kconfig).

## License

The code in this repository is primarily licensed under **GPL-2.0**; per-file SPDX identifiers and copyright headers are authoritative. `drivers/audio_nxp9874/LICENSE` is the official GPL-2.0 license text for TFA98xx. The root [LICENSE](LICENSE) contains the full GPL-2.0 text.
