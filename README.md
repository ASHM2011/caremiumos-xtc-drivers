# CaremiumOS XTC Z9 (ND01) Clean Drivers

[中文](README.md) | [English](README.en.md)

面向小天才 Z9（XTC ND01，`msm8937_32go_nd01`，SDM429W，Android 8.1，厂商内核 Linux 4.9.193-perf）的 out-of-tree Linux 驱动集合。所有模块均同时支持 **Linux 4.9.193** 与 **Linux 5.4.210**（ARM）构建，并在 QEMU ARM `virt` 平台上完成了冒烟验证。

> 说明：本仓库同时包含两类驱动：
> 1. 基于公开 GPL-2.0 上游源码移植/backport 的驱动（AW88261、TAS2562、TFA98xx、CYTTSP5、Zinitix BT541、BBD/BCM4775、PN553/PN544、sensors_ssc 等）；
> 2. 依据 ND01 设备树、实时系统 ABI 与厂商二进制反编译协议重写的 clean-room 实现（`xtc_misc`、`xtc_msg_hub`、`xtc_vibrator`、`xtc_hall`、`xtc_bt_power`、`xtc_bt_lpm`、BBD sensorhub 扩展、BT541 厂商 sysfs 扩展等）。
>
> 每个源文件保留原有版权与 SPDX/许可证头。反编译二进制仅用于还原协议与 ABI，未将厂商源码复制进 clean-room 模块。

## 当前状态

- **模块数量**：15 个（`drivers/` 下每个子目录对应一个模块）。
- **双内核构建**：Linux 4.9.193 与 5.4.210 ARM 均 clean 编译通过，无 warning/error。
- **预编译产物**：`prebuilt/linux-4.9.193-arm/` 与 `prebuilt/linux-5.4.210-arm/` 各 15 个 `.ko`，vermagic 与目标内核版本一致。
- **QEMU 冒烟测试**：6 份日志全部无 FAIL / WARNING / BUG / Call Trace。
- **真机状态**：已在连接的手表上通过只读方式核对 sysfs/proc/dev/DT ABI；由于手表 shell 无 root，**尚未在真机上加载这些 `.ko`**。QEMU 验证覆盖模块加载、ABI 路径、ioctl、Netlink 与协议帧解析，不等价于真实硬件的电气时序与固件交互验证。

## 目录结构

```text
.
├── README.md                     # 中文说明（本文件）
├── README.en.md                  # English README
├── LICENSE                       # GPL-2.0
├── Makefile                      # 顶层构建入口
├── include/
│   └── xtc_compat.h              # 4.9 / 5.4 兼容层与小工具
├── drivers/                      # 15 个驱动模块（每个子目录一个模块）
│   ├── xtc_misc/                 # /sys/class/xtc 与链接辅助
│   ├── xtc_msg_hub/              # XTC 消息中心（sysfs + Netlink 23）
│   ├── xtc_vibrator/             # 振动马达
│   ├── xtc_hall/                 # 霍尔传感器
│   ├── xtc_bt_power/             # BCM430132 蓝牙供电/复位
│   ├── xtc_bt_lpm/               # BCM430132 蓝牙 LPM（BlueSleep）
│   ├── bbdpl/                    # Broadcom BBD / BCM4775 GPS + sensorhub
│   ├── sensors_ssc/              # Qualcomm SSC / SLPI 接口
│   ├── zinitix_bt541/            # Zinitix BT541 触摸
│   ├── cyttsp5/                  # Cypress/Parade CYTTSP5 触摸（备选）
│   ├── aw88261/                  # Awinic AW88261 Smart PA
│   ├── audio_nxp9874/            # NXP TFA98xx / TFA9896（含官方 LICENSE）
│   ├── tas2562/                  # TI TAS2562/TAS2564/TAS2110
│   ├── pn544/                    # NXP PN553/PN544/PN548 NFC
│   └── panel_rm69092/            # Tianma RM69092 DSI 面板命令表与驱动
├── dts/
│   ├── nd01-xtc-drivers.dtsi     # ND01 板级片段（GPIO127/129、触摸等）
│   ├── qemu-virt-overlay.dts     # QEMU 平台驱动 overlay
│   ├── qemu-virt-bbd-overlay.dts # QEMU BBD/BCM4775 overlay
│   └── qemu-virt-nfc-overlay.dts # QEMU PN553 overlay
├── prebuilt/
│   ├── linux-4.9.193-arm/        # 4.9.193 预编译 .ko（15 个）
│   └── linux-5.4.210-arm/        # 5.4.210 预编译 .ko（15 个）
└── qemu/
    ├── init/init.c               # 无 libc 的 freestanding 冒烟测试 init
    ├── build-initramfs.sh        # 构建测试 initramfs
    ├── build-test-kernel.sh      # 构建测试内核辅助脚本
    ├── run-qemu.sh               # 启动 QEMU 并执行测试
    └── qemu-smoke*.log           # 6 份验证日志
```

