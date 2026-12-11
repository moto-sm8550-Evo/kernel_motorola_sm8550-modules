# kalama out-of-tree module settings (vendor headers, CONFIG_* macros, symvers)
include $(dir $(lastword $(MAKEFILE_LIST)))../../../kalama_modules.mk

# lastword $(MAKEFILE_LIST) is kalama_modules.mk here: use the module dir
ifeq ($(KGSL_MODULE_ROOT),)
KGSL_MODULE_ROOT = $(CURDIR)
endif

KBUILD_OPTIONS += KGSL_PATH=$(KGSL_MODULE_ROOT)
KBUILD_OPTIONS += MODNAME=msm_kgsl
KBUILD_OPTIONS += BOARD_PLATFORM=$(TARGET_BOARD_PLATFORM)
# Not set by the 6.18 GKI kernel config: the Kbuild only defaults
# CONFIG_QCOM_KGSL outside of an Android tree, and arm-smmu is a vendor
# module (kgsl_iommu.o is built only with CONFIG_ARM_SMMU).
KBUILD_OPTIONS += CONFIG_QCOM_KGSL=m
KBUILD_OPTIONS += CONFIG_ARM_SMMU=y

all: modules

modules_install:
	$(MAKE) INSTALL_MOD_STRIP=1 -C $(KERNEL_SRC) M=$(M) modules_install

clean:
	$(MAKE) -C $(KERNEL_SRC) M=$(M) clean

%:
	$(MAKE) -C $(KERNEL_SRC) M=$(M) $@ $(KBUILD_OPTIONS)
