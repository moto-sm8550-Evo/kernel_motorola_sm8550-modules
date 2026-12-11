# kalama out-of-tree module settings (vendor headers, CONFIG_* macros, symvers)
include $(dir $(lastword $(MAKEFILE_LIST)))../../../../kalama_modules.mk

#By default build for CLD
RMNET_PERF_TETHER_SELECT := CONFIG_RMNET_PERF_TETHER=m

DATARMNET_CORE_PATH := datarmnet/core
RMNET_CORE_PATH := $(KERNEL_SRC)/$(M)/../../$(DATARMNET_CORE_PATH)
RMNET_CORE_INC_DIR := $(RMNET_CORE_PATH)

KBUILD_OPTIONS += $(RMNET_PERF_TETHER_SELECT)
KBUILD_OPTIONS += $(KBUILD_EXTRA) # Extra config if any
KBUILD_OPTIONS += RMNET_CORE_INC_DIR=$(RMNET_CORE_INC_DIR)
KBUILD_OPTIONS += RMNET_CORE_PATH=$(RMNET_CORE_PATH)
KBUILD_OPTIONS += DATARMNET_CORE_PATH=$(DATARMNET_CORE_PATH)

M ?= $(CURDIR)

all:
	$(MAKE) -C $(KERNEL_SRC) M=$(M) modules $(KBUILD_OPTIONS)

modules_install:
	$(MAKE) INSTALL_MOD_STRIP=1 -C $(KERNEL_SRC) M=$(M) modules_install

clean:
	$(MAKE) -C $(KERNEL_SRC) M=$(M) clean