## 模块清单

| 目录 | 输出模块 | 功能与用户态 ABI | 设备树匹配 / 绑定 | 验证情况 |
| --- | --- | --- | --- | --- |
| `drivers/xtc_misc` | `xtc_misc.ko` | 创建 `/sys/class/xtc`，导出 `xtc_sysfslink_register_name()` / `xtc_sysfslink_unregister()` 供 BBD/触摸创建 `<name>` 链接；需最先加载 | 无 | QEMU 中 BBD 创建 `/sys/class/xtc/accel` 链接 PASS |
| `drivers/xtc_msg_hub` | `xtc_msg_hub.ko` | `/sys/kernel/xtc_msg_hub/{msg_hub,msg_switch}`；Netlink 协议 23；`msg_hub` 读守护进程在线状态（初始 `-1`，握手后 `1`），写 `0x124` 字节结构 `{int type; char module[16]; char submodule[16]; char payload[256]}` 转发；驱动对守护进程消息回 4 字节 `"ack"`；`msg_switch` 读 `0/1`，写 `on/off` | 无 | QEMU 握手 ack、292 字节转发、开关读写均 PASS；未移植厂商标 `bbk_softdog` 自动重启逻辑 |
| `drivers/xtc_vibrator` | `xtc_vibrator.ko` | 输入力反馈设备 `xtc_vibrator`（`FF_CONSTANT`），sysfs `play`、`xtc_vib`，debugfs `/sys/kernel/debug/xtc_vibrator/enable`，模块参数 `shutdown_position` | `xtc,vibrator` + `vibrator-gpios`/`gpios`；兼容旧节点 `xtc_vibrator` + `pin`/`active_low`/`xtc,shutdown-position-mode`；ND01 使用 GPIO129 | QEMU sysfs/debugfs/input FF 测试通过；双内核编译通过 |
| `drivers/xtc_hall` | `xtc_hall.ko` | `/proc/xtchall`（0444）；电平 0→键码 `0xfc` + `HALL_MSG=KEY_HIGH`，电平 1→键码 `0xfd` + `HALL_MSG=KEY_LOW`；无 IRQ 时回退轮询 | `xtc,hall-sensor` + `hall-gpios`/`gpios`、`debounce-ms`、`xtc,key-raw0-code`/`raw1-code`、`wakeup-source`；兼容 `xtc_hall`；无 DT 节点时 legacy fallback 到 GPIO127 | QEMU 初始化与 proc/input 测试通过；双内核编译通过。注意厂商固件中 GPIO127 与 `gpio-keys` 的 `function_1` 冲突 |
| `drivers/xtc_bt_power` | `xtc_bt_power.ko` | 平台驱动 `bt_power`；`/dev/btpower` misc 设备；ioctl `0xbfad`（`BT_CMD_PWR_CTRL`）、`0xbfae`（`BT_CMD_CHIP_VERS`），`0xbfac` 不支持；可选 rfkill；可选稳压器 `vddio`/`vddxtal`/`vddcore`/`vddpa`/`vddldo`/`chippwd` 与时钟；上电复位 low 50ms→high 50ms，下电 low 100ms | `qca,bcm430132`（旧属性 `qca,bt-reset-gpio`）；`xtc,bt-power` + `reset-gpios` 等 | QEMU ioctl 与 rfkill/regulator 路径测试通过；双内核编译通过 |
| `drivers/xtc_bt_lpm` | `xtc_bt_lpm.ko` | 平台驱动 `brcm_lpm`；`/proc/bluetooth/sleep/{lpm,proto,btwake,btwrite,hostwake,asleep}`（可选 `triggerio`）；500ms 唤醒定时器与 host-wake 中断 | `brcm,bt_lpm_ctrl`（旧属性 `bt_host_wake_gpio`/`bt_wake_gpio`）；`xtc,bt-lpm` + `host-wake-gpios`/`bt-wake-gpios`/`trigger-gpios` | QEMU procfs 读写与唤醒路径测试通过；双内核编译通过 |
| `drivers/bbdpl` | `xtc_bbd.ko` | Broadcom BBD + BCM4775 GPS/sensorhub：`/dev/{bbd_shmd,bbd_sensor,bbd_control,bbd_patch,bbd_send}`、`/dev/MODULE_{GPS,SEN,SPH,SMT,TES,UTI,FPD}`、`/dev/ttyBCM`；26 个传感器输入设备（`Bbd * Sensor`）、每传感器 `enable`/`polling_rate` sysfs 与 `/sys/class/xtc/<sensor>` 链接；`/sys/bbd/*` 厂商属性（`camera_mode_ctrl`、`mcu_eis_ctrl`、`mcu_ois_ctrl`、`mcu_ois_gain_x/y`、`mcu_xy_ois_gain`、`mcu_log_switch`、`mcu_wakeup`、`mcu_sync_time`、`mcu_uploadlog`、`pressure_measurement_flag`、`sensor_listen_bigdata`、`wifi_fw_choose`、`wifi_custom_scan`、`mcuCrashBigData`、`pm_inf`、`gps_test_config`、`bbd`、`pl`）；HSI 帧解析/CRC；debugfs `rx_inject` | `ssp,bcm4775`（旧属性 `ssp-host-req`、`ssp-mcu-req`、`ssp-mcu-resp`、`gps-nstandby`、`ap-status`；亦有标准 `*-gpios`） | 双内核 QEMU BBD 套件各 **PASS=10 FAIL=0**（设备节点、MODULE_GPS 帧、传感器 enable 帧、`/sys/class/xtc` 链接、sysfs 帧、HSI 解析） |
| `drivers/sensors_ssc` | `sensors_ssc.ko` | `/dev/sensors`，ioctl `_IOR(0x64,3,u32)`（`0x80046403`，DSPS 读慢速定时器）；`/sys/kernel/boot_slpi/{boot,ssr}`（写 1）；class `ssc`；用 mainline remoteproc API 替代厂商私有调用 | `qcom,msm-ssc-sensors`；可选 `qcom,rproc`、`qcom,firmware-name` | QEMU `/dev/sensors` 打开、ioctl、boot_slpi 路径测试通过；无 `qcom,rproc` 时打印 SLPI boot disabled（安全降级） |
| `drivers/zinitix_bt541` | `zinitix_bt541.ko` | Zinitix BT541 触摸：输入名 `sec_touchscreen`，`/sys/class/xtc/tp`；厂商 sysfs 属性 `bigobject_off`、`camera_waterdetect`、`fw_ver`、`multiorder`、`pdwaterstate`、`resumecount_bigdata`、`short_test`、`underwater_detect_face_threshold`；实现短测试、防水检测等寄存器流程；与 CYTTSP5 通过 input class 名称互斥 | `zinitix,bt541`、`zinitix,bt541_ts_device`、`zinitix,bt532`；`zinitix,x_resolution`/`y_resolution`；稳压器 `vdd`+`vcc_i2c`（兼容 `vddo`/`vcca`）；ND01：i2c_4@0x20、reset GPIO64、irq GPIO65、319×359 | QEMU 模块加载与双内核编译通过；真实触摸行为未在手表上加载验证 |
| `drivers/cyttsp5` | `cyttsp5.ko` | Parade/Cypress TrueTouch Gen5 备选触摸驱动；输入名检查 `sec_touchscreen`/`Zinitix Capacitive TouchScreen`/`cyttsp5` 以避免与 BT541 重复绑定；创建 `/sys/class/xtc/tp` | `cypress,tt21000`、`cy,cyttsp5_i2c_adapter` | QEMU 模块加载与双内核编译通过 |
| `drivers/aw88261` | `snd-soc-aw88261.ko` | Awinic AW88261 Smart PA ASoC 驱动，DAI 名 `aw88261-aif` 与 `smartPA-aif`；固件优先 `firmware-name`，默认 `aw882xx_acf.bin`；`dvdd` 为可选稳压器；兼容旧 `reset-gpio`、`irq-gpio`、`awinic,audio-channel`、`awinic,sync-flag` | `awinic,aw88261`、`awinic,aw882xx_smartpa` | QEMU 模块加载与双内核编译通过 |
| `drivers/audio_nxp9874` | `snd-soc-tfa98xx.ko` | NXP TFA98xx 官方 GPL 源码 v6.21.0（支持 TFA9896），ASoC codec；禁用 `trace_printk` 分配以适配 4.9/5.4；保留官方 `LICENSE` | `nxp,tfa98xx` 及 `tfa,*` 系列；ND01 I2C 地址 0x37 | QEMU 加载日志显示 `TFA98XX driver version v6.21.0`；双内核编译通过 |
| `drivers/tas2562` | `snd-soc-tas2562.ko` | TI TAS2562/TAS2564/TAS2110 ASoC 放大器驱动；兼容旧属性 `ti,reset-gpio` | `ti,tas2562`、`ti,tas2564`、`ti,tas2110` | QEMU 模块加载与双内核编译通过 |
| `drivers/pn544` | `pn544_i2c.ko` | NXP PN553/PN544/PN548 I2C NFC；`/dev/pn553`；ioctl 含 `PN544_SET_PWR`、`P61_GET_PWR_STATUS`、`P61_SET_SPI_PWR`、`P61_SET_WIRED_ACCESS` 等 eSE 电源/访问状态机 | `nxp,pn544`、`nxp,pn548`、`nxp,pn553`；属性 `nxp,pn544-irq`、`-ven`、`-fw-dwnld`、`-ese-pwr`、`-iso-pwr-rst` | 双内核 QEMU NFC 套件各 **PASS=2 FAIL=0**（`P61_GET_PWR_STATUS`、`PN544_SET_PWR(0/1)`）；模块加载成功 |
| `drivers/panel_rm69092` | `panel_rm69092.ko` | Tianma RM69092 320×360 QVGA DSI 命令模式面板：从 ND01 DT 原样提取 on/off/eyeshield/scancode/idle/dcnode 命令表，并按需在 `CONFIG_DRM_MIPI_DSI` 下注册 DRM panel 驱动 | `qcom,mdss_dsi_tianma_rm69092_qvga_cmd`、`xtc,panel-rm69092` | QEMU 模块加载与双内核编译通过；无硬件 DSI 验证 |

