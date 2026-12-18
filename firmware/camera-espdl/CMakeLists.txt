# Camera board with on-chip inference (ESP-IDF + ESP-DL). Builds with PlatformIO
# (see platformio.ini) and with plain ESP-IDF:  idf.py set-target esp32s3 && idf.py build
cmake_minimum_required(VERSION 3.18)

# Frames, preprocessing and labels are shared with the DevKit and tested on a PC.
# Appended, not set: PlatformIO passes its own entries in the same variable.
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../lib/smartbin_core")

# PlatformIO only: tools/idf_python_deps.py leaves PyYAML here for the ESP-DL configure
# scripts. PlatformIO clears PYTHONPATH before it starts CMake, so it is set from here.
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/.pio/python-deps")
    set(ENV{PYTHONPATH} "${CMAKE_CURRENT_LIST_DIR}/.pio/python-deps")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(smartbin-camera-espdl)
