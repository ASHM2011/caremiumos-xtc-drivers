ifneq ($(KERNELRELEASE),)
ccflags-y += -I$(src)/../../include
obj-m += snd-soc-aw88261.o
snd-soc-aw88261-y := src/aw88261.o \
		     src/aw88395/aw88395_device.o \
		     src/aw88395/aw88395_lib.o
ccflags-y += -I$(src)/src -I$(src)/src/aw88395
ccflags-y += -Wno-declaration-after-statement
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