## 关键 ABI 对照（来自 ND01 实机只读核对）

- `/sys/class/xtc/<name>`：指向输入设备目录的符号链接，例如 `/sys/class/xtc/accel -> .../input/input2`；属性实际路径为 `/sys/class/xtc/accel/accel/enable`、`/sys/class/xtc/tp/fw_ver`。
- `/sys/kernel/xtc_msg_hub/{msg_hub,msg_switch}`（注意不是旧路径 `/sys/kernel/msg_hub/*`）。
- `/sys/devices/platform/soc/soc:xtc_vibrator/xtc_vib`；debugfs `/sys/kernel/debug/xtc_vibrator/enable`。
- `/proc/xtchall`；霍尔传感器在 ND01 上无 DT 节点，vendor 驱动硬编码 GPIO127。
- `/sys/kernel/boot_slpi/{boot,ssr}`、`/sys/class/ssc/sensors`、`/dev/sensors`。
- `/proc/bluetooth/sleep/*`、`/dev/btpower`；实机平台驱动名为 `bt_power`、`brcm_lpm`、`sensors-ssc`、`xtc_vibrator`。
- 触摸输入名 `sec_touchscreen`；BT541 厂商 sysfs 属性：`bigobject_off`、`camera_waterdetect`、`fw_ver`、`multiorder`、`pdwaterstate`、`resumecount_bigdata`、`short_test`、`underwater_detect_face_threshold`。
- AW88261 在 ND01 DT 中无 `dvdd-supply`，有 `reset-gpio`、`irq-gpio`；固件为 `aw882xx_acf.bin`（1012 字节）；厂商 machine driver 期望 DAI 名 `smartPA-aif`。

