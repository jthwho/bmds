# The board a build is for (docs/boards/README.md): BMDS_BOARD names its directory under
# components/bmds_board/boards/, whose sdkconfig.defaults is layered between the repository's and
# a project's own. Included by the main and the recovery project, before project().
#
# Configure another board in its own build folder:
#   idf.py -B build-tab5 -DBMDS_BOARD=m5stack_tab5 build
# Its sdkconfig then lives in that folder, so `build/`'s (the top-level sdkconfig) is left alone.
# A build given SDKCONFIG_DEFAULTS itself (tools/release) names its board's file there.

set(BMDS_BOARD "olimex_esp32p4_pc" CACHE STRING "The board BMDS is built for (components/bmds_board/boards/)")

# Sets SDKCONFIG_DEFAULTS to REPOSITORY's sdkconfig.defaults, the board's, then EXTRA (a project's
# own, or ""), unless the build was given it; and SDKCONFIG to the build folder's for a board
# other than the default.
macro(bmds_board_defaults REPOSITORY EXTRA)
        set(bmds_board_dir "${REPOSITORY}/components/bmds_board/boards/${BMDS_BOARD}")
        if(NOT EXISTS "${bmds_board_dir}/sdkconfig.defaults")
                message(FATAL_ERROR "BMDS_BOARD=${BMDS_BOARD}: no ${bmds_board_dir}/sdkconfig.defaults")
        endif()
        if(NOT DEFINED SDKCONFIG_DEFAULTS)
                set(SDKCONFIG_DEFAULTS "${REPOSITORY}/sdkconfig.defaults;${bmds_board_dir}/sdkconfig.defaults")
                if(NOT "${EXTRA}" STREQUAL "")
                        list(APPEND SDKCONFIG_DEFAULTS "${EXTRA}")
                endif()
                set(bmds_board_checked ON)
        else()
                set(bmds_board_checked OFF)
        endif()
        if(NOT DEFINED SDKCONFIG AND NOT BMDS_BOARD STREQUAL "olimex_esp32p4_pc")
                set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig")
        endif()
endmacro()

# After project(): the configuration must be the board's. An sdkconfig made for another board keeps
# its own choice (defaults apply only to a new sdkconfig), which would build the wrong board.
macro(bmds_board_check)
        if(bmds_board_checked AND NOT CONFIG_BMDS_BOARD_DIR STREQUAL BMDS_BOARD)
                message(FATAL_ERROR "This build's sdkconfig is for ${CONFIG_BMDS_BOARD_DIR}, not BMDS_BOARD="
                                    "${BMDS_BOARD}: configure that board in its own build folder (cmake/board.cmake)")
        endif()
endmacro()
