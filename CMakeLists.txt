# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.2.0)
set(toolchainVersion 14_2_Rel1)
set(picotoolVersion 2.2.0)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================
cmake_minimum_required(VERSION 3.13)

# Build name
set(BUILD_NAME "frank-c64")

# Firmware version string (set by release.sh or manually)
set(FIRMWARE_VERSION "v1.05" CACHE STRING "Firmware version string")

# Set board to Pico 2 (RP2350)
set(PICO_BOARD pico2 CACHE STRING "Board type")

# Board configuration variant (M1, M2, C2, PC or Z0)
set(BOARD_VARIANT "M1" CACHE STRING "Board variant: M1, M2, C2, PC or Z0")

# FRANK Core 2: dual RP2350. This tree builds the master (U3, RP2350B);
# slave/ builds the other half. Both must be flashed.
#
# The stock pico2 board definition declares PICO_RP2350A 1, which caps
# NUM_BANK0_GPIOS at 30 and switches off PIO's movable GPIO window. The
# master drives the link on GPIO20..43, the WS2812 on GPIO46 and PSRAM CS
# on GPIO47, so it needs the B-package definition or those pins silently
# alias down into the 0..29 range — a link that looks wired and reads
# garbage.
if(BOARD_VARIANT STREQUAL "C2")
    set(PICO_BOARD_HEADER_DIRS ${CMAKE_CURRENT_LIST_DIR}/boards CACHE PATH "" FORCE)
    set(PICO_BOARD "frank_core2_master" CACHE STRING "Board type" FORCE)

    # Not choices on this board: HDMI is hardwired, and GPIO20..43 being
    # the link means there is no PS/2 header and no NES pad header, so USB
    # HID is the only input path.
    set(VIDEO_TYPE "HDMI" CACHE STRING "" FORCE)
    set(USB_HID_ENABLED ON CACHE BOOL "" FORCE)
    set(PS2_KEYBOARD_ENABLED OFF CACHE BOOL "" FORCE)

    # C2_LOCAL_SOUND=1 keeps the SID on the master. It is the A/B control
    # for the offload, which is otherwise on by default because it works
    # and is measurably better.
    #
    # Measured at 504 MHz on identical hardware, idle BASIC screen:
    #   local:     EMU 2.8 ms, SID bucket 523 us
    #   offloaded: EMU 2.5 ms, SID bucket 181 us  (the link exchange)
    # 342 us per frame recovered, ~12% of emulation work, at a cost of
    # one frame of audio latency.
    set(C2_LOCAL_SOUND "0" CACHE STRING "C2: render the SID locally instead of on the slave")
    if(NOT C2_LOCAL_SOUND)
        set(C2_SID_LINK ON)
    endif()
endif()

# Video output type (VGA or HDMI)
set(VIDEO_TYPE "VGA" CACHE STRING "Video output: VGA or HDMI")

# Audio output configuration (I2S or PWM)
set(AUDIO_TYPE "PWM" CACHE STRING "Audio output: I2S or PWM")

# CPU overclock configuration (252, 378, 428(VGA), 504 MHz)
set(CPU_SPEED "378" CACHE STRING "CPU speed: 252, 378, 428 (VGA only), 504 MHz")

# PSRAM speed configuration (84, 100, 133, 166 MHz target)
#set(PSRAM_SPEED "133" CACHE STRING "PSRAM max frequency in MHz: 84, 100, 133, 166")
set(FLASH_MAX_FREQ_MHZ "66")

if(VIDEO_TYPE STREQUAL "HDMI")
    set(VIDEO_HDMI ON)
elseif(VIDEO_TYPE STREQUAL "VGA")
    set(VIDEO_VGA ON)
endif()

