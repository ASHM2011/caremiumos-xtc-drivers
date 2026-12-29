# SPDX-License-Identifier: GPL-2.0
# Build all clean XTC drivers as out-of-tree Linux modules.
#
# Examples:
#   make KDIR=/path/to/linux-5.4.210/build ARCH=arm CROSS_COMPILE=arm-linux-gnu-
#   make KDIR=/lib/modules/$(uname -r)/build
#   make qemu-test KERNEL_IMAGE=/path/to/zImage

KDIR ?= /lib/modules/$(shell uname -r)/build
ARCH ?=
CROSS_COMPILE ?=
MODDIRS := drivers/xtc_vibrator drivers/xtc_hall drivers/xtc_msg_hub \
	   drivers/zinitix_bt541 drivers/cyttsp5 drivers/aw88261 drivers/xtc_bt_power drivers/xtc_bt_lpm drivers/pn544 drivers/panel_rm69092 \
	   drivers/xtc_misc drivers/bbdpl drivers/sensors_ssc drivers/tas2562 drivers/audio_nxp9874
MAKE_ENV := KDIR=$(KDIR) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE)
ifneq ($(ARCH),)
MAKE_ENV += ARCH=$(ARCH)
endif

.PHONY: all modules $(MODDIRS) clean

all: modules

modules: $(MODDIRS)

$(MODDIRS):
	$(MAKE) -C $@ $(MAKE_ENV) modules

clean:
	@for d in $(MODDIRS); do $(MAKE) -C $$d $(MAKE_ENV) clean; done

qemu-test:
	KERNEL_IMAGE=$(KERNEL_IMAGE) QEMU=$(QEMU) QEMU_LIB=$(QEMU_LIB) \
		CROSS_COMPILE=$(CROSS_COMPILE) qemu/run-qemu.sh
