# Top-level ESP-IDF project file for the ESP32 lock-actuator subsystem.
#
# *** NOT BUILD-VERIFIED IN THIS ENVIRONMENT ***
# No ESP-IDF toolchain (no `idf.py`, no IDF_PATH, no xtensa/riscv
# toolchain) is installed here -- see esp32/README.md. This follows the
# standard ESP-IDF v5.x top-level project layout, but has never been run
# through `idf.py build` in this session.
#
# On real hardware with ESP-IDF >= 5.1 installed and sourced:
#   cd esp32/platform
#   idf.py set-target esp32
#   idf.py build
#   idf.py -p /dev/ttyUSB0 flash monitor

cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp32_lock_actuator)
