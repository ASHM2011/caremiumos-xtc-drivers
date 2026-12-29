ifneq ($(KERNELRELEASE),)
ccflags-y += -I$(src)/../../include
obj-m += zinitix_bt541.o
zinitix_bt541-y := src/zinitix_bt541.o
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