## 构建

依赖：已配置好的目标内核构建树、ARM 交叉编译器（GNU make、gcc）。

```bash
# Linux 5.4.210
make -j1 KDIR=/path/to/linux-5.4.210/out \
    ARCH=arm CROSS_COMPILE=arm-linux-gnu-

# Linux 4.9.193（需要 HOSTCFLAGS=-fcommon）
make -j1 KDIR=/path/to/linux-4.9.193/out \
    ARCH=arm CROSS_COMPILE=arm-linux-gnu- HOSTCFLAGS=-fcommon
```

注意事项：

- 建议串行构建（`-j1`），避免 4.9/5.4 构建产物互相覆盖。
- 每个模块目录同时提供独立的 `Makefile`、`Kconfig`、`dkms.conf`，可按需单独构建。
- 预编译 `.ko` 仅适用于对应的 4.9.193 / 5.4.210 内核配置；其他内核请在目标内核树中重新编译。
- 加载顺序：先加载 `xtc_misc.ko`（创建 `/sys/class/xtc`），再加载依赖它的 BBD/触摸模块。
- 触摸驱动二选一：不要在同一个输入设备上同时加载 `zinitix_bt541.ko` 与 `cyttsp5.ko`（驱动内部有互斥检查，会返回 `-ENODEV`）。
- `xtc_hall` 的 legacy fallback 使用 GPIO127，与厂商 `gpio-keys` 的 `function_1` 存在引脚冲突，集成到板级 DTS 前需先解决归属。

