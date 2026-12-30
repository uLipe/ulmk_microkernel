CC      := cc
TARGET  := device_manager_unit_test
STUBINC := include
DRIVERS ?= $(abspath ../../../ulmk_userspace_drivers)
DM      := $(DRIVERS)/manager
FIXTURES := ../device_manager_common/include

CFLAGS := \
	-std=c99 \
	-Wall -Wextra \
	-Wno-unused-parameter \
	-I$(STUBINC) \
	-I$(DRIVERS)/include \
	-I$(DM) \
	-I$(FIXTURES) \
	-g -O0

SRCS := \
	device_manager_unit_test.c \
	protocol_dummy.c \
	$(DM)/client.c \
	$(DM)/serve.c \
	$(DM)/registry.c

.PHONY: all run clean gen_config

all: $(TARGET)

gen_config:
	@true

$(TARGET): $(SRCS) $(DM)/device_internal.h $(DRIVERS)/include/ulmk_device.h \
		$(STUBINC)/ulmk/microkernel.h protocol_dummy.h \
		$(FIXTURES)/ulmk_device_display.h $(FIXTURES)/ulmk_device_input.h
	$(CC) $(CFLAGS) $(SRCS) -o $@

run: $(TARGET)
	@echo "--- running device_manager unit tests ---"
	@$(abspath $(TARGET)) || { echo "DEVICE_MANAGER UNIT TEST: FAIL"; exit 1; }

clean:
	rm -f $(TARGET)
