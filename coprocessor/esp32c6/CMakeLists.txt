# The Tab5's Wi-Fi coprocessor firmware (devplan/update.md §22, network.md §38): Espressif's
# esp-hosted coprocessor (thirdparty/esp_hosted) for the ESP32-C6, on SDIO in packet mode, with
# the C6's partition table. The board's update package carries the image (section 6); the main
# firmware writes it into the C6 over esp-hosted's OTA calls. Built by the Tab5's build
# (cmake/coprocessor.cmake), or by hand:
#   idf.py -B build-c6 -C coprocessor/esp32c6 set-target esp32c6 build

cmake_minimum_required(VERSION 3.22)

get_filename_component(BMDS_REPOSITORY "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(EXTRA_COMPONENT_DIRS ${BMDS_REPOSITORY}/thirdparty/esp_hosted)

set(SDKCONFIG "${CMAKE_BINARY_DIR}/sdkconfig") # not the source folder
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# This machine's paths out of the image (as the firmware's: devplan/debuginfo.md §13b).
idf_build_set_property(COMPILE_OPTIONS "-ffile-prefix-map=${BMDS_REPOSITORY}=/BMDS" APPEND)
project(coprocessor) # coprocessor.bin, as every coprocessor/ project
