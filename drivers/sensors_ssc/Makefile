ifneq ($(KERNELRELEASE),)
ccflags-y += -I$(src)/../../include
obj-m += sensors_ssc.o
sensors_ssc-y := src/sensors_ssc.o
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
