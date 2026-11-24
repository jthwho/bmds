# bmds_input — USB host, keyboards and mice (devplan/input.md), gamepads (devplan/controls.md),
# USB MIDI devices (devplan/audio.md §21), the board as a USB device (devplan/audio.md §23).
#
# The pure parts (key events, the keymap and report decoder, keys as
# terminal bytes, HID descriptors, pads' layouts and mappings, actions; ProgramControls on the
# kernel's host build) are also built as a plain CMake library for the host tests
# (tests/host).
#
# WHOLE_ARCHIVE: nothing references usbcommand.cpp or padcommand.cpp by symbol -- their
# commands are found through the linker section.

set(BMDS_INPUT_PURE_SRCS
        src/chord.cpp
        src/controls.cpp
        src/hiddescriptor.cpp
        src/keyboarddecoder.cpp
        src/mouselayout.cpp
        src/padlayout.cpp
        src/padmapping.cpp
        src/programcontrols.cpp
        src/terminalkeys.cpp)

include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/bmds.cmake)

if(COMMAND idf_component_register)
        # USB MIDI, and bmds_midi with it, but in the recovery firmware (devplan/update.md §4): it has
        # no MIDI, and so not the network, which bmds_midi brings (RTP-MIDI). A build property, not
        # CONFIG_BMDS_RECOVERY: requirements are expanded before Kconfig's values are known.
        idf_build_get_property(bmds_recovery BMDS_RECOVERY)
        if(bmds_recovery)
                set(BMDS_INPUT_MIDI_SRCS src/usbnomidi.cpp)
                set(BMDS_INPUT_MIDI)
        else()
                set(BMDS_INPUT_MIDI_SRCS src/usbdevicemidi.cpp src/usbmidi.cpp)
                set(BMDS_INPUT_MIDI bmds_midi)
        endif()
        idf_component_register(SRCS ${BMDS_INPUT_PURE_SRCS}
                                    src/input.cpp
                                    src/m5tab5keyboard.cpp
                                    src/paneltouch.cpp
                                    src/padcommand.cpp
                                    src/pads.cpp
                                    src/usbcommand.cpp
                                    src/usbdevice.cpp
                                    src/usbhost.cpp
                                    ${BMDS_INPUT_MIDI_SRCS}
                               INCLUDE_DIRS include
                               REQUIRES bmds_core bmds_kernel
                               PRIV_REQUIRES bmds_board bmds_drivers bmds_console bmds_fs bmds_io ${BMDS_INPUT_MIDI} bmds_sysconf bmds_shell bmds_tinyusb esp_driver_gpio esp_hw_support esp_system soc
                               WHOLE_ARCHIVE)
        bmds_target_options(${COMPONENT_LIB})
else()
        add_library(bmds_input STATIC ${BMDS_INPUT_PURE_SRCS})
        target_include_directories(bmds_input PUBLIC include)
        target_link_libraries(bmds_input PUBLIC bmds_core bmds_kernel)
        bmds_target_options(bmds_input)
endif()
