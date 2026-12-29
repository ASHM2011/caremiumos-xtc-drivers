ifneq ($(KERNELRELEASE),)
ccflags-y += -I$(src)/inc -I$(src)/../../include
ccflags-y += -DTFA98XX_GIT_VERSIONS='"v6.21.0"'
obj-m += snd-soc-tfa98xx.o
snd-soc-tfa98xx-y := src/tfa98xx.o src/tfa_container.o src/tfa_dsp.o src/tfa_init.o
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
