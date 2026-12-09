/*
 * board_config.h - the emulated machine's constants and the picture's geometry
 *
 * FRANK C64 - Commodore 64 emulator for RP2350
 * Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Nothing about the board is here any more: pins, clocks, PSRAM, the video
 * output, the sound output and the inputs all come from frank-sdk (the
 * board file FRANK_BOARD selects, frank-sdk/boards/<id>.yaml). What stays is
 * what the Frodo core and the platform layer share: the C64's sizes and
 * timing, and how the VIC's 384x272 picture maps onto the 320x240 output.
 */
#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

#ifndef CPU_CLOCK_MHZ
#define CPU_CLOCK_MHZ FRANK_CPU_MHZ
#endif

//=============================================================================
// Commodore 64 Display Configuration
//=============================================================================

// C64 VIC-II display dimensions (from Frodo4): 0x180 x 0x110
#define C64_DISPLAY_WIDTH   384
#define C64_DISPLAY_HEIGHT  272

// The output: 320x240, shown 2x2 at 640x480 by frank-sdk's video driver
#define FB_WIDTH   320
#define FB_HEIGHT  240

// Border cropping offsets: the visible window into the VIC buffer. The C64's
// 320x200 text area then starts at visible (0, 35): Frodo draws it from
// x = 32 and raster line 0x33 = 51 of the 272-line buffer.
#define C64_CROP_LEFT   32
#define C64_CROP_TOP    16
#define C64_SCREEN_X    0
#define C64_SCREEN_Y    35

//=============================================================================
// C64 Memory Configuration
//=============================================================================

#define C64_RAM_SIZE        0x10000     // 64 KB main RAM
#define COLOR_RAM_SIZE      0x400       // 1 KB color RAM
#define BASIC_ROM_SIZE      0x2000      // 8 KB BASIC ROM
#define KERNAL_ROM_SIZE     0x2000      // 8 KB Kernal ROM
#define CHAR_ROM_SIZE       0x1000      // 4 KB Character ROM
#define DRIVE_RAM_SIZE      0x800       // 2 KB 1541 drive RAM
#define DRIVE_ROM_SIZE      0x4000      // 16 KB 1541 drive ROM

//=============================================================================
// C64 Timing Constants
//=============================================================================

#ifdef NTSC
#define C64_SCREEN_FREQ     60
#define C64_CYCLES_PER_LINE 65
#define C64_TOTAL_RASTERS   263
#define C64_CPU_FREQ        1022727     // ~1.02 MHz
#else
#define C64_SCREEN_FREQ     50
#define C64_CYCLES_PER_LINE 63
#define C64_TOTAL_RASTERS   312
#define C64_CPU_FREQ        985248      // ~0.985 MHz
#endif

#define C64_CYCLES_PER_FRAME (C64_CYCLES_PER_LINE * C64_TOTAL_RASTERS)

//=============================================================================
// Audio Configuration
//=============================================================================

// SID audio sample rate
#define SID_SAMPLE_RATE     44100

// Samples per PAL frame at that rate: 44100 / 50
#define SID_SAMPLES_PER_FRAME 882

#endif // BOARD_CONFIG_H
