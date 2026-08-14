#
# FRANK C64 — C2 slave firmware (RP2350A, U6)
#
# Runs the SID, driven by the master's cycle-stamped event stream.
# From Phase 4 it compiles src/rp2350/SID_rp2350.cpp from the shared
# tree, exactly as the master does, so the two halves cannot render
# sound differently.
#
# Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
# SPDX-License-Identifier: GPL-2.0-or-later
#
cmake_minimum_required(VERSION 3.13)

set(REPO_ROOT ${CMAKE_CURRENT_LIST_DIR}/..)

# The slave is the RP2350A (QFN-60): 30 GPIOs, blue LED on GPIO26,
# UART1 on the J4 header.
set(PICO_BOARD_HEADER_DIRS ${REPO_ROOT}/boards CACHE PATH "" FORCE)
set(PICO_BOARD "frank_core2_slave" CACHE STRING "Pico board type" FORCE)

# Both halves must be built at the same CPU_SPEED: the receiving PIO
# program has to finish its three-instruction loop inside the
# transmitter's byte period, and each side derives that from its own
# system clock. Mismatched clocks give a link that works in one
# direction and drops bytes in the other. build.sh C2 passes the same
# value to both halves so the matched build is the path of least
# resistance, and the master re-checks it over the wire at HELLO.
set(CPU_SPEED "378" CACHE STRING "CPU clock in MHz")

if(CPU_SPEED GREATER_EQUAL 504)
    set(CPU_VOLTAGE "VREG_VOLTAGE_1_65")
elseif(CPU_SPEED GREATER_EQUAL 378)
    set(CPU_VOLTAGE "VREG_VOLTAGE_1_60")
else()
    set(CPU_VOLTAGE "VREG_VOLTAGE_1_50")
endif()

set(FLASH_MAX_FREQ_MHZ "66" CACHE STRING "Flash clock ceiling in MHz")

# Per-SID-clock oscillators. Defaults on: the slave exists to afford
# this. Settable so the cheaper renderer can be built for an A/B on
# identical hardware, which is the only honest way to judge an audio
# change.
option(SID_CYCLE_EXACT "Run the SID oscillators at the SID clock rate" ON)
if(SID_CYCLE_EXACT)
    set(SID_CYCLE_EXACT 1)
else()
    set(SID_CYCLE_EXACT 0)
endif()

message(STATUS "C2 slave: CPU ${CPU_SPEED} MHz, vreg ${CPU_VOLTAGE}")

# The console must not be able to stall the link.
#
# pico_stdio_usb blocks inside printf until the host drains the CDC
# buffer, for up to PICO_STDIO_USB_STDOUT_TIMEOUT_US — half a second by
# default. A blocked printf is an exchange the master cannot start: it
# finds nobody armed and the link drops. frank-genesis measured exactly
# one link failure per heartbeat print before capping this.
#
# It must be set at DIRECTORY scope and before pico_sdk_init(): the macro
# is read inside pico_stdio_usb's own compilation unit, which is a
# separate target, so target_compile_definitions on the firmware does not
# reach it. That mistake looks identical to the fix not working.
add_compile_definitions(PICO_STDIO_USB_STDOUT_TIMEOUT_US=1000)

include(${REPO_ROOT}/pico_sdk_import.cmake)
project(frank-c64-slave C CXX ASM)
set(CMAKE_C_STANDARD 11)
# Must match the master: the shared Prefs.h uses operator<=>, so the
# renderer will not compile against an older standard.
set(CMAKE_CXX_STANDARD 20)
pico_sdk_init()

add_subdirectory(${REPO_ROOT}/link link)

# The renderer is compiled from the master's own sources. Sharing them is
# the point: two independent SID implementations would diverge, and the
# divergence would show up as one game sounding subtly wrong.
add_executable(frank-c64-slave
    ${CMAKE_CURRENT_LIST_DIR}/src/main.c
    ${CMAKE_CURRENT_LIST_DIR}/src/slave_sid.cpp
    ${REPO_ROOT}/src/rp2350/SID_rp2350.cpp
    ${REPO_ROOT}/src/rp2350/Prefs_rp2350.cpp
)
set_source_files_properties(
    ${REPO_ROOT}/src/rp2350/SID_rp2350.cpp
    ${REPO_ROOT}/src/rp2350/Prefs_rp2350.cpp
    PROPERTIES COMPILE_OPTIONS "-fno-exceptions;-fno-rtti")

target_include_directories(frank-c64-slave PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src
    ${REPO_ROOT}/src
    ${REPO_ROOT}/src/rp2350
)

target_compile_definitions(frank-c64-slave PRIVATE
    CPU_CLOCK_MHZ=${CPU_SPEED}
    CPU_VOLTAGE=${CPU_VOLTAGE}
    FLASH_MAX_FREQ_MHZ=${FLASH_MAX_FREQ_MHZ}
    # The shared SID sources go through src/sysdeps.h, which reaches for
    # SDL.h on anything that is not the RP2350 platform.
    FRODO_RP2350=1
    # board_config.h needs a board selected for its C64_* timing
    # constants. The slave uses none of the pin macros — it has no
    # video, no SD and no I2S — so which one is immaterial, but leaving
    # it unset would silently select M1.
    BOARD_C2
    ENABLE_DEBUG_LOGS=0
    # Per-SID-clock oscillators, hard sync, ring modulation and noise
    # LFSR, plus a two-pole filter. Only the slave enables this: it has
    # a whole RP2350A doing nothing else, where the master runs the
    # 6510, the VIC and both CIAs inside the same 20 ms. This is the
    # payoff for the split, and the reason the split was worth making.
    SID_CYCLE_EXACT=${SID_CYCLE_EXACT}
)

target_compile_options(frank-c64-slave PRIVATE
    -O3
    -ffunction-sections
    -fdata-sections
    -fno-strict-aliasing
)

target_link_libraries(frank-c64-slave
    pico_stdlib
    pico_multicore
    hardware_dma
    hardware_pio
    hardware_clocks
    hardware_vreg
    hardware_watchdog
    link
)

# Console on UART1 at the J4 header. USB CDC stays available too — the
# slave's USB port is its own (J9), not shared with the master's.
pico_enable_stdio_uart(frank-c64-slave 1)
pico_enable_stdio_usb(frank-c64-slave 1)

pico_add_extra_outputs(frank-c64-slave)

target_link_options(frank-c64-slave PRIVATE -Xlinker --print-memory-usage)