## QEMU 验证

`qemu/init/init.c` 是一个不依赖 libc 的 freestanding init，在 QEMU ARM `virt` 上按顺序加载全部 15 个模块，并执行 sysfs/proc/dev/ioctl/Netlink 冒烟测试。

```bash
# 基础测试（5.4.210 示例）
KERNEL_IMAGE=/path/to/zImage \
QEMU_MODULE_DIR=$PWD/prebuilt/linux-5.4.210-arm \
QEMU_OVERLAY=$PWD/dts/qemu-virt-overlay.dts \
LOG=$PWD/qemu/base.log \
qemu/run-qemu.sh

# BBD / BCM4775 测试
KERNEL_IMAGE=/path/to/zImage \
QEMU_MODULE_DIR=$PWD/prebuilt/linux-5.4.210-arm \
QEMU_OVERLAY=$PWD/dts/qemu-virt-bbd-overlay.dts \
LOG=$PWD/qemu/bbd.log \
qemu/run-qemu.sh

# NFC / SSC 测试
KERNEL_IMAGE=/path/to/zImage \
QEMU_MODULE_DIR=$PWD/prebuilt/linux-5.4.210-arm \
QEMU_OVERLAY=$PWD/dts/qemu-virt-nfc-overlay.dts \
LOG=$PWD/qemu/nfc.log \
qemu/run-qemu.sh
```

