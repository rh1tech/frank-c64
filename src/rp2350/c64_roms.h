/*
 * frank-c64 — the C64's ROMs, read from the SD card (none is in the firmware)
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef C64_ROMS_H
#define C64_ROMS_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define C64_ROMS_DIR "/c64/roms"

/* In SRAM: the 6510 fetches from them all the time. The KERNAL and the drive's
 * ROM with Frodo's patches put in (c64_roms.c). */
extern uint8_t c64_rom_basic[0x2000];
extern uint8_t c64_rom_kernal[0x2000];
extern uint8_t c64_rom_char[0x1000];
extern const uint8_t *c64_rom_1541;   /* 16 KB */

/* The card is mounted: reads them. False: one that is needed is missing. */
bool c64_roms_load(void);
/* the files, for the screen that asks for them: "name - what", NULL last */
extern const char *const c64_roms_files[];

#ifdef __cplusplus
}
#endif

#endif
