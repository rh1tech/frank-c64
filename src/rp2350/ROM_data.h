/*
 *  ROM_data.h - Standalone ROM data for RP2350
 *
 *  FRANK C64 - Commodore 64 Emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  C64/1541 ROMs (C) Commodore Business Machines
 */

#ifndef ROM_DATA_H
#define ROM_DATA_H

#include <cstdint>
#include "pico.h"   // __aligned
#include "../board_config.h"

// ROM declarations (defined in ROM_data.cpp)
// Uses sizes from board_config.h
extern const uint8_t BuiltinBasicROM[BASIC_ROM_SIZE];
extern const uint8_t BuiltinCharROM[CHAR_ROM_SIZE];

// Unpatched KERNAL and 1541 ROMs. The port normally runs the pre-patched
// c64_fast_reset_rom / c64_1541_rom below, but processor-level 1541
// emulation needs a KERNAL *without* Frodo's IEC traps, so it rebuilds
// its ROM set from these. See build_1541_roms() in C64_rp2350.cpp.
extern const uint8_t BuiltinKernalROM[KERNAL_ROM_SIZE];
extern const uint8_t BuiltinDriveROM[DRIVE_ROM_SIZE];

#include "c64_1541.rom.h"
#include "c64_fast_reset.rom.h"

#endif // ROM_DATA_H
