# bmds_storage — the SD card driver and the storage service (card detect,
# hot-plug), the `sd` command, /tmp, /flash on the flash, and /cfg (devplan/cfg.md). Target-only.
#
# The default files are the repository's flash/ directory (cfg/ for /cfg, the rest for
# /flash), embedded by tools/embedfiles.py (devplan/gui.md G14). /rom's image is built from
# rom/ by tools/mkrom.py and written to the partition "rom" by idf.py flash (devplan/rom.md).
#
# WHOLE_ARCHIVE: nothing references sdcommand.cpp or the benchmarks by symbol -- they are
# found through the linker sections -- so without it the linker would never
# pull that object out of the archive.

include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/bmds.cmake)

idf_component_register(SRCS src/benchfs.cpp
                            src/benchsd.cpp
                            src/cfg.cpp
                            src/flashdisk.cpp
                            src/flashpartition.cpp
                            src/romcommand.cpp
                            src/romdisk.cpp
                            src/sdcard.cpp
                            src/sdcommand.cpp
                            src/sdhostpatch.cpp
                            src/storage.cpp
                            src/tmpfs.cpp
                       INCLUDE_DIRS include
                       REQUIRES bmds_core bmds_kernel bmds_fs
                       PRIV_REQUIRES app_update bmds_bench bmds_board bmds_drivers bmds_io bmds_shell bmds_sysconf esp_driver_gpio esp_driver_sdmmc esp_hw_support esp_system
                                     esp_mm esp_partition esp_pm sdmmc
                       WHOLE_ARCHIVE)
bmds_target_options(${COMPONENT_LIB})
# ESP-IDF's SD host made cheaper per command (src/sdhostpatch.h, devplan/storage.md §17).
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=sdmmc_wait_for_idle"
                                                 "-Wl,--wrap=sd_host_create_sdmmc_controller"
                                                 "-Wl,--wrap=sd_host_slot_set_card_clk"
                                                 "-Wl,--wrap=sd_host_slot_get_real_freq"
                                                 "-Wl,--wrap=sd_host_slot_set_bus_width"
                                                 "-Wl,--wrap=sd_host_slot_set_bus_sampling_mode"
                                                 "-Wl,--wrap=sd_host_set_delay_phase"
                                                 "-Wl,--wrap=sd_host_set_delay_line")

