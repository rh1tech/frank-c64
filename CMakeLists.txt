#
# frank-c64 — Commodore 64 emulator (Frodo 4) for RP2350, on frank-sdk
#
# Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# ./build.sh [BOARD] [cmake options]
#
# The boards are frank-sdk's with a picture (M1 M2 PB NA NB FZ FN Z0 OP TW AF OL;
# TW is unstable in frank-sdk, -DFRANK_ALLOW_UNSTABLE=ON to build it), and
# the slave half of FRANK Next (SL, SB), which renders the SID. The board
# code (clocks, PSRAM, the console, recovery, video, sound, the microSD,
# USB, PS/2, NES pads, the link) is frank-sdk's (the frank-sdk submodule).
#
# Two emulation cores: Frodo Lite (line-based) and Frodo SC (cycle-exact,
# C64_ACCURATE). The SID renders off the emulation core: on the Next's
# slave over the link, on every other board on core 1 (C64_SID_OFFLOAD).
#
cmake_minimum_required(VERSION 3.19)

set(C64_BOARDS M1 M2 PB NA NB FZ FN Z0 OP TW AF OL SL SB)
set(FRANK_BOARD "M2" CACHE STRING "Board: ${C64_BOARDS}")
string(TOUPPER "${FRANK_BOARD}" FRANK_BOARD)
if(FRANK_BOARD STREQUAL "NX")   # FRANK Next rev A, before rev B came
    set(FRANK_BOARD NA CACHE STRING "Board: ${C64_BOARDS}" FORCE)
endif()
if(FRANK_BOARD STREQUAL "PC")   # Olimex PICO-PC: frank-sdk's OP since PC went to another board
    set(FRANK_BOARD OP CACHE STRING "Board: ${C64_BOARDS}" FORCE)
endif()
if(FRANK_BOARD STREQUAL "C2")   # the FRANK Core 2 master is the Next rev A master
    set(FRANK_BOARD NA CACHE STRING "Board: ${C64_BOARDS}" FORCE)
endif()
if(NOT FRANK_BOARD IN_LIST C64_BOARDS)
    message(FATAL_ERROR "frank-c64: FRANK_BOARD must be one of ${C64_BOARDS}")
endif()

# The USB ports (frank-idtech1's). Where the native port is the only USB
# host (M1, M2, PB, OP, NA, NB, TW, OL) it stays the keyboard/gamepad host: no
# console on M1/M2/PB/OP (their UART0 pins are the PS/2 port), the UART on
# NA/NB (GPIO46/45), TW (UART1, its CH340C) and OL. A bench build takes
# -DFRANK_CONSOLE=usb (the native port is then the console, PS/2 the
# keyboard). Z0, FN, FZ, AF keep the SDK's choice: the console on the
# native port, the host on PIO-USB. The slave has no input: its console
# is the board's (SL: UART1 on J4).
if(NOT DEFINED FRANK_CONSOLE)
    if(FRANK_BOARD MATCHES "^(M1|M2|PB|OP)$")
        set(FRANK_CONSOLE none CACHE STRING "Console: usb, uart or none")
    elseif(FRANK_BOARD MATCHES "^(NA|NB|TW|OL)$")
        set(FRANK_CONSOLE uart CACHE STRING "Console: usb, uart or none")
    endif()
endif()
if(NOT DEFINED FRANK_USB_HOST AND FRANK_BOARD MATCHES "^(M1|M2|PB|OP|NA|NB|TW|OL)$")
    if(FRANK_CONSOLE STREQUAL "usb")
        set(FRANK_USB_HOST none CACHE STRING "USB host: native, pio or none")
    else()
        set(FRANK_USB_HOST native CACHE STRING "USB host: native, pio or none")
    endif()
endif()

if(NOT FRANK_SDK)
    set(FRANK_SDK ${CMAKE_CURRENT_LIST_DIR}/frank-sdk)
endif()
include(${FRANK_SDK}/cmake/board.cmake)

set(C64_SLAVE OFF)
if(FRANK_BOARD_ROLE STREQUAL "slave")
    set(C64_SLAVE ON)
