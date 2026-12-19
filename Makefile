# SPDX-License-Identifier: GPL-2.0
#
# Staged OOT build wrapper for MediaTek vendor kernel modules 6.12 (X6837 / MT6789).
# Resolves DEVICE_MODULES_PATH, TOP, and KBUILD_EXTRA_SYMBOLS without hardcoding
# vendor/mediatek/kernel_modules inside a full MediaTek AOSP checkout.
#
# Required variables:
#   KERNEL_SRC          - Linux 6.12 GKI source tree (with generated headers or O=)
#   KERNEL_OUT          - Kbuild output dir for GKI (defaults to KERNEL_SRC)
#   DEVICE_MODULES_PATH - Path to android_kernel_devices_modules-6.12
#   DM_SYMVERS          - Path to devices_modules Module.symvers
# Optional:
#   VM_ROOT             - Path to this repo (defaults to $(CURDIR))
#   OUT_DIR             - Build/staging root for .ko artifacts (defaults to $(VM_ROOT)/out)
#   KBUILD_ARGS         - Extra make args (e.g. ARCH=arm64 LLVM=1 CC=clang ...)

VM_ROOT ?= $(abspath $(CURDIR))
KERNEL_OUT ?= $(KERNEL_SRC)
DM_SYMVERS ?= $(DEVICE_MODULES_PATH)/Module.symvers
WMT_SYMVERS := $(VM_ROOT)/connectivity/common/Module.symvers
OUT_DIR ?= $(VM_ROOT)/out

# Subdir Makefiles (wlan/adaptor, bt/mt66xx/wmt, fmradio) expect $(TOP)/vendor/mediatek/kernel_modules.
# build_vendor_modules.sh sets up a symlink staging dir or overrides TOP explicitly.
TOP ?= $(VM_ROOT)/..

.PHONY: all wmt wlan_adaptor wlan_gen4m bt fmradio gps_stp gps_pwr gpu clean

all: wmt wlan_adaptor wlan_gen4m bt fmradio gps_stp gps_pwr gpu

wmt:
	$(MAKE) -C $(KERNEL_SRC) O=$(KERNEL_OUT) M=$(VM_ROOT)/connectivity/common \
		DEVICE_MODULES_PATH=$(DEVICE_MODULES_PATH) \
		KBUILD_EXTRA_SYMBOLS="$(DM_SYMVERS)" $(KBUILD_ARGS) modules

wlan_adaptor: wmt
	$(MAKE) -C $(KERNEL_SRC) O=$(KERNEL_OUT) M=$(VM_ROOT)/connectivity/wlan/adaptor/build/connac1x \
		TOP=$(TOP) DEVICE_MODULES_PATH=$(DEVICE_MODULES_PATH) \
		CONNAC_VER=1_0 MODULE_NAME=wmt_chrdev_wifi \
		KBUILD_EXTRA_SYMBOLS="$(DM_SYMVERS) $(WMT_SYMVERS)" $(KBUILD_ARGS) modules

wlan_gen4m: wlan_adaptor
	$(MAKE) -C $(KERNEL_SRC) O=$(KERNEL_OUT) M=$(VM_ROOT)/connectivity/wlan/core/gen4m \
		TOP=$(TOP) DEVICE_MODULES_PATH=$(DEVICE_MODULES_PATH) \
		SEGMENT=SP CONNAC_VER=1_0 MODULE_NAME=wlan_drv_gen4m_6789 \
		KBUILD_EXTRA_SYMBOLS="$(DM_SYMVERS) $(WMT_SYMVERS) $(VM_ROOT)/connectivity/wlan/adaptor/build/connac1x/Module.symvers" \
		$(KBUILD_ARGS) modules

bt: wmt
	$(MAKE) -C $(KERNEL_SRC) O=$(KERNEL_OUT) M=$(VM_ROOT)/connectivity/bt/mt66xx/wmt \
		TOP=$(TOP) DEVICE_MODULES_PATH=$(DEVICE_MODULES_PATH) \
		BT_PLATFORM=connac1x \
		KBUILD_EXTRA_SYMBOLS="$(DM_SYMVERS) $(WMT_SYMVERS)" $(KBUILD_ARGS) modules

fmradio: wmt
	$(MAKE) -C $(KERNEL_SRC) O=$(KERNEL_OUT) M=$(VM_ROOT)/connectivity/fmradio/Build/mt6631_6635 \
		TOP=$(TOP) DEVICE_MODULES_PATH=$(DEVICE_MODULES_PATH) \
		CFG_FM_PLAT=mt6631_6635 CFG_BUILD_CONNAC2=false \
		KBUILD_EXTRA_SYMBOLS="$(DM_SYMVERS) $(WMT_SYMVERS)" $(KBUILD_ARGS) modules

gps_stp: wmt
	$(MAKE) -C $(KERNEL_SRC) O=$(KERNEL_OUT) M=$(VM_ROOT)/connectivity/gps/gps_stp \
		DEVICE_MODULES_PATH=$(DEVICE_MODULES_PATH) \
		KBUILD_EXTRA_SYMBOLS="$(DM_SYMVERS) $(WMT_SYMVERS)" $(KBUILD_ARGS) modules

gps_pwr: wmt
	$(MAKE) -C $(KERNEL_SRC) O=$(KERNEL_OUT) M=$(VM_ROOT)/connectivity/gps/gps_pwr \
		DEVICE_MODULES_PATH=$(DEVICE_MODULES_PATH) \
		KBUILD_EXTRA_SYMBOLS="$(DM_SYMVERS)" $(KBUILD_ARGS) modules

gpu:
	$(MAKE) -C $(KERNEL_SRC) O=$(KERNEL_OUT) M=$(VM_ROOT)/gpu/mt6789 \
		DEVICE_MODULES_PATH=$(DEVICE_MODULES_PATH) \
		KBUILD_EXTRA_SYMBOLS="$(DM_SYMVERS)" $(KBUILD_ARGS) modules

clean:
	for d in connectivity/common connectivity/wlan/adaptor/build/connac1x \
	         connectivity/wlan/core/gen4m connectivity/bt/mt66xx/wmt \
	         connectivity/fmradio/Build/mt6631_6635 connectivity/gps/gps_stp \
	         connectivity/gps/gps_pwr gpu/mt6789; do \
		[ -d "$(VM_ROOT)/$$d" ] && $(MAKE) -C $(KERNEL_SRC) O=$(KERNEL_OUT) M=$(VM_ROOT)/$$d $(KBUILD_ARGS) clean || true; \
	done
