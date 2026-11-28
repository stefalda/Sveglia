# Radiosveglia DIY — Waveshare ESP32-C5-Touch-LCD-2.8
# Toolchain di riferimento: ESP-IDF v5.5.5 (pin in docs/HARDWARE.md)
cmake_minimum_required(VERSION 3.16)

set(IDF_TARGET esp32c5)
set(PROJECT_VER "0.1.0")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(radiosveglia)