endif()

# The video output (frank-sdk FRANK_VIDEO_OUT): HDMI everywhere, VGA on M1,
# M2, PB and OP, composite on M2, the one-pin composite (cvbs) on PB
# (FRANK PGA rev B).
set(FRANK_VIDEO_OUT "hdmi" CACHE STRING "Video output: hdmi, vga, composite or cvbs")
if(FRANK_VIDEO_OUT STREQUAL "vga" AND NOT FRANK_BOARD MATCHES "^(M1|M2|PB|OP)$")
    message(FATAL_ERROR "frank-c64: VGA is on M1, M2, PB and OP")
endif()
if(FRANK_VIDEO_OUT STREQUAL "composite" AND NOT FRANK_BOARD STREQUAL "M2")
    message(FATAL_ERROR "frank-c64: composite is on M2 (PB: cvbs, its one-pin composite)")
endif()
if(FRANK_VIDEO_OUT STREQUAL "cvbs" AND NOT FRANK_BOARD STREQUAL "PB")
    message(FATAL_ERROR "frank-c64: the one-pin composite (cvbs) is on PB")
endif()

# Clocks (frank-idtech1's). Overclocked: 504 MHz, or the board's highest
# (TW: 378). Not: 378, or 252 where that is all the output takes (PIO HDMI
# divides clk_sys by a whole number of 252 MHz: M1, Z0; TW's 378 is already
# its top). Every 640x480 output needs clk_sys a multiple of 126 MHz. The
# PSRAM and flash take the board file's tuned values at its own clock.
#
# The two halves of the Next MUST run the same clock: the slave's receive
# loop is timed against the master's byte period. The master checks the
# slave's clock at HELLO and refuses a mismatch, so build both the same way.
option(C64_OVERCLOCK "Overclocked (504 MHz) instead of 378 MHz" ON)
set(_pio_hdmi OFF)
if(FRANK_VIDEO_OUT STREQUAL "hdmi" AND (FRANK_BOARD_VIDEO_BACKEND STREQUAL "pio" OR FRANK_HDMI_BACKEND MATCHES "^(pio|murm)$"))
    set(_pio_hdmi ON)
endif()
if(FRANK_VIDEO_OUT STREQUAL "composite" AND NOT C64_OVERCLOCK)
    message(STATUS "frank-c64: composite runs at 504 MHz only: overclocked")   # frank-sdk gotchas/composite-504-only
    set(C64_OVERCLOCK ON)
endif()
if(FRANK_VIDEO_OUT STREQUAL "cvbs")
    # 315 exact; 444 and 501 within 1.1 kHz on the subcarrier (frank-sdk cvbs.c)
    set(C64_CVBS_MHZ 501 CACHE STRING "The one-pin composite's clock: 315, 444 or 501")
    set(C64_CPU_MHZ ${C64_CVBS_MHZ})
    set(FRANK_CPU_MHZ ${C64_CPU_MHZ})   # or frank-sdk sets its own 315
elseif(C64_OVERCLOCK)
    if(FRANK_BOARD STREQUAL "TW")
        set(C64_CPU_MHZ 378)
    else()
        set(C64_CPU_MHZ 504)
    endif()
elseif(FRANK_BOARD STREQUAL "TW" OR _pio_hdmi)
    set(C64_CPU_MHZ 252)
else()
    set(C64_CPU_MHZ 378)
endif()
# a bench build at any clock (a multiple of 126 MHz)
set(C64_MHZ "" CACHE STRING "clk_sys in MHz (252, 378, 504) instead of C64_OVERCLOCK's")
if(C64_MHZ)
    set(C64_CPU_MHZ ${C64_MHZ})
endif()
if(C64_CPU_MHZ GREATER_EQUAL 500)   # 504, and the one-pin composite's 501
    set(C64_VREG VREG_VOLTAGE_1_65)
elseif(C64_CPU_MHZ GREATER_EQUAL 378)
    set(C64_VREG VREG_VOLTAGE_1_50)
