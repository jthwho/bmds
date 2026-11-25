# bmds_keyboard — the on-screen keyboard, /bin/keyboard (devplan/tablet.md §5): an ordinary GUI
# program, the input method the window manager starts (wm/input-method) when a text field takes
# the focus in touch mode with no keyboard attached. Nothing in the OS refers to it.
#
# WHOLE_ARCHIVE: nothing references it by symbol -- its program entry is found through the linker
# section (BMDS_PROGRAM).

include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/bmds.cmake)

idf_component_register(SRCS src/keyboardapp.cpp src/keyboardlayouts.cpp
                       PRIV_REQUIRES bmds_core bmds_gui bmds_input bmds_kernel bmds_ui
                       WHOLE_ARCHIVE)
bmds_target_options(${COMPONENT_LIB})