if(PICO_BOARD STREQUAL "pico")
    if(BOARD_VARIANT STREQUAL "M1")
        SET(BUILD_NAME "m1p1-${BUILD_NAME}")
    elseif(BOARD_VARIANT STREQUAL "PC")
        SET(BUILD_NAME "PCp1-${BUILD_NAME}")
    elseif(BOARD_VARIANT STREQUAL "Z0")
        SET(BUILD_NAME "z0p1-${BUILD_NAME}")
    else()  # M2
        SET(BUILD_NAME "m2p1-${BUILD_NAME}")
    endif()
else()
    if(BOARD_VARIANT STREQUAL "M1")
        SET(BUILD_NAME "m1p2-${BUILD_NAME}")
    elseif(BOARD_VARIANT STREQUAL "PC")
        SET(BUILD_NAME "PCp2-${BUILD_NAME}")
    elseif(BOARD_VARIANT STREQUAL "Z0")
        SET(BUILD_NAME "z0p2-${BUILD_NAME}")
    elseif(BOARD_VARIANT STREQUAL "C2")
        SET(BUILD_NAME "c2m-${BUILD_NAME}")   # "c2m" = Core 2 master half
    else()  # M2
        SET(BUILD_NAME "m2p2-${BUILD_NAME}")
    endif()
endif()

IF(VIDEO_VGA)
    SET(BUILD_NAME "${BUILD_NAME}-VGA")
endif ()
IF(VIDEO_HDMI)
    SET(BUILD_NAME "${BUILD_NAME}-HDMI")
endif ()

if(PICO_BOARD STREQUAL "pico")

    SET(BUILD_NAME "${BUILD_NAME}-${CPU_SPEED}MHz-${AUDIO_TYPE}-${FIRMWARE_VERSION}")
else()
    if (PSRAM_SPEED)
        SET(BUILD_NAME "${BUILD_NAME}-${CPU_SPEED}MHz-F${FLASH_MAX_FREQ_MHZ}-P${PSRAM_SPEED}-${AUDIO_TYPE}-${FIRMWARE_VERSION}")
    else()
        SET(BUILD_NAME "${BUILD_NAME}-${CPU_SPEED}MHz-F${FLASH_MAX_FREQ_MHZ}-${AUDIO_TYPE}-${FIRMWARE_VERSION}")
    endif()
endif()

# CPU voltage selection based on speed
if(CPU_SPEED GREATER_EQUAL 504)
    set(CPU_VOLTAGE "VREG_VOLTAGE_1_65")
elseif(CPU_SPEED GREATER_EQUAL 378)
    set(CPU_VOLTAGE "VREG_VOLTAGE_1_60")
else()
    set(CPU_VOLTAGE "VREG_VOLTAGE_1_50")
endif()

# I2S Audio pin configuration based on board variant
if(BOARD_VARIANT STREQUAL "M1")
    set(I2S_DATA_PIN "26")
    set(I2S_CLOCK_PIN_BASE "27")
    set(PWM_RIGHT_PIN "26")
    set(PWM_LEFT_PIN "27")
elseif(BOARD_VARIANT STREQUAL "PC")
    set(PWM_RIGHT_PIN "27")
    set(PWM_LEFT_PIN "28")
elseif(BOARD_VARIANT STREQUAL "Z0")
    set(I2S_DATA_PIN "10")
    set(I2S_CLOCK_PIN_BASE "11")
    set(PWM_RIGHT_PIN "10")
    set(PWM_LEFT_PIN "11")
else()  # M2
    set(I2S_DATA_PIN "9")
    set(I2S_CLOCK_PIN_BASE "10")
    set(PWM_RIGHT_PIN "10")
    set(PWM_LEFT_PIN "11")
endif()

# USB HID Host support (keyboard and gamepad via USB)
# When enabled, USB CDC stdio is disabled!
option(USB_HID_ENABLED "Enable USB HID Host for keyboard/gamepad" ON)

# PS/2 keyboard support toggle
option(PS2_KEYBOARD_ENABLED "Enable PS/2 keyboard input" ON)

# Verbose debug logging toggle
option(DEBUG_LOGS_ENABLED "Enable verbose debug logging" OFF)

