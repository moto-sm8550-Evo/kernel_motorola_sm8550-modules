# kalama out-of-tree module settings (vendor headers, CONFIG_* macros, symvers)
include $(dir $(lastword $(MAKEFILE_LIST)))../../../../../../kalama_modules.mk

ifeq ($(KP_MODULE_ROOT),)
KP_MODULE_ROOT=$(KERNEL_SRC)/$(M)
endif

KBUILD_OPTIONS+=KBUILD_DTC_INCLUDE=$(KP_MODULE_ROOT)
# CONFIG_IPA3 was a kernel Kconfig symbol on msm-5.15; ACK 6.18 has none.
# Integrated modem (on-chip MPSS): no APQ MHI prime manager.
KBUILD_OPTIONS+=CONFIG_IPA3=m CONFIG_IPA3_MHI_PRIME_MANAGER=n

all: modules # dtbs

clean:
	$(MAKE) -C $(KERNEL_SRC) M=$(M) clean

%:
	$(MAKE) -C $(KERNEL_SRC) M=$(M) $@ $(KBUILD_OPTIONS)