else()
    set(C64_VREG VREG_VOLTAGE_1_10)
endif()

# Accurate mode: cycle-exact CPU, VIC-II, CIAs and 1541 (Frodo SC).
#
# This is what raster splits, FLI, sprite multiplexers and most fastloaders
# need - line-based emulation cannot express an effect that changes a VIC
# register partway through a raster line. It costs more than Frodo Lite:
# see docs/PERFORMANCE.md for measurements and qualification limits.
# Default to accurate on the Next at every clock and on all other boards
# at 504 MHz, regardless of video backend. -DC64_ACCURATE=ON/OFF overrides.
#
# FRODO_SC changes class layouts across CPUC64.h, VIC.h, CIA.h, VIA.h and
# CPU1541.h, so the source swap below is all-or-nothing - mixing an SC
# object with a Lite one gives silent memory corruption, not a link error.
if(FRANK_BOARD MATCHES "^(NA|NB)$")
    set(_accurate_default ON)
elseif(C64_CPU_MHZ GREATER_EQUAL 500)   # 504, the one-pin composite's 501
    set(_accurate_default ON)
else()
    set(_accurate_default OFF)
endif()
option(C64_ACCURATE "Cycle-accurate emulation (Frodo SC)" ${_accurate_default})

# Where the SID renders: "link" on the Next (the slave half, over the link),
# "core1" on a single-chip board (core 1, between the video output's
# interrupts), "none" to keep it on the emulation core (the A/B control).
# Offloaded, the renderer runs its oscillators at the SID clock
# (SID_CYCLE_EXACT: hard sync, ring modulation, the noise LFSR, a two-pole
# filter); on the emulation core it keeps the cheaper per-sample path.
if(FRANK_BOARD MATCHES "^(NA|NB)$")
    set(_offload_default link)
else()
    set(_offload_default core1)
endif()
set(C64_SID_OFFLOAD "${_offload_default}" CACHE STRING "SID renderer: link (the Next's slave), core1, none")
set_property(CACHE C64_SID_OFFLOAD PROPERTY STRINGS link core1 none)
if(C64_SID_OFFLOAD STREQUAL "link" AND NOT FRANK_BOARD_PAIR)
    message(FATAL_ERROR "frank-c64: C64_SID_OFFLOAD=link needs a board with a link (NA, NB)")
endif()
# Measured on the Next's slave: 8.6-9.9 ms of render per frame at 504 MHz
# (docs/C2_SID_SPLIT.md). Core 1 has the whole frame for it beside the
# video interrupt at 504 and 378 MHz; at 252 the cheaper path.
# A core 1 busy for half the frame also slows core 0 (the SRAM is shared):
# measured 0.3 ms a frame on the M2. Accurate mode now has the room for it
# at 504 MHz (17.1 ms with, 16.9 without); at 252 MHz the cheaper path.
if(C64_CPU_MHZ GREATER_EQUAL 378)
    set(_cycle_exact_default ON)
else()
    set(_cycle_exact_default OFF)
endif()
option(C64_SID_CYCLE_EXACT "The offloaded SID's oscillators at the SID clock" ${_cycle_exact_default})
if(C64_ACCURATE AND C64_SID_OFFLOAD STREQUAL "none")
    message(WARNING "frank-c64: accurate mode with the SID on the emulation core does not fit a 20 ms frame at 504 MHz")
endif()

# Processor-level 1541 emulation: run the drive's own 6502 against the
# GCR image instead of trapping the KERNAL's IEC routines. It is what
# fastloaders and copy protection talk to, and it costs real frame time,
# so it is opt-in and wants measuring per board before it goes on by
# default. Both emulation cores support it; see docs/KNOWN_ISSUES.md.
option(C64_EMUL_1541_PROC "Emulate the 1541 drive CPU (needed for fastloaders)" OFF)

# Relocate the hot emulation path into SRAM (memmap_c64.ld). Worth a
# measured 14% (docs/PERFORMANCE.md); -DC64_SRAM_HOT_PATH=OFF keeps
# frank-sdk's plain linker script.
option(C64_SRAM_HOT_PATH "Relocate the hot emulation path into SRAM" ON)

