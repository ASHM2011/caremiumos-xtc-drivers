ifneq ($(KERNELRELEASE),)
ccflags-y += -I$(src)/../../include
obj-m += pn544_i2c.o
pn544_i2c-y := src/pn553.o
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
