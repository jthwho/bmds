# bmds_power — the board's power (devplan/power.md): its battery read through its gauge, the
# charger's settings, the `power` command. Its pure part (the charge curve) is also built for the
# host tests.
#
# WHOLE_ARCHIVE: the command is found through its linker section.

set(BMDS_POWER_PURE_SRCS src/powercurve.cpp)

include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/bmds.cmake)

if(COMMAND idf_component_register)
        idf_component_register(SRCS ${BMDS_POWER_PURE_SRCS}
                                    src/power.cpp
                                    src/idle.cpp
                                    src/powercommand.cpp
                               INCLUDE_DIRS include
                               REQUIRES bmds_core bmds_kernel
                               PRIV_REQUIRES bmds_board bmds_console bmds_drivers bmds_fs bmds_input bmds_shell bmds_sysconf bmds_net bmds_update esp_hal_usb freertos
                               WHOLE_ARCHIVE)
        bmds_target_options(${COMPONENT_LIB})
else()
        add_library(bmds_power STATIC ${BMDS_POWER_PURE_SRCS})
        target_include_directories(bmds_power PUBLIC include)
        target_link_libraries(bmds_power PUBLIC bmds_core bmds_kernel)
        bmds_target_options(bmds_power)
endif()