# Per-subsystem frame profiler: one line per second on the console and an
# overlay on the emulated screen (needs a console: -DFRANK_CONSOLE=usb).
option(C64_PROFILE "Enable the per-subsystem frame profiler" OFF)

# Accurate mode: compile the three hot chips and the cycle loop as one
# translation unit, so the per-cycle calls inline into the loop
# (src/rp2350/c64_core_sc.cpp). -DC64_UNITY_CORE=OFF builds them apart.
option(C64_UNITY_CORE "Accurate mode: the hot chips and the cycle loop in one translation unit" ON)

# Unattended benchmark hooks (docs/PERFORMANCE.md):
#   -DC64_AUTOSTART=/c64/TURRI2D0.D64   load this file a couple of seconds in
#   -DC64_AUTOSTART_RUN=400             then type RUN at this frame
#   -DC64_AUTOSTART_FIRE=900            after N frames, pulse fire + SPACE and,
#                                       on the opposite phase, RETURN
set(C64_AUTOSTART "" CACHE STRING "Path on SD to load automatically at boot")
set(C64_AUTOSTART_RUN "" CACHE STRING "Frame at which to type RUN")
set(C64_AUTOSTART_FIRE "" CACHE STRING "Pulse joystick fire after this many frames")
set(C64_AUTOSTART_DELAY_FRAMES "150" CACHE STRING "Frames to wait before autostarting")

# the image's name: <board>_frank-c64_<output>_<MHz>.uf2 (vgapio: VGA on
# PIO; dvi: frank-sdk's murm, plain DVI over PIO); the slave's
# <board>_frank-c64-sid_<MHz>.uf2
set(C64_OUT_NAME ${FRANK_VIDEO_OUT})
if(FRANK_VIDEO_OUT STREQUAL "vga" AND FRANK_VGA_BACKEND STREQUAL "pio")
    set(C64_OUT_NAME vgapio)
endif()
if(FRANK_VIDEO_OUT STREQUAL "hdmi" AND FRANK_HDMI_BACKEND STREQUAL "murm")
    set(C64_OUT_NAME dvi)
endif()
if(C64_SLAVE)
    set(C64_IMAGE frank-c64-sid_${C64_CPU_MHZ})
else()
    set(C64_IMAGE frank-c64_${C64_OUT_NAME}_${C64_CPU_MHZ})
endif()

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

include(${FRANK_SDK_DIR}/pico_sdk_import.cmake)

project(frank-c64 C CXX ASM)
set(CMAKE_C_STANDARD 11)
# The shared Prefs.h uses operator<=>: C++20 on both halves.
set(CMAKE_CXX_STANDARD 20)

# version.txt holds "MAJOR MINOR" (release.sh writes it): "1 6" is 1.06. A
# change to it configures every build directory again.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/version.txt)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/version.txt")
file(READ "${CMAKE_CURRENT_LIST_DIR}/version.txt" C64_VERSION_RAW)
string(STRIP "${C64_VERSION_RAW}" C64_VERSION_RAW)
string(REGEX REPLACE "[ \t.]+" ";" C64_VERSION_PARTS "${C64_VERSION_RAW}")
list(GET C64_VERSION_PARTS 0 C64_VERSION_MAJOR)
list(GET C64_VERSION_PARTS 1 C64_VERSION_MINOR)
math(EXPR C64_VERSION_MINOR "${C64_VERSION_MINOR}")
if(C64_VERSION_MINOR LESS 10)
    set(C64_VERSION "${C64_VERSION_MAJOR}.0${C64_VERSION_MINOR}")
else()
    set(C64_VERSION "${C64_VERSION_MAJOR}.${C64_VERSION_MINOR}")
endif()

if(C64_SLAVE)
    message(STATUS "frank-c64 ${C64_VERSION}: SID slave for ${FRANK_BOARD} (${FRANK_BOARD_NAME}), ${C64_CPU_MHZ} MHz")
