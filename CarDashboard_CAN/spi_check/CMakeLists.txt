# Generated Cmake Pico project file

cmake_minimum_required(VERSION 3.13)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Initialise pico_sdk from installed location
# (note this can come from environment, CMake cache etc)

# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.3.1)
set(toolchainVersion 15_2_Rel1)
set(picotoolVersion 2.3.1)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
set(PICO_BOARD pico2_w CACHE STRING "Board type")

# Pull in Raspberry Pi Pico SDK (must be before project)
include(pico_sdk_import.cmake)

project(spi_check C CXX ASM)

# Initialise the Raspberry Pi Pico SDK
pico_sdk_init()

# ====================================================================================
# TARGET 1: Original Loopback Test (build/spi_check.uf2)
# ====================================================================================
add_executable(spi_check spi_check.c)

pico_set_program_name(spi_check "spi_check")
pico_set_program_version(spi_check "0.1")

pico_enable_stdio_uart(spi_check 0)
pico_enable_stdio_usb(spi_check 1)

target_include_directories(spi_check PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
)

target_link_libraries(spi_check
    pico_stdlib
    hardware_spi
)

pico_add_extra_outputs(spi_check)

# ====================================================================================
# TARGET 2: OBD-II Simulator + UART Bridge (build/obd_sim.uf2)
# ====================================================================================
add_executable(obd_sim
    obd_sim.c
    mcp2515.c
)

pico_set_program_name(obd_sim "obd_sim")
pico_set_program_version(obd_sim "0.1")

pico_enable_stdio_uart(obd_sim 0)
pico_enable_stdio_usb(obd_sim 1)

target_include_directories(obd_sim PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
)

target_link_libraries(obd_sim
    pico_stdlib
    hardware_spi
    hardware_uart
)

pico_add_extra_outputs(obd_sim)

