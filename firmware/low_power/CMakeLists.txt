cmake_minimum_required(VERSION 3.16)
# Registry packages have no Git metadata of their own. Keep their version
# probes from picking up the enclosing repository's HEAD in a new checkout.
set(ENV{GIT_CEILING_DIRECTORIES} "${CMAKE_CURRENT_SOURCE_DIR}/managed_components")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
add_compile_definitions(ARDUINO_ARCH_ESP32=1 ARDUINO_USB_MODE=1 ARDUINO_USB_CDC_ON_BOOT=1)
project(mykey_low_power)