else()
    message(STATUS "frank-c64 ${C64_VERSION}: ${FRANK_BOARD} (${FRANK_BOARD_NAME}), ${FRANK_VIDEO_OUT}, ${C64_CPU_MHZ} MHz, console ${FRANK_CONSOLE}")
    if(C64_ACCURATE)
        message(STATUS "frank-c64: Frodo SC (cycle-accurate), SID on ${C64_SID_OFFLOAD}")
    else()
        message(STATUS "frank-c64: Frodo Lite (line-based), SID on ${C64_SID_OFFLOAD}")
    endif()
endif()

# Let a failed allocation return NULL, the way standard malloc does.
# The SDK defaults PICO_MALLOC_PANIC to 1, which makes check_alloc() call
# panic() - and a panic on a board whose USB is a HID host is a breakpoint
# nobody sees. It must be set at DIRECTORY scope and before pico_sdk_init().
add_compile_definitions(PICO_MALLOC_PANIC=0)

pico_sdk_init()

add_subdirectory(${FRANK_SDK_DIR} frank-sdk)

# Definitions every translation unit of the emulator shares: the platform
# flag that steers src/sysdeps.h, the board's timing, and the renderer
# layout switches that MUST agree across the whole build.
set(C64_DEFINES
    FRODO_RP2350=1
    FRANK_CPU_MHZ=${C64_CPU_MHZ}
    FRANK_VREG=${C64_VREG}
    CPU_CLOCK_MHZ=${C64_CPU_MHZ}
    C64_VERSION="${C64_VERSION}"
    C64_BOARD_ID="${FRANK_BOARD}"
    C64_BOARD_NAME="${FRANK_BOARD_NAME}"
    # The PSRAM allocator (src/rp2350/psram_compat.c) sits on frank-sdk's
    # heap; the macro the Frodo sources test for its presence stays.
    PSRAM_MAX_FREQ_MHZ=FRANK_PSRAM_MHZ
    PICO_MALLOC_PANIC=0
    $<$<BOOL:${C64_SRAM_HOT_PATH}>:SRAM_HOT_PATH=1>
    $<$<NOT:$<BOOL:${C64_SRAM_HOT_PATH}>>:SRAM_HOT_PATH=0>
)

# ---------------------------------------------------------------------
# The SID slave (FRANK Next's second RP2350): the master's SID register
# writes come over the link, cycle-stamped; the samples go back. The
# renderer is compiled from the master's own SID source, so the two halves
# cannot render sound differently.
# ---------------------------------------------------------------------
if(C64_SLAVE)
    add_executable(frank-c64
        src/slave_main.c
        src/rp2350/sid_render.cpp
        src/rp2350/SID_rp2350.cpp
        src/rp2350/Prefs_rp2350.cpp
    )
    target_include_directories(frank-c64 PRIVATE src src/rp2350)
    target_compile_definitions(frank-c64 PRIVATE
        ${C64_DEFINES}
        C64_SID_OFFLOAD=0
        C64_SID_SLAVE=1
        SID_CYCLE_EXACT=$<BOOL:${C64_SID_CYCLE_EXACT}>
        ENABLE_DEBUG_LOGS=0
        # the slave never allocates past its SID: no SRAM pressure
        FRANK_CORE1_STACK=2048
    )
    target_compile_options(frank-c64 PRIVATE -O3 -ffunction-sections -fdata-sections -fno-strict-aliasing
        $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>)
    target_link_libraries(frank-c64 pico_stdlib pico_multicore hardware_dma hardware_pio hardware_clocks frank_link)
    frank_firmware(frank-c64 NAME ${C64_IMAGE})
    return()
endif()

# ---------------------------------------------------------------------
# The emulator
# ---------------------------------------------------------------------

