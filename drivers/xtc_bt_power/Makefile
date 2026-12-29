ifneq ($(KERNELRELEASE),)
ccflags-y += -I$(src)/../../include
obj-m += xtc_bt_power.o
xtc_bt_power-y := src/xtc_bt_power.o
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
