cmake_minimum_required(VERSION 3.21)
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/STM32duinoCore.cmake")

set(BOARDNAME "GENERIC_H742VITX")
resolve_rt_firmware_lib(RT_FIRMWARE_LIB)
if(NOT EXISTS "${RT_FIRMWARE_LIB}/UM982.cpp")
  message(FATAL_ERROR "RT_Firmware_Libs not found at ${RT_FIRMWARE_LIB}")
endif()
if(NOT "${CMAKE_PARENT_LIST_FILE}" STREQUAL "${CMAKE_CURRENT_LIST_FILE}")
  return()
endif()

project(ground_station_um982_test C CXX ASM)
include(set_board)
set_board("${BOARDNAME}" SERIAL generic USB none)
include(overall_settings)
overall_settings(OPTIMIZATION "s")
include(external_library)
include(build_sketch)
# At 115200 baud a 64-byte RX buffer fills in ~5 ms. UNIHEADINGA lines are
# ~200 chars, so give the UART room to hold a few lines between update() calls.
target_compile_definitions(base_config INTERFACE SERIAL_RX_BUFFER_SIZE=512)
build_sketch(TARGET "um982_test"
  SOURCES ./um982_test.ino "${RT_FIRMWARE_LIB}/UM982.cpp"
)
target_include_directories(um982_test PRIVATE "${RT_FIRMWARE_LIB}")
include("${CMAKE_CURRENT_LIST_DIR}/../../../cmake/program_swd.cmake")
add_stm32_swd_upload(um982_test)