# Per-subsystem frame profiler. Prints one line per second and draws an
# overlay on the emulated screen. Needs a console: pair with
# -DUSB_HID_ENABLED=OFF (CDC) or -DUART_ENABLED=ON.
option(PROFILE "Enable the per-subsystem frame profiler" OFF)

# Processor-level 1541 emulation: run the drive's own 6502 against the
# GCR image instead of trapping the KERNAL's IEC routines. It is what
# fastloaders and copy protection talk to, and it costs real frame time,
# so it is opt-in and wants measuring per board before it goes on by
# default. Both emulation cores support it; see docs/KNOWN_ISSUES.md.
option(EMUL_1541_PROC "Emulate the 1541 drive CPU (needed for fastloaders)" OFF)

# Unattended benchmark hooks. The disk browser needs F10 on a physical
# keyboard, so without these a scripted measurement can only ever profile
# the BASIC prompt — which is a far lighter workload than a real game.
#
#   -DAUTOSTART=/c64/TURRI2D0.D64   load this file a couple of seconds in
#   -DAUTOSTART_RUN=400             then type RUN at this frame (D64 needs it:
#                                   LOAD"*",8,1 fills the 10-byte keyboard
#                                   buffer exactly, leaving no room for RUN)
#   -DAUTOSTART_FIRE=900            after N frames, pulse fire + SPACE and,
#                                   on the opposite phase, RETURN - enough
#                                   to get past title screens and the
#                                   trainer menus cracked disks add
set(AUTOSTART "" CACHE STRING "Path on SD to load automatically at boot")
set(AUTOSTART_RUN "" CACHE STRING "Frame at which to type RUN")
set(AUTOSTART_FIRE "" CACHE STRING "Pulse joystick fire after this many frames")
set(AUTOSTART_DELAY_FRAMES "150" CACHE STRING "Frames to wait before autostarting")
# debug line (to connect other pico for this)
option(UART_ENABLED "Enable USB HID Host for keyboard/gamepad" OFF)

# Accurate mode: cycle-exact CPU, VIC-II, CIAs and 1541 (Frodo SC).
#
# This is what raster splits, FLI, sprite multiplexers and most
# fastloaders need - line-based emulation cannot express an effect that
# changes a VIC register partway through a raster line.
#
# C2 only, and gated rather than default because it costs several times
# Frodo Lite. The headroom is there on that board: measured emulation
# work at 504 MHz is 2.5 ms of a 20 ms frame (docs/PERFORMANCE.md), so
# roughly 7x. Other boards keep Lite.
#
# FRODO_SC changes class layouts across CPUC64.h, VIC.h, CIA.h, VIA.h and
# CPU1541.h, so the source swap below is all-or-nothing - mixing an SC
# object with a Lite one gives silent memory corruption, not a link error.
option(ACCURATE "Cycle-accurate emulation (Frodo SC). C2 only." OFF)

if(ACCURATE AND NOT BOARD_VARIANT STREQUAL "C2")
    message(FATAL_ERROR
        "ACCURATE=ON is supported on BOARD_VARIANT=C2 only. Other boards "
        "do not have the frame budget for cycle-accurate emulation.")
endif()

message(STATUS "FRANK C64 - Commodore 64 Emulator (Frodo4) for RP2040/RP2350")
if (PSRAM_SPEED)
    message(STATUS "Board: ${BOARD_VARIANT}, CPU: ${CPU_SPEED} MHz, PSRAM: ${PSRAM_SPEED} MHz, Voltage: ${CPU_VOLTAGE}")
else()
    message(STATUS "Board: ${BOARD_VARIANT}, CPU: ${CPU_SPEED} MHz, PSRAM: N/A, Voltage: ${CPU_VOLTAGE}")
endif()
message(STATUS "I2S Audio: DATA=${I2S_DATA_PIN}, CLK_BASE=${I2S_CLOCK_PIN_BASE}")

include(pico_sdk_import.cmake)