# The emulated chips, in one of two mutually exclusive flavours.
set(C64_GLUE_SOURCE src/rp2350/C64_rp2350.cpp)
if(C64_ACCURATE)
    set(C64_CORE_SOURCES
        src/CPU1541_SC.cpp
        src/VIA_SC.cpp
        # The 6502 opcode and addressing-mode tables. Only the per-cycle
        # interpreter needs them - CPU_emulline.h decodes inline.
        src/CPU_common.cpp
    )
    if(C64_UNITY_CORE)
        # the three hot chips and the loop, as one unit
        set(C64_GLUE_SOURCE src/rp2350/c64_core_sc.cpp)
    else()
        list(APPEND C64_CORE_SOURCES src/CPUC64_SC.cpp src/VIC_SC.cpp src/CIA_SC.cpp)
    endif()
else()
    set(C64_CORE_SOURCES
        src/CPUC64.cpp
        src/VIC.cpp
        src/CIA.cpp
        src/CPU1541.cpp
        src/VIA.cpp
    )
endif()

# The SID seam: the master's half (the renderer that records writes and
# trades them for samples once a frame) over one of two transports.
set(C64_SID_SOURCES "")
if(C64_SID_OFFLOAD STREQUAL "link")
    list(APPEND C64_SID_SOURCES src/rp2350/sid_link.cpp src/rp2350/sid_link_master.c)
elseif(C64_SID_OFFLOAD STREQUAL "core1")
    list(APPEND C64_SID_SOURCES src/rp2350/sid_link.cpp src/rp2350/sid_core1.c src/rp2350/sid_render.cpp)
else()
    list(APPEND C64_SID_SOURCES src/rp2350/sid_none.c)
endif()

add_executable(frank-c64
    # the platform layer, on frank-sdk
    src/rp2350/main.c
    src/rp2350/console_upload.c
    src/rp2350/video.c
    src/rp2350/audio.c
    src/rp2350/input.cpp
    src/rp2350/psram_compat.c
    src/rp2350/fatfs_stdio.c
    src/rp2350/profile.c
    src/rp2350/font6x8.c
    # the menus (src/ui/, frank-nes's, frank-idtech1's and frank-build's, in
    # the C64's look): the welcome screen, the file browser, the menu over the
    # paused C64, the settings; their screen the emulator's SRAM (c64_mem.c)
    src/rp2350/ui_cfg.c
    src/rp2350/c64_mem.c
    src/rp2350/c64_ui.c
    src/rp2350/ui_hal_pico.c
    src/ui/gfx.c
    src/ui/palette.c
    src/ui/fonts.c
    src/ui/pixfont.c
    src/ui/theme.c
    src/ui/ui_core.c
    src/ui/c64info.c
    src/ui/browser_view.c
    src/ui/browser.c
    src/ui/settings_ui.c
    src/ui/ingame.c
    src/ui/welcome.c
    src/ui/need_roms.c
    # the emulator's RP2350 glue
    src/rp2350/Display_rp2350.cpp
    ${C64_GLUE_SOURCE}
    src/rp2350/gcr_alloc.cpp
    src/rp2350/Prefs_rp2350.cpp
    src/rp2350/c64_roms.c
    src/rp2350/SID_rp2350.cpp
    ${C64_SID_SOURCES}
    # the Frodo 4 core
    ${C64_CORE_SOURCES}
    src/IEC.cpp
    src/Cartridge.cpp
    src/REU.cpp
    src/rp2350/Tape_stub.cpp
    src/1541d64.cpp
    src/1541gcr.cpp
)

target_include_directories(frank-c64 PRIVATE src src/rp2350 src/ui)

# the CRT look: frank-sdk's, on HSTX HDMI only
set(C64_CRT 0)
if(FRANK_VIDEO_OUT STREQUAL "hdmi" AND NOT FRANK_HDMI_BACKEND MATCHES "pio|murm" AND NOT FRANK_BOARD_VIDEO_BACKEND STREQUAL "pio")
    set(C64_CRT 1)
endif()

