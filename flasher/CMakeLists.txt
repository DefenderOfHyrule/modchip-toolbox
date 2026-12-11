cmake_minimum_required(VERSION 3.13)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE MinSizeRel)
endif()

if(NOT DEFINED USK_DIR)
    set(USK_DIR ${CMAKE_CURRENT_LIST_DIR}/usk)
endif()
if(NOT DEFINED PF_COMMON_DIR)
    set(PF_COMMON_DIR ${CMAKE_CURRENT_LIST_DIR})
endif()

if(NOT DEFINED PICO_SDK_PATH AND DEFINED ENV{PICO_SDK_PATH})
    set(PICO_SDK_PATH $ENV{PICO_SDK_PATH})
endif()
if(EXISTS ${CMAKE_CURRENT_LIST_DIR}/pico_sdk_import.cmake)
    include(${CMAKE_CURRENT_LIST_DIR}/pico_sdk_import.cmake)
elseif(PICO_SDK_PATH)
    include(${PICO_SDK_PATH}/external/pico_sdk_import.cmake)
else()
    message(FATAL_ERROR "Set PICO_SDK_PATH (or -DPICO_SDK_PATH=...)")
endif()

project(usk_flasher C CXX ASM)

pico_sdk_init()

add_executable(usk_flasher
    main.c pf_engine.c ${PF_COMMON_DIR}/pf_common.c
    ${USK_DIR}/board_detect.c
    ${USK_DIR}/boot_detect.c
    ${USK_DIR}/config.c
    ${USK_DIR}/fuses.c
    ${USK_DIR}/glitch.c
    ${USK_DIR}/misc.c
    ${USK_DIR}/payload.c
    ${USK_DIR}/pio_upload.c
)

target_include_directories(usk_flasher PRIVATE ${USK_DIR} ${PF_COMMON_DIR} ${CMAKE_CURRENT_LIST_DIR})
target_compile_definitions(usk_flasher PRIVATE PICO_NO_BINARY_INFO)

pico_generate_pio_header(usk_flasher ${USK_DIR}/ws2812.pio OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
pico_generate_pio_header(usk_flasher ${USK_DIR}/emmc.pio OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)

pico_set_program_name(usk_flasher "usk_flasher")
pico_set_program_version(usk_flasher "1.0")

pico_set_binary_type(usk_flasher no_flash)

pico_enable_stdio_uart(usk_flasher 0)
pico_enable_stdio_usb(usk_flasher 0)

target_link_libraries(usk_flasher pico_stdlib hardware_pio hardware_adc hardware_flash)

pico_add_extra_outputs(usk_flasher)