set(OUTPUT_DIR "${CMAKE_SOURCE_DIR}/bin/${CMAKE_BUILD_TYPE}")

# The UF2 lands here, and release.sh collects it from here. Note this is
# genuinely the *archive* directory, not a typo: pico_add_extra_outputs
# derives the UF2 path from the target's ARCHIVE_OUTPUT_DIRECTORY
# (pico-sdk tools/CMakeLists.txt:578), so moving this moves the release
# artifacts with it.
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${OUTPUT_DIR}")

# Static libraries, however, must NOT be shared between build
# directories. They used to land in ${OUTPUT_DIR} too, so configuring a
# second variant and building it overwrote libdrivers.a and libps2kbd.a
# in place, and the next build of the first variant linked against the
# *other* board's drivers. It surfaces as a pile of undefined references
# to psram_init and graphics_* — a link error with nothing to do with
# the change being built. With two halves to build for C2 this would
# happen constantly.
#
# Applied per-target below, once each library exists, so the executable
# keeps the shared directory the SDK wants for the UF2.
set(EMU_LIB_DIR "${CMAKE_BINARY_DIR}/lib")

function(frank_keep_archive_local)
    foreach(tgt ${ARGN})
        if(TARGET ${tgt})
            set_target_properties(${tgt} PROPERTIES
                ARCHIVE_OUTPUT_DIRECTORY "${EMU_LIB_DIR}")
        endif()
    endforeach()
endfunction()

# Let a failed allocation return NULL, the way standard malloc does.
#
# The SDK defaults PICO_MALLOC_PANIC to 1, which makes check_alloc() call
# panic() - and panic() on a board whose USB is a HID host is a
# breakpoint nobody sees: the emulator stops mid-frame with the last
# picture still on screen. It even defeats new(std::nothrow), because the
# panic happens inside malloc before nothrow-new can test the result.
#
# It must be set at DIRECTORY scope and before pico_sdk_init(), since
# pico_malloc is a separate target that target_compile_definitions on the
# firmware does not reach.
add_compile_definitions(PICO_MALLOC_PANIC=0)

project(${BUILD_NAME} C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)

pico_sdk_init()

# Copy driver subdirectories from murmapple structure
add_subdirectory(drivers/fatfs)
add_subdirectory(drivers/sdcard)
add_subdirectory(drivers/usbhid)

# The PS/2 keyboard and NES pad headers do not exist on C2 — those GPIOs
# are the inter-processor link — and the PS/2 driver would want a PIO
# instance the link needs, since bus B reaches GPIO39 and only an
# instance given the upper GPIO window can address it.
if(PS2_KEYBOARD_ENABLED)
    add_subdirectory(drivers/ps2kbd)
endif()

if(BOARD_VARIANT STREQUAL "C2")
    set(NESPAD_ENABLED OFF)
else()
    set(NESPAD_ENABLED ON)
endif()

# The inter-processor link, C2 only. slave/CMakeLists.txt links the same
# library, which is what stops the wire protocol drifting between halves.
if(C2_SID_LINK)
    add_subdirectory(link)
endif()

# Collect driver sources based on configuration
set(DRIVER_SOURCES
    drivers/audio.c
)

if(NESPAD_ENABLED)
    list(APPEND DRIVER_SOURCES drivers/nespad/nespad.c)
endif()

if (PSRAM_SPEED)
    list(APPEND DRIVER_SOURCES
        drivers/psram_init.c
        drivers/psram_allocator.c
    )
endif()

if (VIDEO_HDMI)
    list(APPEND DRIVER_SOURCES drivers/HDMI.c)
endif()

if (VIDEO_VGA)
    list(APPEND DRIVER_SOURCES drivers/vga.c)
endif()

# Create a library for drivers
add_library(drivers ${DRIVER_SOURCES})

# Every static library in the build keeps its archive inside the build
# tree; only the executable's artifacts are shared. See EMU_LIB_DIR.
frank_keep_archive_local(drivers ps2kbd fatfs sdcard usbhid link)

