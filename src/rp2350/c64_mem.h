/*
 *  c64_mem.h - the emulator's SRAM lent to the menus' 640x480 screen
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  The menus' screen is 300 KB, more than the SRAM has free. Its rows are
 *  the emulator's own SRAM instead, frank-idtech1's and frank-build's way:
 *  first the big arrays (EMU_BLOCK_BSS: the VIC's picture, the C64's RAM,
 *  the SID's queues), then the hot code (memmap_c64.ld's
 *  __emu_ram_text_start__..). c64_mem_out() puts the arrays aside in PSRAM
 *  and c64_mem_in() brings them back and loads the code again from the
 *  flash. Between the two nothing of the emulator may run: core 1's SID
 *  renderer is held off (video.c), and the menus call the emulator only
 *  once it is back (c64_ui.c).
 */
#ifndef C64_MEM_H
#define C64_MEM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* false: the two stretches hold less than a 640x480 screen (no menus) */
bool c64_mem_init(void);
bool c64_mem_ok(void);
/* row y (0..479) of the screen, 640 bytes; in SRAM, for the line interrupt */
uint8_t *c64_mem_row(int y);
/* the code stretch past the screen's rows (PIO HDMI's 640x480 tables) */
void *c64_mem_spare(size_t *n);

/* The emulator out of the way (core 1 held off, the arrays to PSRAM) and back */
bool c64_mem_out(void);
void c64_mem_in(void);
bool c64_mem_is_out(void);
/* the VIC's picture as it was put aside (384 x 272, the C64's colours) */
const uint8_t *c64_mem_pixels(void);

#ifdef __cplusplus
}
#endif

#endif /* C64_MEM_H */