set(BMDS_FLASH_DIR ${CMAKE_CURRENT_LIST_DIR}/../../flash)
set(BMDS_FLASH_SRC ${CMAKE_CURRENT_BINARY_DIR}/flashdefaults.cpp)
set(BMDS_EMBED ${CMAKE_CURRENT_LIST_DIR}/../../tools/embedfiles.py)
file(GLOB_RECURSE BMDS_FLASH_FILES CONFIGURE_DEPENDS ${BMDS_FLASH_DIR}/*)
idf_build_get_property(BMDS_STORAGE_PYTHON PYTHON)
add_custom_command(OUTPUT ${BMDS_FLASH_SRC}
                   COMMAND ${BMDS_STORAGE_PYTHON} ${BMDS_EMBED} ${BMDS_FLASH_DIR} ${BMDS_FLASH_SRC}
                           flashdefaults.h FlashDefaults
                   DEPENDS ${BMDS_EMBED} ${BMDS_FLASH_FILES}
                   VERBATIM)
target_sources(${COMPONENT_LIB} PRIVATE ${BMDS_FLASH_SRC})
target_include_directories(${COMPONENT_LIB} PRIVATE src)

# The ROM (devplan/rom.md §3c): the bmds icon theme made from rom/icons.list, the time zone
# database from thirdparty/tzdata (with the host's zic: without it, the ROM has none, and says so
# here), then the image (and rom/files/, when there is such a tree), refused if it outgrows its
# partition; idf.py flash writes it. Its system files become romfiles.h (the manifest), which
# RomDisk compares with what it finds (rom.md §12f). The recovery firmware (devplan/update.md §4)
# builds no ROM: it may be what is repaired, so its manifest is empty.
if(CONFIG_BMDS_RECOVERY AND NOT BOOTLOADER_BUILD)
        set(BMDS_ROM_MANIFEST ${CMAKE_CURRENT_BINARY_DIR}/romfiles.h)
        file(WRITE ${BMDS_ROM_MANIFEST}.new "// Recovery: no ROM built with it (components/bmds_storage).\n"
                                            "#pragma once\n#include <cstddef>\n#include <bmds/rommanifest.h>\n\n"
                                            "namespace {\n\n        constexpr size_t RomManifestCount = 0;\n\n"
                                            "        constexpr bmds::RomManifestEntry RomManifestFiles[] = {{\"\", 0, 0, {}}};"
                                            "\n\n} // namespace\n")
        configure_file(${BMDS_ROM_MANIFEST}.new ${BMDS_ROM_MANIFEST} COPYONLY)
        target_include_directories(${COMPONENT_LIB} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
elseif(NOT BOOTLOADER_BUILD)
        set(BMDS_ROM_DIR ${CMAKE_CURRENT_LIST_DIR}/../../rom)
        set(BMDS_MKROM ${CMAKE_CURRENT_LIST_DIR}/../../tools/mkrom.py)
        set(BMDS_ROM_OUT ${CMAKE_BINARY_DIR}/rom)
        set(BMDS_ROM_BIN ${BMDS_ROM_OUT}/rom.bin)
        set(BMDS_ROM_MANIFEST ${CMAKE_CURRENT_BINARY_DIR}/romfiles.h)
        partition_table_get_partition_info(BMDS_ROM_PARTITION_BYTES "--partition-name rom" "size")
        set(BMDS_ROM_TREE)
        set(BMDS_ROM_TREE_FILES)
        if(EXISTS ${BMDS_ROM_DIR}/files)
                set(BMDS_ROM_TREE --dir =${BMDS_ROM_DIR}/files)
                file(GLOB_RECURSE BMDS_ROM_TREE_FILES CONFIGURE_DEPENDS ${BMDS_ROM_DIR}/files/*)
        endif()
        # One pack a size (tools/mkrom.py): an update rewrites a file of at most 1.6 MB, not the theme whole.
        set(BMDS_ROM_ICON_PACKS ${BMDS_ROM_OUT}/bmds-16.icons ${BMDS_ROM_OUT}/bmds-24.icons
                                ${BMDS_ROM_OUT}/bmds-32.icons ${BMDS_ROM_OUT}/bmds-48.icons)
        set(BMDS_ROM_ICON_FILES)
        foreach(side 16 24 32 48)
                list(APPEND BMDS_ROM_ICON_FILES --file share/icons/bmds-${side}.icons=${BMDS_ROM_OUT}/bmds-${side}.icons)
        endforeach()
        add_custom_command(OUTPUT ${BMDS_ROM_ICON_PACKS} ${BMDS_ROM_OUT}/bmds.LICENSES
                           COMMAND ${BMDS_STORAGE_PYTHON} ${BMDS_MKROM} icons ${BMDS_ROM_DIR}/icons.list
                                   ${CMAKE_CURRENT_LIST_DIR}/../.. ${BMDS_ROM_OUT}/bmds
                                   ${BMDS_ROM_OUT}/bmds.LICENSES
                           DEPENDS ${BMDS_MKROM} ${BMDS_ROM_DIR}/icons.list
                           VERBATIM)
        find_program(BMDS_ZIC zic PATHS /usr/sbin /sbin)
        set(BMDS_ROM_ZONES)
        set(BMDS_ROM_ZONES_FILE)
        if(BMDS_ZIC)
                set(BMDS_ROM_ZONES_FILE ${BMDS_ROM_OUT}/zoneinfo.bin)
                set(BMDS_TZBUNDLE ${CMAKE_CURRENT_LIST_DIR}/../../tools/tzbundle)
                file(GLOB BMDS_TZDATA ${CMAKE_CURRENT_LIST_DIR}/../../thirdparty/tzdata/*)
                add_custom_command(OUTPUT ${BMDS_ROM_ZONES_FILE}
                                   COMMAND ${CMAKE_COMMAND} -E env ZIC=${BMDS_ZIC} ${BMDS_STORAGE_PYTHON}
                                           ${BMDS_TZBUNDLE} ${CMAKE_CURRENT_LIST_DIR}/../../thirdparty/tzdata
                                           ${BMDS_ROM_ZONES_FILE}
                                   DEPENDS ${BMDS_TZBUNDLE} ${BMDS_TZDATA}
                                   VERBATIM)
                set(BMDS_ROM_ZONES --file share/zoneinfo.bin=${BMDS_ROM_ZONES_FILE})
        else()
                message(STATUS "zic not found: the ROM has no time zone database (devplan/rom.md §3g)")
        endif()
        # The SSH programs (devplan/network.md §24, netfs.md): Dropbear, our sftp-server, sshfs and ssh-copy-id,
        # and tlsclient (network.md §35d), built by tools/bmds-dist into
        # this build directory (nested: no build wrapper, one job at a time; Dropbear's release is
        # fetched once into ~/.cache/bmds-dist) and put in /rom/bin.
        set(BMDS_ROOT_DIR ${CMAKE_CURRENT_LIST_DIR}/../..)
        # The ROM's time (its header's build time, which every entry shows) and its programs'
        # builds: the caller's SOURCE_DATE_EPOCH (tools/release), else the last commit's, so the
        # same sources make the same ROM, and the firmware that pins its hash is the same too
        # (devplan/debuginfo.md §13b). Taken when this is configured.
        if(DEFINED ENV{SOURCE_DATE_EPOCH})
                set(BMDS_SOURCE_DATE_EPOCH "$ENV{SOURCE_DATE_EPOCH}")
        else()
                execute_process(COMMAND git -C ${BMDS_ROOT_DIR} log -1 --format=%ct
                                OUTPUT_VARIABLE BMDS_SOURCE_DATE_EPOCH OUTPUT_STRIP_TRAILING_WHITESPACE
                                RESULT_VARIABLE BMDS_GIT_RESULT ERROR_QUIET)
                if(NOT BMDS_GIT_RESULT EQUAL 0 OR BMDS_SOURCE_DATE_EPOCH STREQUAL "")
                        message(FATAL_ERROR "No commit time for the ROM (git log -1): set SOURCE_DATE_EPOCH")
                endif()
        endif()
        set(BMDS_ROM_ENV ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BMDS_SOURCE_DATE_EPOCH})
        set(BMDS_ROM_DIST ${BMDS_ROM_OUT}/dist)
        set(BMDS_ROM_DROPBEAR ${BMDS_ROM_DIST}/stage/dropbear)
        set(BMDS_ROM_SFTP ${BMDS_ROM_DIST}/stage/sftp-server)
        set(BMDS_ROM_SSHFS ${BMDS_ROM_DIST}/stage/sshfs)
        set(BMDS_ROM_COPYID ${BMDS_ROM_DIST}/stage/ssh-copy-id)
        set(BMDS_ROM_TLSCLIENT ${BMDS_ROM_DIST}/stage/tlsclient)
        file(GLOB_RECURSE BMDS_ROM_DIST_SOURCES CONFIGURE_DEPENDS ${BMDS_ROOT_DIR}/dist/dropbear/*
             ${BMDS_ROOT_DIR}/dist/sftp-server/* ${BMDS_ROOT_DIR}/programs/sftp-server/*
             ${BMDS_ROOT_DIR}/dist/sshfs/* ${BMDS_ROOT_DIR}/programs/sshfs/*
             ${BMDS_ROOT_DIR}/dist/ssh-copy-id/* ${BMDS_ROOT_DIR}/programs/ssh-copy-id/*
             ${BMDS_ROOT_DIR}/dist/tlsclient/* ${BMDS_ROOT_DIR}/sdk/examples/tlsclient/* ${BMDS_ROOT_DIR}/sdk/tls/*
             ${BMDS_ROOT_DIR}/sdk/crt/* ${BMDS_ROOT_DIR}/sdk/include/* ${BMDS_ROOT_DIR}/sdk/cmake/*
             ${BMDS_ROOT_DIR}/components/bmds_core/include/bmds/*
             ${BMDS_ROOT_DIR}/sdk/ld/*)
        add_custom_command(OUTPUT ${BMDS_ROM_DROPBEAR}/bin/dropbearmulti ${BMDS_ROM_SFTP}/bin/sftp-server
                                  ${BMDS_ROM_SSHFS}/bin/sshfs ${BMDS_ROM_COPYID}/bin/ssh-copy-id
                                  ${BMDS_ROM_TLSCLIENT}/bin/tlsclient
                           COMMAND ${BMDS_ROM_ENV} ${BMDS_STORAGE_PYTHON} ${BMDS_ROOT_DIR}/tools/bmds-dist --out ${BMDS_ROM_DIST}
                                   --nested build dropbear sftp-server sshfs ssh-copy-id tlsclient
                           DEPENDS ${BMDS_ROOT_DIR}/tools/bmds-dist ${BMDS_ROM_DIST_SOURCES}
                           VERBATIM)
        # Packed for the ROM (sdk/tools/bmds-pack, devplan/programs.md §20): their relocations and
        # symbols replaced by the list of words the loader patches, about half the bytes. The stage
        # (what the card's packages hold) keeps everything, and so do the builds the host's tools
        # name faults and profiles from.
        set(BMDS_ROM_PACKED ${BMDS_ROM_OUT}/packed)
        set(BMDS_ROM_PROGRAMS ${BMDS_ROM_DROPBEAR}/bin/dropbearmulti ${BMDS_ROM_SFTP}/bin/sftp-server
                              ${BMDS_ROM_SSHFS}/bin/sshfs ${BMDS_ROM_COPYID}/bin/ssh-copy-id
                              ${BMDS_ROM_TLSCLIENT}/bin/tlsclient)
        set(BMDS_ROM_PACKED_PROGRAMS)
        foreach(_program ${BMDS_ROM_PROGRAMS})
                get_filename_component(_name ${_program} NAME)
                list(APPEND BMDS_ROM_PACKED_PROGRAMS ${BMDS_ROM_PACKED}/${_name})
        endforeach()
        add_custom_command(OUTPUT ${BMDS_ROM_PACKED_PROGRAMS}
                           COMMAND ${CMAKE_COMMAND} -E make_directory ${BMDS_ROM_PACKED}
                           COMMAND ${BMDS_STORAGE_PYTHON} ${BMDS_ROOT_DIR}/sdk/tools/bmds-pack
                                   --objcopy ${CMAKE_OBJCOPY} -d ${BMDS_ROM_PACKED} ${BMDS_ROM_PROGRAMS}
                           DEPENDS ${BMDS_ROOT_DIR}/sdk/tools/bmds-pack ${BMDS_ROM_PROGRAMS}
                           VERBATIM)
        set(BMDS_ROM_SSH
            --file bin/dropbearmulti=${BMDS_ROM_PACKED}/dropbearmulti
            --link bin/dropbear=dropbearmulti --link bin/dbclient=dropbearmulti --link bin/ssh=dropbearmulti
            --link bin/dropbearkey=dropbearmulti --link bin/dropbearconvert=dropbearmulti
            --link bin/scp=dropbearmulti
            --file bin/sftp-server=${BMDS_ROM_PACKED}/sftp-server
            --file bin/sshfs=${BMDS_ROM_PACKED}/sshfs
            --file bin/ssh-copy-id=${BMDS_ROM_PACKED}/ssh-copy-id
            --file share/licenses/dropbear/LICENSE=${BMDS_ROM_DROPBEAR}/share/licenses/dropbear/LICENSE
            --file bin/tlsclient=${BMDS_ROM_PACKED}/tlsclient)
        # IANA's leap-second list (devplan/network.md §31e): CLOCK_TAI and PTP's UTC offset; a newer one
        # on the card (clock/leapseconds) wins.
        set(BMDS_ROM_LEAP_FILE ${BMDS_ROOT_DIR}/thirdparty/tzdata/leap-seconds.list)
        set(BMDS_ROM_LEAP --file share/leap-seconds.list=${BMDS_ROM_LEAP_FILE})
        # Text to speech (devplan/speech.md): the en-US voice, read in place; Pico's notices.
        set(BMDS_ROM_PICO ${BMDS_ROOT_DIR}/thirdparty/svox-pico)
        set(BMDS_ROM_SPEECH_FILES ${BMDS_ROM_PICO}/lang/en-US_ta.bin ${BMDS_ROM_PICO}/lang/en-US_lh0_sg.bin
                                  ${BMDS_ROM_PICO}/NOTICE ${BMDS_ROM_PICO}/lang/NOTICE)
        set(BMDS_ROM_SPEECH
            --file share/speech/en-US_ta.bin=${BMDS_ROM_PICO}/lang/en-US_ta.bin
            --file share/speech/en-US_lh0_sg.bin=${BMDS_ROM_PICO}/lang/en-US_lh0_sg.bin
            --file share/licenses/svox-pico/NOTICE=${BMDS_ROM_PICO}/NOTICE
            --file share/licenses/svox-pico/voices.NOTICE=${BMDS_ROM_PICO}/lang/NOTICE)
        # The gamepads' mappings (devplan/controls.md §7a): SDL's line format, our own entries.
        set(BMDS_ROM_PADS_FILE ${BMDS_ROOT_DIR}/rom/gamepads.txt)
        set(BMDS_ROM_PADS --file share/gamepads.txt=${BMDS_ROM_PADS_FILE})
        # The desktop's patterns (devplan/wallpaper.md §4g): PNGs made by tools/mkpatterns.
        file(GLOB BMDS_ROM_PATTERN_FILES CONFIGURE_DEPENDS ${BMDS_ROM_DIR}/patterns/*.png)
        set(BMDS_ROM_PATTERNS --dir share/patterns=${BMDS_ROM_DIR}/patterns)
        # The fonts (devplan/fonts.md): IBM Plex, read in place; its license.
        set(BMDS_ROM_PLEX ${BMDS_ROOT_DIR}/thirdparty/plex)
        file(GLOB BMDS_ROM_FONT_FILES CONFIGURE_DEPENDS ${BMDS_ROM_PLEX}/fonts/*.ttf)
        set(BMDS_ROM_FONTS --dir share/fonts=${BMDS_ROM_PLEX}/fonts
                           --file share/licenses/ibm-plex/LICENSE.txt=${BMDS_ROM_PLEX}/LICENSE.txt)
        # The FM synth's bank (devplan/audio.md §26): DMXOPL3, read in place; its license.
        set(BMDS_ROM_OPL ${BMDS_ROOT_DIR}/thirdparty/opl-banks)
        set(BMDS_ROM_BANKS --file share/synth/dmxopl3.op2=${BMDS_ROM_OPL}/dmxopl3.op2
                           --file share/licenses/dmxopl3/LICENSE=${BMDS_ROM_OPL}/dmxopl3-LICENSE)
        # The licenses of the code built into the firmware (devplan/release.md §6, docs/THIRD_PARTY.md):
        # BMDS's own, ESP-IDF's, the toolchain's C library, the SDK's (musl, in the programs here), and the
        # vendored libraries.
        set(BMDS_ROM_TP ${BMDS_ROOT_DIR}/thirdparty)
        get_filename_component(BMDS_ROM_CC_DIR ${CMAKE_C_COMPILER} DIRECTORY)
        set(BMDS_ROM_NEWLIB ${BMDS_ROM_CC_DIR}/../share/licenses/newlib/COPYING.NEWLIB)
        set(BMDS_ROM_NOTICE_PAIRS
            bmds/LICENSE=${BMDS_ROOT_DIR}/LICENSE
            esp-idf/LICENSE=${IDF_PATH}/LICENSE
            freertos/LICENSE.md=${IDF_PATH}/components/freertos/FreeRTOS-Kernel/LICENSE.md
            mbedtls/LICENSE=${IDF_PATH}/components/mbedtls/mbedtls/LICENSE
            newlib/COPYING.NEWLIB=${BMDS_ROM_NEWLIB}
            musl/COPYRIGHT=${BMDS_ROOT_DIR}/sdk/libc/musl/COPYRIGHT
            lwip/COPYING=${BMDS_ROM_TP}/lwip/COPYING
            littlefs/LICENSE.md=${BMDS_ROM_TP}/littlefs/LICENSE.md
            fatfs/LICENSE.txt=${BMDS_ROM_TP}/fatfs/LICENSE.txt
            tinyusb/LICENSE=${BMDS_ROM_TP}/tinyusb/LICENSE
            monocypher/LICENCE.md=${BMDS_ROM_TP}/monocypher/LICENCE.md
            tinysoundfont/LICENSE=${BMDS_ROM_TP}/tinysoundfont/LICENSE
            stb_truetype/LICENSE=${BMDS_ROM_TP}/stb_truetype/LICENSE
            stb_vorbis/LICENSE=${BMDS_ROM_TP}/stb_vorbis/LICENSE
            dr_flac/LICENSE=${BMDS_ROM_TP}/dr_flac/LICENSE
            minimp3/LICENSE=${BMDS_ROM_TP}/minimp3/LICENSE
            tjpgd/LICENSE=${BMDS_ROM_TP}/tjpgd/LICENSE)
        set(BMDS_ROM_NOTICES)
        set(BMDS_ROM_NOTICE_FILES)
        foreach(pair ${BMDS_ROM_NOTICE_PAIRS})
                string(REGEX REPLACE "=.*" "" name ${pair})
                string(REGEX REPLACE "^[^=]*=" "" source ${pair})
                if(NOT EXISTS ${source})
                        message(FATAL_ERROR "A firmware license is missing: ${source}")
                endif()
                list(APPEND BMDS_ROM_NOTICES --file share/licenses/${name}=${source})
                list(APPEND BMDS_ROM_NOTICE_FILES ${source})
        endforeach()
        add_custom_command(OUTPUT ${BMDS_ROM_BIN} ${BMDS_ROM_MANIFEST}
                           COMMAND ${BMDS_ROM_ENV} ${BMDS_STORAGE_PYTHON} ${BMDS_MKROM} image ${BMDS_ROM_BIN}
                                   --max-bytes ${BMDS_ROM_PARTITION_BYTES} ${BMDS_ROM_TREE}
                                   ${BMDS_ROM_ICON_FILES}
                                   --file share/icons/bmds.LICENSES=${BMDS_ROM_OUT}/bmds.LICENSES
                                   ${BMDS_ROM_ZONES} ${BMDS_ROM_LEAP} ${BMDS_ROM_SSH} ${BMDS_ROM_SPEECH}
                                   ${BMDS_ROM_PADS} ${BMDS_ROM_PATTERNS} ${BMDS_ROM_FONTS} ${BMDS_ROM_BANKS}
                                   ${BMDS_ROM_NOTICES} --manifest-header ${BMDS_ROM_MANIFEST}
                           DEPENDS ${BMDS_MKROM} ${BMDS_ROM_ICON_PACKS} ${BMDS_ROM_OUT}/bmds.LICENSES
                                   ${BMDS_ROM_PACKED_PROGRAMS} ${BMDS_ROM_TREE_FILES} ${BMDS_ROM_ZONES_FILE} ${BMDS_ROM_LEAP_FILE}
                                   ${BMDS_ROM_SPEECH_FILES} ${BMDS_ROM_PADS_FILE} ${BMDS_ROM_PATTERN_FILES}
                                   ${BMDS_ROM_FONT_FILES} ${BMDS_ROM_PLEX}/LICENSE.txt ${BMDS_ROM_OPL}/dmxopl3.op2
                                   ${BMDS_ROM_OPL}/dmxopl3-LICENSE ${BMDS_ROM_NOTICE_FILES}
                           VERBATIM)
        target_sources(${COMPONENT_LIB} PRIVATE ${BMDS_ROM_MANIFEST})
        target_include_directories(${COMPONENT_LIB} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
        add_custom_target(bmds_rom_image ALL DEPENDS ${BMDS_ROM_BIN})
        add_dependencies(flash bmds_rom_image)
        esptool_py_flash_to_partition(flash rom ${BMDS_ROM_BIN})
endif()
