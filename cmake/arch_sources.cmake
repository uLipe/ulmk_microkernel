# cmake/arch_sources.cmake — arch-specific source lists (included after
# config.cmake: the memory-protection backend follows ULMK_CONFIG_MMU).

set(ULMK_ARCH_PAGE_ALIGN 0)

if(ULMK_ARCH STREQUAL "tricore")
	set(ULMK_ARCH_KERNEL_SOURCES
		${ULMK_ARCH_DIR}/arch.c
		${ULMK_ARCH_DIR}/smp.c
		${ULMK_ARCH_DIR}/ctx_switch.S)
	set(ULMK_ARCH_EXE_SOURCES
		${ULMK_ARCH_DIR}/startup.S
		${ULMK_ARCH_DIR}/secondary.S
		${ULMK_ARCH_DIR}/vectors.S)
	# An archive may satisfy startup's reference with the first matching
	# member. Never ship the stub alongside the board implementation.
	if(NOT ULMK_BOARD_HAS_EARLY_WDT)
		list(APPEND ULMK_ARCH_EXE_SOURCES "${ULMK_ARCH_DIR}/board_wdt_early_stub.S")
	endif()
elseif(ULMK_ARCH STREQUAL "riscv")
	if("${ULMK_CONFIG_MMU}" STREQUAL "1")
		set(_ulmk_riscv_prot ${ULMK_ARCH_DIR}/mmu_sv32.c)
		set(ULMK_ARCH_PAGE_ALIGN 4096)
	else()
		set(_ulmk_riscv_prot ${ULMK_ARCH_DIR}/mpu_pmp.c)
	endif()
	set(ULMK_ARCH_KERNEL_SOURCES
		${ULMK_ARCH_DIR}/arch.c
		${_ulmk_riscv_prot}
		${ULMK_ARCH_DIR}/smp.c
		${ULMK_ARCH_DIR}/irq.c
		${ULMK_ARCH_DIR}/irq_clint.c
		${ULMK_ARCH_DIR}/irq_clic.c
		${ULMK_ARCH_DIR}/irq_plic.c
		${ULMK_ARCH_DIR}/ctx_switch.S
		${ULMK_ARCH_DIR}/trap.S
		${ULMK_ARCH_DIR}/clic_mtvt.S)
	set(ULMK_ARCH_EXE_SOURCES
		${ULMK_ARCH_DIR}/startup.S)
elseif(ULMK_ARCH STREQUAL "arm")
	set(ULMK_ARCH_KERNEL_SOURCES
		${ULMK_ARCH_DIR}/arch.c
		${ULMK_ARCH_DIR}/cache.c
		${ULMK_ARCH_DIR}/irq.c
		${ULMK_ARCH_DIR}/mpu_v7m.c
		${ULMK_ARCH_DIR}/mpu_v8m.c
		${ULMK_ARCH_DIR}/ctx_switch.S
		${ULMK_ARCH_DIR}/trap.S)
	set(ULMK_ARCH_EXE_SOURCES
		${ULMK_ARCH_DIR}/startup.S
		${ULMK_ARCH_DIR}/vectors.S)
else()
	message(FATAL_ERROR "Unsupported ULMK_ARCH=${ULMK_ARCH}")
endif()
