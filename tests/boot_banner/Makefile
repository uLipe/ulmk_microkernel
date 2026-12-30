# SPDX-License-Identifier: MIT
ROOT := $(abspath ../..)
include ../arch/riscv.mk

CONFIGURE := cmake -S $(ROOT) -B build -GNinja \
	-DCMAKE_TOOLCHAIN_FILE=$(ROOT)/cmake/toolchain-riscv-gcc.cmake \
	-DULMK_CHIP_DIR=$(ROOT)/boards/qemu_riscv_virt \
	-DULMK_COMP_hello_world_ENABLED=ON
BOOT := timeout 10 $(QEMU) -machine $(MACHINE) $(QEMU_EXTRA) -nographic -kernel build/ulmk
VERSION := ulmk Microkernel v[0-9]+\.[0-9]+\.[0-9]+( \([0-9a-f]+(-dirty)?\))?

.PHONY: all gen_config run clean
all: gen_config
	cmake --build build

# Restore defaults even after an incremental run of the last variant.
gen_config:
	$(CONFIGURE) -UULMK_CONFIG_BOOT_BANNER -UULMK_CONFIG_DEBUG_PRINTK \
		-UULMK_CONFIG_ENABLE_SMP -UULMK_CONFIG_MMU

run: all
	$(BOOT) > build/full.log
	test "$$(grep -c '^ulmk Microkernel v' build/full.log)" = 1
	grep -Ex '$(VERSION)' build/full.log
	grep -Fx '       _           _' build/full.log
	grep -Fx 'Architecture      : RISC-V' build/full.log
	grep -Fx 'CPU               : rv32imac' build/full.log
	grep -Fx 'Board             : qemu_riscv_virt' build/full.log
	grep -Fx 'Execution         : UP' build/full.log
	grep -Fx 'Memory protection : PMP' build/full.log
	grep -Fx 'System tick       : 1000 Hz' build/full.log
	grep -Fx 'Scheduler         : Bitmap RT' build/full.log
	$(CONFIGURE) -DULMK_CONFIG_ENABLE_SMP=1 -DULMK_CONFIG_MMU=1
	cmake --build build
	$(BOOT) -smp 2 > build/smp.log
	test "$$(grep -c '^ulmk Microkernel v' build/smp.log)" = 1
	grep -Fx 'Execution         : SMP (2 CPUs)' build/smp.log
	grep -Fx 'Memory protection : Sv32 MMU' build/smp.log
	$(CONFIGURE) -DULMK_CONFIG_ENABLE_SMP=0 -DULMK_CONFIG_MMU=0 -DULMK_CONFIG_BOOT_BANNER=1
	cmake --build build
	$(BOOT) > build/compact.log
	grep -Ex '$(VERSION) \| RISC-V rv32imac \| qemu_riscv_virt \| UP' build/compact.log
	! grep -F 'Architecture' build/compact.log
	$(CONFIGURE) -DULMK_CONFIG_BOOT_BANNER=0
	cmake --build build
	$(BOOT) > build/off.log
	grep -Fx 'ulmk: kernel entry' build/off.log
	! grep -aF 'ulmk Microkernel v' build/ulmk
	$(CONFIGURE) -UULMK_CONFIG_BOOT_BANNER -DULMK_CONFIG_DEBUG_PRINTK=0
	cmake --build build
	$(BOOT) > build/quiet.log
	test "$$(grep -c '^ulmk Microkernel v' build/quiet.log)" = 1
	grep -Fx 'Architecture      : RISC-V' build/quiet.log
	awk '/^ulmk Microkernel v/ { banner = 1 } /hello from userspace/ { exit !banner }' build/quiet.log
	! grep -F 'ulmk: kernel entry' build/quiet.log
	grep -F 'hello from userspace' build/quiet.log
	$(CONFIGURE) -DULMK_CONFIG_BOOT_BANNER=1
	cmake --build build
	$(BOOT) > build/quiet-compact.log
	grep -Ex '$(VERSION) \| RISC-V rv32imac \| qemu_riscv_virt \| UP' build/quiet-compact.log
	! grep -F 'Architecture' build/quiet-compact.log
	$(CONFIGURE) -DULMK_CONFIG_BOOT_BANNER=0
	cmake --build build
	$(BOOT) > build/quiet-off.log
	! grep -aF 'ulmk Microkernel v' build/ulmk
	! grep -F 'ulmk: kernel entry' build/quiet-off.log
	grep -F 'hello from userspace' build/quiet-off.log
	! $(CONFIGURE) -DULMK_CONFIG_BOOT_BANNER=3 > build/invalid.log 2>&1
	grep -F 'ULMK_CONFIG_BOOT_BANNER=3 out of range' build/invalid.log
	@echo "boot_banner: PASS"

clean:
	rm -rf build