target_compile_definitions(frank-c64 PRIVATE
    ${C64_DEFINES}
    $<$<BOOL:${C64_ACCURATE}>:FRODO_SC=1>
    $<$<BOOL:${C64_EMUL_1541_PROC}>:EMUL_1541_PROC=1>
    $<$<NOT:$<BOOL:${C64_EMUL_1541_PROC}>>:EMUL_1541_PROC=0>
    $<$<BOOL:${C64_PROFILE}>:PROFILE_ENABLED=1>
    $<$<NOT:$<BOOL:${C64_PROFILE}>>:PROFILE_ENABLED=0>
    ENABLE_DEBUG_LOGS=0
    # sound rings for an emulator that renders once a frame: 2048 frames
    # is 46 ms at 44.1 kHz, two frames of lead and room for a late one
    FRANK_AUDIO_RING=2048
    FRANK_HDMI_AUDIO_RING=2048
    # core 1 runs the video interrupt and the SID renderer; frank_core1_stack_used()
    # ("~C core1~") shows what it takes
    FRANK_CORE1_STACK=8192
    # the menus are 640x480 (frank-sdk's line buffers that wide, no wider);
    # the CRT look on HSTX HDMI (7 KB of tables)
    FRANK_VIDEO_MAX_W=640
    FRANK_VIDEO_CRT=${C64_CRT}
    FRANK_CONSOLE_LINE=256
)

if(C64_SID_OFFLOAD STREQUAL "none")
    target_compile_definitions(frank-c64 PRIVATE C64_SID_OFFLOAD=0 SID_CYCLE_EXACT=0)
else()
    target_compile_definitions(frank-c64 PRIVATE C64_SID_OFFLOAD=1
        SID_CYCLE_EXACT=$<BOOL:${C64_SID_CYCLE_EXACT}>)
    if(C64_SID_OFFLOAD STREQUAL "link")
        target_compile_definitions(frank-c64 PRIVATE C64_SID_LINK=1)
        target_link_libraries(frank-c64 frank_link)
    else()
        target_compile_definitions(frank-c64 PRIVATE C64_SID_CORE1=1)
    endif()
endif()

if(C64_AUTOSTART)
    target_compile_definitions(frank-c64 PRIVATE
        AUTOSTART_PATH="${C64_AUTOSTART}"
        AUTOSTART_DELAY_FRAMES=${C64_AUTOSTART_DELAY_FRAMES})
    message(STATUS "frank-c64: autostart ${C64_AUTOSTART} after ${C64_AUTOSTART_DELAY_FRAMES} frames")
endif()
if(C64_AUTOSTART_RUN)
    target_compile_definitions(frank-c64 PRIVATE AUTOSTART_RUN_FRAMES=${C64_AUTOSTART_RUN})
endif()
if(C64_AUTOSTART_FIRE)
    target_compile_definitions(frank-c64 PRIVATE AUTOSTART_FIRE=${C64_AUTOSTART_FIRE})
endif()

# -O3 for the emulator; type punning is common in emulators
target_compile_options(frank-c64 PRIVATE
    -O3 -ffunction-sections -fdata-sections -fno-strict-aliasing
    $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>
    $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>
)
# code core 1 runs from SRAM must not become calls to memcpy in flash
set_source_files_properties(src/rp2350/video.c src/rp2350/sid_core1.c
    PROPERTIES COMPILE_OPTIONS "-fno-tree-loop-distribute-patterns")

target_link_libraries(frank-c64
    pico_stdlib pico_multicore hardware_dma hardware_pio hardware_clocks hardware_flash
    frank_video frank_audio frank_storage frank_input
)

# frank-sdk: the platform, the console, the image
frank_firmware(frank-c64 NAME ${C64_IMAGE})

# The hot emulation path in SRAM: frank-sdk's linker script with the
# emulator's hunks (memmap_c64.ld, see there). Without it the whole
# emulator executes from XIP flash behind the 16 KB cache.
if(C64_SRAM_HOT_PATH)
    pico_set_linker_script(frank-c64 ${CMAKE_CURRENT_SOURCE_DIR}/memmap_c64.ld)
    set_property(TARGET frank-c64 APPEND PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/memmap_c64.ld)
    message(STATUS "frank-c64: hot emulation path in SRAM (memmap_c64.ld)")
endif()
