ifneq ($(KERNELRELEASE),)
ccflags-y += -I$(src)/../../include
obj-m += xtc_bbd.o
xtc_bbd-y := src/bbd.o src/bcm_gps_regs.o src/bcm_gps_spi.o src/bbd_sensorhub.o
ccflags-y += -I$(src)/src
else
KVER ?= $(shell uname -r)
KDIR ?= /lib/modules/$(KVER)/build
.PHONY: all modules clean install
all: modules
modules:
	$(MAKE) -C $(KDIR) M=$(CURDIR) modules
clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) clean
install: modules
	$(MAKE) -C $(KDIR) M=$(CURDIR) modules_install
endif