需要宿主安装 `qemu-system-arm`、`dtc`、`fdtoverlay` 与 ARM 交叉编译器（默认前缀 `arm-linux-gnueabi-`，可通过 `CROSS_COMPILE` 覆盖）。

### 验证结果（仓库内日志）

| 日志文件 | 内核 | 覆盖内容 | 结果 |
| --- | --- | --- | --- |
| `qemu/qemu-smoke.log` | 5.4.210 | 全部模块加载、msg_hub、bt_power/lpm、vibrator、hall、sensors_ssc | PASS=2, FAIL=0 |
| `qemu/qemu-smoke-4.9.log` | 4.9.193 | 同上 | PASS=2, FAIL=0 |
| `qemu/qemu-smoke-bbd.log` | 5.4.210 | BBD/BCM4775 设备节点、MODULE_GPS 帧、传感器 enable、`/sys/class/xtc` 链接、BBD sysfs、HSI 解析 | PASS=10, FAIL=0 |
| `qemu/qemu-smoke-bbd-4.9.log` | 4.9.193 | 同上 | PASS=10, FAIL=0 |
| `qemu/qemu-smoke-nfc.log` | 5.4.210 | PN553 ioctl、sensors_ssc 设备与 ioctl | PASS=2, FAIL=0 |
| `qemu/qemu-smoke-nfc-4.9.log` | 4.9.193 | 同上 | PASS=2, FAIL=0 |

六份日志均未出现 `WARNING`、`BUG`、`Call Trace` 或 `FAIL`；基础日志中另有大量 `init_module`、sysfs/proc/dev 操作返回 ok（非 `PASS` 计数项）。这些是冒烟验证，用于证明 ABI 与协议路径可运行，**不等价于真实硬件的完整行为验证**。

## 尚未移植的厂商私有栈

以下驱动因依赖 Qualcomm/Broadcom 私有 ABI、不可替代固件，或缺少公开协议/源码，未纳入本仓库；需要厂商源码、协议文档或硬件资料后才能 clean 移植：

- `camera_msm`：MSM CCI/ISP 与 `qcom,camera` 私有 ABI；主线 5.4 仅有 `ov5675` 等通用 sensor 驱动，ND01 DT 不按主线 compatible 绑定。
- `emmc_hcgc`：依赖 msm `mmc_send_cmd56`、`mmc_blk_data` 私有扩展；实机无 hcgc sysfs 属性可对照。
- `pm660_power` / `xtc_battery`：Qualcomm SMB2/FG gen3 与 vendor votable 电源栈，主线无完整对应实现。
- `wifi_bcmdhd` / `wifi_pronto`：Broadcom/QCA 私有 WLAN 栈与不可替代固件。
- `audio_fs19xx`：约 6.4k 行反编译逻辑，无公开 GPL 源码或协议文档，ND01 未实际绑定。
- `audio_qcom` / ADSP / WCD 音频框架：依赖完整 Qualcomm 厂商音频栈。
- `xtc_lastkmsg`：依赖固定预留 bootlog 物理内存与厂商分区格式。

## 证据来源

- ND01 设备树与运行时 DT（`nd01-xtc-drivers.dtsi` 中的 GPIO、触摸、面板参数）。
- 连接手表上的只读检查：`/sys`、`/proc`、`/dev`、`/sys/class/xtc`、输入设备名、sysfs 属性与 dmesg。
- 厂商内核二进制（`vmlinux` 与 vendor `.ko`）的反汇编/协议分析。
- 公开 GPL-2.0 上游与厂商开源驱动（来源已写入各文件头与 Kconfig）。

## 许可证

本仓库代码以 **GPL-2.0** 为主，各部分以源文件 SPDX 标识与版权头为准；`drivers/audio_nxp9874/LICENSE` 为 TFA98xx 官方 GPL-2.0 许可证文本。根目录 [LICENSE](LICENSE) 提供 GPL-2.0 全文。