# Generate PIO header for audio I2S (must be after add_library)
pico_generate_pio_header(drivers ${CMAKE_CURRENT_LIST_DIR}/drivers/audio_i2s.pio)

target_include_directories(drivers PUBLIC drivers drivers/nespad src ${CMAKE_CURRENT_BINARY_DIR})
target_compile_definitions(drivers PRIVATE
    BOARD_${BOARD_VARIANT}
    I2S_DATA_PIN=${I2S_DATA_PIN}
    I2S_CLOCK_PIN_BASE=${I2S_CLOCK_PIN_BASE}
)
# The scan-out cost instrument in HDMI.c. PROFILE_ENABLED is set on the
# executable target, which does not reach this library - drivers is its
# own archive.
if(PROFILE)
    target_compile_definitions(drivers PRIVATE HDMI_PROFILE=1)
endif()
if (PSRAM_SPEED)
    target_compile_definitions(drivers PRIVATE PSRAM_MAX_FREQ_MHZ=${PSRAM_SPEED})
endif()
if(DEBUG_LOGS_ENABLED)
    target_compile_definitions(drivers PRIVATE ENABLE_DEBUG_LOGS=1)
else()
    target_compile_definitions(drivers PRIVATE ENABLE_DEBUG_LOGS=0)
endif()
target_link_libraries(drivers
    pico_stdlib
    hardware_dma
    hardware_pio
    hardware_spi
    hardware_clocks
    hardware_irq
    hardware_pwm
)

# The emulated chips, in one of two mutually exclusive flavours.
#
# All-or-nothing: FRODO_SC changes the layout of MOS6510, MOS6569,
# MOS6526, MOS6522 and MOS6502_1541, so an SC object linked against a
# Lite one would agree on symbol names and disagree on offsets - silent
# corruption rather than a link error.
if(ACCURATE)
    set(EMU_CORE_SOURCES
        src/CPUC64_SC.cpp
        src/VIC_SC.cpp
        src/CIA_SC.cpp
        src/CPU1541_SC.cpp
        src/VIA_SC.cpp
        # The 6502 opcode and addressing-mode tables. Only the per-cycle
        # interpreter needs them - CPU_emulline.h decodes inline - which
        # is why this file has never been in the build before.
        src/CPU_common.cpp
    )
    message(STATUS "Emulation: Frodo SC (cycle-accurate)")
else()
    set(EMU_CORE_SOURCES
        src/CPUC64.cpp
        src/VIC.cpp
        src/CIA.cpp
        src/CPU1541.cpp
        src/VIA.cpp
    )
endif()

# C2-only sources: the master's half of the SID seam. On every other
# board these do not exist and SID_rp2350.cpp's DigitalRenderer is used
# unchanged.
set(C2_SOURCES "")
if(C2_SID_LINK)
    list(APPEND C2_SOURCES
        src/rp2350/link_master.c
        src/rp2350/sid_link.cpp
    )
endif()

# Frodo4 C64 Emulator sources
add_executable(${BUILD_NAME}
    # RP2350 Platform layer
    src/rp2350/main_rp2350.c
    src/rp2350/Display_rp2350.cpp
    src/rp2350/C64_rp2350.cpp
    src/rp2350/gcr_alloc.cpp
    src/rp2350/Prefs_rp2350.cpp
    src/rp2350/ROM_data.cpp
    src/rp2350/sid_i2s.cpp
    src/rp2350/SID_rp2350.cpp
    src/rp2350/input_rp2350.cpp
    src/rp2350/disk_loader.c
    src/rp2350/disk_ui.c
    src/rp2350/startscreen.c
    src/rp2350/fatfs_stdio.c
    src/rp2350/profile.c
    ${C2_SOURCES}

    # Frodo4 emulator core (C++) - full emulation
    # src/SID.cpp  # Replaced by SID_rp2350.cpp (uses I2S instead of SDL)
    ${EMU_CORE_SOURCES}
    src/IEC.cpp
    src/Cartridge.cpp
    src/REU.cpp
    src/rp2350/Tape_stub.cpp  # Stub implementation for RP2350
    src/1541d64.cpp
    # src/1541t64.cpp  # Disabled for RP2350 (T64 tape archives not supported)
    src/1541gcr.cpp
    # src/1541fs.cpp   # Disabled for RP2350 (filesystem drive not supported)
)

