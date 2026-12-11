# SPDX-License-Identifier: GPL-2.0-only
#
# Shared settings for every out-of-tree module in kernel/motorola/sm8550-modules.
#
# Each module Makefile includes this file and passes $(KBUILD_OPTIONS) to
# "$(MAKE) -C $(KERNEL_SRC) M=$(M)". LineageOS kernel.mk builds the modules
# listed in TARGET_KERNEL_EXT_MODULES one by one, in order, as
#   make -C <module dir> M=<module dir relative to KERNEL_SRC> KERNEL_SRC=... O=...
# Since Linux 6.13 the objects (and Module.symvers) of such an external module
# are written to its own source directory.
#
# Nothing here is specific to a single module:
#  - include/vendor: Qualcomm vendor headers that are not part of ACK 6.18,
#    put in front of the kernel headers (this replaces the 5.15 msm kernel tree)
#  - configs/kalama_modules.conf: CONFIG_* macros of the 5.15 kalama config
#    that the vendor drivers still test with IS_ENABLED()
#  - every Module.symvers already produced by a module built earlier, so
#    cross-module symbols resolve without hardcoding paths
#
ifndef SM8550_MODULES_ROOT
SM8550_MODULES_ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))

TARGET_BOARD_PLATFORM ?= kalama
KALAMA_VENDOR_INC := $(SM8550_MODULES_ROOT)/include/vendor
KALAMA_MODULE_MACROS := $(strip $(shell sed -e 's/\#.*//' $(SM8550_MODULES_ROOT)/configs/kalama_modules.conf))

# Directory of the module being built (Makefile is run with make -C <dir>)
KALAMA_THIS_MODULE := $(abspath $(CURDIR))
KALAMA_EXTRA_SYMBOLS := $(filter-out $(KALAMA_THIS_MODULE)/%,\
	$(shell find $(SM8550_MODULES_ROOT) -name Module.symvers -size +0c 2>/dev/null | sort))

KBUILD_OPTIONS += NOSTDINC_FLAGS="-nostdinc -I$(KALAMA_VENDOR_INC) -I$(KALAMA_VENDOR_INC)/uapi"
KBUILD_OPTIONS += KCFLAGS="$(KALAMA_MODULE_MACROS) $(KALAMA_EXTRA_KCFLAGS)"
KBUILD_OPTIONS += KBUILD_EXTRA_SYMBOLS="$(KALAMA_EXTRA_SYMBOLS) $(KALAMA_LOCAL_EXTRA_SYMBOLS)"
KBUILD_OPTIONS += VENDOR_INC=$(KALAMA_VENDOR_INC)
KBUILD_OPTIONS += SM8550_MODULES_ROOT=$(SM8550_MODULES_ROOT)
KBUILD_OPTIONS += BOARD_PLATFORM=$(TARGET_BOARD_PLATFORM)
KBUILD_OPTIONS += CONFIG_ARCH_KALAMA=y

# Since 6.13, external module builds no longer know about vmlinux, so the
# usual "all: modules" (without a recipe) falling through to the "%:" rule
# ends up as "make M=... all" and fails. Give "all" an explicit empty recipe
# (Makefiles with their own "all" recipe override it). This also makes "all"
# the default goal of every Makefile including this file.
all:
	@:
endif
