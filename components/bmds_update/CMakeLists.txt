# bmds_update — update packages checked and applied (devplan/update.md): the engine both
# firmwares share, its boot stage, and the `update` command. Target-only.
#
# WHOLE_ARCHIVE: nothing references updatecommand.cpp by symbol -- its command is found through
# the linker section.

include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/bmds.cmake)

# The Wi-Fi coprocessor's firmware (devplan/update.md §22) is the main firmware's to write: the
# network but in recovery (a build property: requirements are expanded before Kconfig's values).
idf_build_get_property(bmds_recovery BMDS_RECOVERY)
if(bmds_recovery)
        set(BMDS_UPDATE_NET)
else()
        set(BMDS_UPDATE_NET bmds_net)
endif()

idf_component_register(SRCS src/update.cpp
                            src/updatecommand.cpp
                       INCLUDE_DIRS include
                       REQUIRES bmds_core bmds_kernel
                       PRIV_REQUIRES app_update bmds_board ${BMDS_UPDATE_NET} bmds_console bmds_fs bmds_input bmds_io bmds_shell bmds_storage bmds_sysconf esp_driver_gpio esp_hw_support esp_partition spi_flash
                       WHOLE_ARCHIVE)
bmds_target_options(${COMPONENT_LIB})
if(NOT bmds_recovery)
        target_compile_definitions(${COMPONENT_LIB} PRIVATE BMDS_UPDATE_NETWORK=1)
endif()
