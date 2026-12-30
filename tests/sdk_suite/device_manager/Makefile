CASE_NAME := device_manager
# The shared SDK stays driver-free. Only this consumer links the custom protocol.
DRIVERS ?= $(abspath ../../../../ulmk_userspace_drivers)
DM := $(DRIVERS)/manager
CASE_SRCS := root_thread.c $(DM)/client.c $(DM)/registry.c $(DM)/serve.c
EXTRA_CFLAGS := -I$(DRIVERS)/include -I../../device_manager_common/include
SENTINELS := "device_manager: PASS"
FAIL_SENTINEL := "device_manager: FAIL"
QEMU_TIMEOUT := 40

include ../sdk_case.mk