if (PICO_BOARD STREQUAL "pico")
    pico_define_boot_stage2(slower_boot2 ${PICO_DEFAULT_BOOT_STAGE2_FILE})
    target_compile_definitions(slower_boot2 PRIVATE PICO_FLASH_SPI_CLKDIV=4)
    pico_set_boot_stage2(${BUILD_NAME} slower_boot2)
endif()

# FRODO_SC must reach every translation unit that sees the chip headers,
# not just the emulator core: it changes class layouts, so a file that
# includes CPUC64.h without it disagrees about member offsets.
if(ACCURATE)
    target_compile_definitions(${BUILD_NAME} PRIVATE FRODO_SC=1)
    message(STATUS "Using Frodo SC (cycle-accurate emulation)")
else()
    message(STATUS "Using Frodo Lite (line-based emulation)")
endif()

target_include_directories(${BUILD_NAME} PRIVATE
    src
    src/rp2350
    drivers
)

# Stack size.
#
# The SDK defaults to 2 KB per core while SCRATCH_X and SCRATCH_Y are
# 4 KB each, so half of each is simply unused. That matters here because
# pico_runtime_init installs an MPU stack guard at __StackBottom: an
# overflow is not a silent corruption but a fault, and it surfaces at the
# *prologue* of whichever function happened to push next — which reads
# like a wild jump into that function rather than like a stack problem.
#
# Frodo's per-line call chain (run loop -> chip EmulateLine -> renderer)
# plus a profiling build's snprintf is deep enough to matter.
set(STACK_SIZE "0x1000" CACHE STRING "Per-core stack size in bytes")
target_compile_definitions(${BUILD_NAME} PRIVATE
    PICO_STACK_SIZE=${STACK_SIZE}
    PICO_CORE1_STACK_SIZE=${STACK_SIZE}
)

target_compile_definitions(${BUILD_NAME} PRIVATE
    BOARD_${BOARD_VARIANT}
    CPU_CLOCK_MHZ=${CPU_SPEED}
    CPU_VOLTAGE=${CPU_VOLTAGE}
    FLASH_MAX_FREQ_MHZ=${FLASH_MAX_FREQ_MHZ}
    FIRMWARE_VERSION="${FIRMWARE_VERSION}"
    # RP2350 platform flag
    FRODO_RP2350=1
)
if (PSRAM_SPEED)
    target_compile_definitions(${BUILD_NAME} PRIVATE PSRAM_MAX_FREQ_MHZ=${PSRAM_SPEED})
endif()

if(AUDIO_TYPE STREQUAL "I2S")
    target_compile_definitions(${BUILD_NAME} PRIVATE
        # Disable SDL and GTK
        # I2S Audio configuration
        # NOTE: HDMI uses PIO1, PS/2 uses PIO0 SM0 (claimed dynamically)
        # So I2S uses PIO0 SM2 (claimed statically before PS/2 init)
        PICO_AUDIO_I2S_PIO=0
        PICO_AUDIO_I2S_STATE_MACHINE=2
        PICO_AUDIO_I2S_DMA_IRQ=1
        PICO_AUDIO_I2S_DMA_CHANNEL=6
        PICO_AUDIO_I2S_DATA_PIN=${I2S_DATA_PIN}
        PICO_AUDIO_I2S_CLOCK_PIN_BASE=${I2S_CLOCK_PIN_BASE}
    )
    target_compile_definitions(drivers PRIVATE FEATURE_AUDIO_I2S=1)
