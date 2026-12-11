# kalama out-of-tree module settings (vendor headers, CONFIG_* macros, symvers)
include $(dir $(lastword $(MAKEFILE_LIST)))../../../kalama_modules.mk

M=$(CURDIR)
AUDIO_ROOT=$(KERNEL_SRC)/$(M)

KBUILD_OPTIONS += AUDIO_ROOT=$(AUDIO_ROOT)
KBUILD_OPTIONS += MODNAME=audio_dlkm
KBUILD_OPTIONS += BOARD_PLATFORM=$(TARGET_BOARD_PLATFORM)
# Motorola ships aw882xx_dlkm.ko on every kalama device (sm8550-common
# modules.load). With the 5.15 kernel it was enabled via config/crowauto.conf
# (the kernel config had CONFIG_ARCH_CROW=y); enable only that driver here.
KBUILD_OPTIONS += CONFIG_SND_SOC_AW882XX=m

all: modules

clean:
	$(MAKE) -C $(KERNEL_SRC) M=$(M) clean

%:
	$(MAKE) -C $(KERNEL_SRC) M=$(M) $@ $(KBUILD_OPTIONS)

