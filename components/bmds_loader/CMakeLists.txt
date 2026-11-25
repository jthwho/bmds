# bmds_loader — BMDS programs: the executable format, the loader, the system
# call table (devplan/programs.md).
#
# Portable parts (the format check and relocation, Process, Signals, the ABI lock)
# also build as a plain CMake library for the host tests and tools; the
# loader, the system call table and its slots are target only. The SDK's headers
# (sdk/include) are the userspace ABI the kernel implements.

set(BMDS_SDK_INCLUDE ${CMAKE_CURRENT_LIST_DIR}/../../sdk/include)

set(BMDS_LOADER_PURE_SRCS
        src/abilock.c
        src/futex.cpp
        src/imagecache.cpp
        src/process.cpp
        src/processtable.cpp
        src/realtimebudget.cpp
        src/programicons.cpp
        src/programimage.cpp
        src/signals.cpp)

include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/bmds.cmake)

if(COMMAND idf_component_register)
        idf_component_register(SRCS ${BMDS_LOADER_PURE_SRCS}
                                    src/audiocalls.cpp
                                    src/benchwindow.cpp
                                    src/cryptocalls.cpp
                                    src/faults.cpp
                                    src/stackprobe.cpp
                                    src/imagecalls.cpp
                                    src/imagewindow.cpp
                                    src/loader.cpp
                                    src/midicalls.cpp
                                    src/netcalls.cpp
                                    src/imucalls.cpp
                                    src/powercalls.cpp
                                    src/notifycalls.cpp
                                    src/proccommand.cpp
                                    src/realtimethreads.cpp
                                    src/statscalls.cpp
                                    src/controlscalls.cpp
                                    src/fontcalls.cpp
                                    src/fscalls.cpp
                                    src/gpiocalls.cpp
                                    src/i2ccalls.cpp
                                    src/spicalls.cpp
                                    src/rmtcalls.cpp
                                    src/pwmcalls.cpp
                                    src/countercalls.cpp
                                    src/parliocalls.cpp
                                    src/adccalls.cpp
                                    src/guicalls.cpp
                                    src/surfacecalls.cpp
                                    src/syntaxcalls.cpp
                                    src/syscalls.cpp
                                    src/systable.c
                                    src/trapentry.S
                                    src/trapentry.cpp
                                    src/usermode.S
                                    src/usermemory.cpp
                                    src/usermode.cpp
                               INCLUDE_DIRS include ${BMDS_SDK_INCLUDE}
                               LDFRAGMENTS linker.lf
                               REQUIRES bmds_core bmds_kernel bmds_console bmds_fonts bmds_fs bmds_input bmds_sysconf
                               PRIV_REQUIRES hal riscv spi_flash bmds_audio bmds_bench bmds_board bmds_crypto bmds_drivers bmds_files bmds_images bmds_io bmds_ui bmds_midi bmds_net bmds_power bmds_stats bmds_synth bmds_speech bmds_shell esp_driver_dma esp_hw_support esp_mm
                                             esp_timer
                                             freertos
                               # proccommand.cpp's commands and benchwindow.cpp's benchmarks are
                               # found through their linker sections, not by symbol.
                               WHOLE_ARCHIVE)
        bmds_target_options(${COMPONENT_LIB})
        # Program faults end the program, not the system (faults.cpp, devplan/programs.md §21).
        target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=xt_unhandled_exception"
                                                         "-Wl,--wrap=panicHandler")
        # benchwindow.cpp reads the PSRAM heap's TLSF bitmaps (IDF's private heap list).
        set_source_files_properties(src/benchwindow.cpp PROPERTIES INCLUDE_DIRECTORIES "${IDF_PATH}/components/heap"
                                                         COMPILE_DEFINITIONS MULTI_HEAP_FREERTOS)
else()
        add_library(bmds_loader STATIC ${BMDS_LOADER_PURE_SRCS})
        target_include_directories(bmds_loader PUBLIC include ${BMDS_SDK_INCLUDE})
        target_link_libraries(bmds_loader PUBLIC bmds_core bmds_kernel bmds_console bmds_fonts bmds_fs bmds_sysconf bmds_input)
        bmds_target_options(bmds_loader)
endif()
