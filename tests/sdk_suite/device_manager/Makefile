CASE_NAME := device_manager
CASE_SRCS = root_thread.c $(SDK)/lib/libulmk_comp_ulmk_device_manager_$(TAG).a
EXTRA_CFLAGS = -I$(SDK)/include/component/ulmk_device_manager \
	-I$(firstword \
		$(wildcard $(WS)/../ulmk_apps/ulmk_device_classes/include) \
		$(wildcard /ulmk_apps/ulmk_device_classes/include) \
		$(WS)/tests/device_manager_common/include)
SENTINELS := "device_manager: PASS"
FAIL_SENTINEL := "device_manager: FAIL"
QEMU_TIMEOUT := 40

include ../sdk_case.mk

# Rebuild a cached SDK when the packaged component changes.
DM := $(WS)/components/ulmk_device_manager
SDK_MAP_INPUTS += $(DM)/CMakeLists.txt $(wildcard $(DM)/src/* $(DM)/include/*)
