# A board can opt in without making dtc a prerequisite for legacy targets.
set(ULMK_CONFIG_BOARD_RESOURCES 0)
if(EXISTS "${ULMK_CHIP_DIR}/dts/board.dts")
    set(ULMK_CONFIG_BOARD_RESOURCES 1)
    set(_dts_dir "${ULMK_CHIP_DIR}/dts")
    set(_gen "${CMAKE_BINARY_DIR}/generated")
    set(_generator "${CMAKE_SOURCE_DIR}/tools/gen_resources.py")
    file(GLOB_RECURSE _inputs CONFIGURE_DEPENDS
        "${_dts_dir}/*.dts" "${_dts_dir}/*.dtsi")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        ${_inputs} ${ULMK_DTS_DEPENDS} "${_generator}")
    execute_process(
        COMMAND "${ULMK_PYTHON}" -B "${_generator}"
            "${_dts_dir}/board.dts" "${_gen}"
        COMMAND_ERROR_IS_FATAL ANY)
    # Board rodata is part of user text, visible to the root thread.
    list(APPEND _ULMK_BOARD_SRCS "${_gen}/resources.c")
    set(ULMK_RESOURCE_LD "${_gen}/resources.ld")
endif()
