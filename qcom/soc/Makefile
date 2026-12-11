# SPDX-License-Identifier: GPL-2.0-only
#
# Qualcomm kalama SoC/platform layer (the 5.15 msm kernel drivers, built out
# of tree against ACK 6.18). sound_usb_qcom and usb_gadget_function need the
# standalone dwc3/soc_usb bridges, so they are built in a second pass
# (qcom/soc/sound_usb_qcom and qcom/soc/usb_gadget_function entries).
include $(dir $(lastword $(MAKEFILE_LIST)))../../kalama_modules.mk

KBUILD_OPTIONS += KALAMA_DEFER_USB_CLIENTS=1

all: modules

modules_install:
	$(MAKE) INSTALL_MOD_STRIP=1 -C $(KERNEL_SRC) M=$(M) modules_install

clean:
	$(MAKE) -C $(KERNEL_SRC) M=$(M) clean

%:
	$(MAKE) -C $(KERNEL_SRC) M=$(M) $@ $(KBUILD_OPTIONS)