elseif(AUDIO_TYPE STREQUAL "PWM")
    target_compile_definitions(${BUILD_NAME} PRIVATE FEATURE_AUDIO_PWM=1)
    target_compile_definitions(drivers PRIVATE FEATURE_AUDIO_PWM=1)
endif()

if (VIDEO_HDMI)
    target_compile_definitions(${BUILD_NAME} PRIVATE
        VIDEO_HDMI
        VIDEO=HDMI
    )
endif()
if (VIDEO_VGA)
    target_compile_definitions(${BUILD_NAME} PRIVATE
        VIDEO_VGA
        VIDEO=VGA
    )
endif()

if(PS2_KEYBOARD_ENABLED)
    target_compile_definitions(${BUILD_NAME} PRIVATE ENABLE_PS2_KEYBOARD=1)
else()
    target_compile_definitions(${BUILD_NAME} PRIVATE ENABLE_PS2_KEYBOARD=0)
endif()

if(NESPAD_ENABLED)
    target_compile_definitions(${BUILD_NAME} PRIVATE ENABLE_NESPAD=1)
else()
    target_compile_definitions(${BUILD_NAME} PRIVATE ENABLE_NESPAD=0)
endif()

if(DEBUG_LOGS_ENABLED)
    target_compile_definitions(${BUILD_NAME} PRIVATE ENABLE_DEBUG_LOGS=1)
else()
    target_compile_definitions(${BUILD_NAME} PRIVATE ENABLE_DEBUG_LOGS=0)
endif()

if(AUTOSTART)
    target_compile_definitions(${BUILD_NAME} PRIVATE
        AUTOSTART_PATH="${AUTOSTART}"
        AUTOSTART_DELAY_FRAMES=${AUTOSTART_DELAY_FRAMES})
    message(STATUS "Autostart: ${AUTOSTART} after ${AUTOSTART_DELAY_FRAMES} frames")
endif()
if(AUTOSTART_RUN)
    target_compile_definitions(${BUILD_NAME} PRIVATE AUTOSTART_RUN_FRAMES=${AUTOSTART_RUN})
    message(STATUS "Autostart: RUN at frame ${AUTOSTART_RUN}")
endif()
if(AUTOSTART_FIRE)
    target_compile_definitions(${BUILD_NAME} PRIVATE AUTOSTART_FIRE=${AUTOSTART_FIRE})
    message(STATUS "Autostart: pulsing fire after frame ${AUTOSTART_FIRE}")
endif()

if(EMUL_1541_PROC)
    target_compile_definitions(${BUILD_NAME} PRIVATE EMUL_1541_PROC=1)
else()
    target_compile_definitions(${BUILD_NAME} PRIVATE EMUL_1541_PROC=0)
endif()

if(PROFILE)
    target_compile_definitions(${BUILD_NAME} PRIVATE PROFILE_ENABLED=1)
    if(USB_HID_ENABLED AND NOT UART_ENABLED)
        message(WARNING
            "PROFILE is on but USB HID owns the USB port and UART is off — "
            "the profiler has no console. Add -DUSB_HID_ENABLED=OFF or -DUART_ENABLED=ON.")
    endif()
    message(STATUS "Frame profiler ENABLED")
else()
    target_compile_definitions(${BUILD_NAME} PRIVATE PROFILE_ENABLED=0)
endif()

# Optimization for maximum performance on RP2350
# -O3: Maximum optimization including loop vectorization
# -ffunction-sections -fdata-sections: Allow linker to remove unused code
# -fno-strict-aliasing: Allow type punning (common in emulators)
target_compile_options(${BUILD_NAME} PRIVATE
    -O3
    -ffunction-sections
    -fdata-sections
    -fno-strict-aliasing
    -fno-exceptions
    -fno-rtti
)

target_link_libraries(${BUILD_NAME}
    pico_stdlib
    pico_multicore
    hardware_dma
    hardware_pio
    hardware_clocks
    hardware_vreg
    hardware_spi
    drivers
    sdcard
    fatfs
    usbhid
)

