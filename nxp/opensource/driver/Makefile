# kalama out-of-tree module settings (vendor headers, CONFIG_* macros, symvers)
include $(dir $(lastword $(MAKEFILE_LIST)))../../../kalama_modules.mk

KERNEL_SRC ?= /lib/modules/$(shell uname -r)/build

M ?= $(CURDIR)

KBUILD_OPTIONS += NFC_ROOT=$(KERNEL_SRC)/$(M)

all:
	$(MAKE) -C $(KERNEL_SRC) M=$(M) modules $(KBUILD_OPTIONS)

modules_install:
	$(MAKE) INSTALL_MOD_STRIP=1 -C $(KERNEL_SRC) M=$(M) modules_install

clean:
	$(MAKE) -C $(KERNEL_SRC) M=$(M) clean
