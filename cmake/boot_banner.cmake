# SPDX-License-Identifier: MIT
# Only identify this checkout, never a parent repository of a source archive.
set(revision "")
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/../.git")
	execute_process(
		COMMAND git describe --always --abbrev=8 --dirty "--exclude=*"
		WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}/.."
		OUTPUT_VARIABLE hash OUTPUT_STRIP_TRAILING_WHITESPACE
		RESULT_VARIABLE rc ERROR_QUIET)
	if("${rc}" STREQUAL "0" AND "${hash}" MATCHES "^[0-9a-f]+(-dirty)?$")
		set(revision " (${hash})")
	endif()
endif()

set(protection "MPU")
if("${ARCH}" STREQUAL "riscv")
	set(ARCH "RISC-V")
	set(protection "PMP")
elseif("${ARCH}" STREQUAL "tricore")
	set(ARCH "TriCore")
elseif("${ARCH}" STREQUAL "arm")
	set(ARCH "Arm")
endif()
if("${CPU}" STREQUAL "")
	set(CPU "unspecified")
endif()
foreach(field IN ITEMS ARCH CPU BOARD)
	string(REGEX REPLACE "[^a-zA-Z0-9_.+ -]" "_" ${field} "${${field}}")
endforeach()

configure_file("${CMAKE_CURRENT_LIST_DIR}/boot_banner.h.in" "${OUT}" @ONLY)