if(PS2_KEYBOARD_ENABLED)
    target_link_libraries(${BUILD_NAME} ps2kbd)
endif()

if(C2_SID_LINK)
    target_link_libraries(${BUILD_NAME} link)
    target_compile_definitions(${BUILD_NAME} PRIVATE C2_SID_LINK=1)
    # Debug knob: compile and link the link code but never bring it up.
    # Separates "the new code is present" from "the new code ran", which
    # is the first split worth making when the master stops booting.
    if(C2_LINK_NO_INIT)
        target_compile_definitions(${BUILD_NAME} PRIVATE C2_LINK_NO_INIT=1)
        message(STATUS "C2: link built but NOT initialised (debug)")
    endif()
    message(STATUS "C2: SID offloaded to the slave (build slave/ too)")
elseif(BOARD_VARIANT STREQUAL "C2")
    message(STATUS "C2: C2_LOCAL_SOUND — SID stays on the master")
endif()

# USB CDC stdio: enabled for debugging, but disabled when USB HID is enabled
# (USB port can only be Host OR Device, not both)
if(USB_HID_ENABLED)
    pico_enable_stdio_usb(${BUILD_NAME} 0)
    message(STATUS "USB CDC stdio disabled (USB HID Host is enabled)")
else()
    pico_enable_stdio_usb(${BUILD_NAME} 1)
    # NOTE: Do NOT explicitly link tinyusb_device - pico_enable_stdio_usb handles it
    # Explicit linking causes "CDC not enabled" warning and breaks USB Serial!
    message(STATUS "USB CDC stdio ENABLED (USB HID Host is disabled)")
endif()
if(UART_ENABLED)
    pico_enable_stdio_uart(${BUILD_NAME} 1)
else()
    pico_enable_stdio_uart(${BUILD_NAME} 0)
endif()

# Create UF2 output
pico_add_extra_outputs(${BUILD_NAME})

target_link_options(${BUILD_NAME} PRIVATE -Xlinker --print-memory-usage --data-sections)

# Relocate the hot emulation path into SRAM.
#
# Without this the whole emulator executes from XIP flash at
# FLASH_MAX_FREQ_MHZ behind an 8 KB cache, while a third of SRAM sits
# unused. memmap.ld is the SDK's rp2350 memmap_default.ld plus three
# marked hunks; see the comments there and in src/rp2350/ram_placement.h.
#
# RP2040 keeps the stock script: at 92% SRAM used it has nowhere to put
# this, and its linker script is a different file anyway.
# Relocate the hot emulation path into SRAM.
#
# Worth a measured 14% (docs/PERFORMANCE.md) - real, though a tuning win
# rather than the transformation it was predicted to be.
#
# It was briefly defaulted OFF over an intermittent hard fault attributed
# to it. That attribution did not survive re-testing: the fault does not
# reproduce in any configuration, including the exact one that failed,
# and the board has since run for well over half an hour at 504 MHz with
# this on. See docs/KNOWN_ISSUES.md for the full retraction.
#
# -DSRAM_HOT_PATH=OFF reverts to the stock SDK script if it is ever
# suspected again.
option(SRAM_HOT_PATH "Relocate the hot emulation path into SRAM" ON)

if(SRAM_HOT_PATH)
    target_compile_definitions(${BUILD_NAME} PRIVATE SRAM_HOT_PATH=1)
else()
    target_compile_definitions(${BUILD_NAME} PRIVATE SRAM_HOT_PATH=0)
endif()

if(NOT PICO_BOARD STREQUAL "pico" AND SRAM_HOT_PATH)
    pico_set_linker_script(${BUILD_NAME} ${CMAKE_CURRENT_LIST_DIR}/memmap.ld)
    message(STATUS "Hot emulation path relocated to SRAM (memmap.ld)")
elseif(NOT PICO_BOARD STREQUAL "pico")
    message(STATUS "Hot emulation path left in XIP flash (SRAM_HOT_PATH=OFF)")
endif()
