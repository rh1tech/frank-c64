/*
 *  ram_placement.h - SRAM residency for the hot emulation path
 *
 *  FRANK C64 - Commodore 64 Emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  The emulator otherwise executes and reads its data from XIP flash,
 *  which on this board is clocked at FLASH_MAX_FREQ_MHZ (66) behind an
 *  8 KB cache. The 6510 fetches most of its instruction stream out of
 *  the KERNAL and BASIC ROMs, so leaving those in flash puts a cache
 *  competitor in the hottest loop in the program.
 *
 *  Two mechanisms move things to SRAM, and they are split by what they
 *  are good at:
 *
 *    - Code: whole translation units, listed in memmap.ld. Uniformly
 *      hot, and per-file placement keeps Frodo's upstream sources
 *      unannotated and diffable.
 *
 *    - Data: named arrays, using EMU_RAM_DATA below. Object-file
 *      granularity is too coarse here - C64_rp2350.cpp carries both the
 *      8 KB KERNAL (hot) and the 16 KB 1541 drive ROM (never read while
 *      the drive CPU is not stepped), and SID_rp2350.cpp carries 64 KB
 *      of combined-waveform tables that most tunes never touch.
 *
 *  RP2040 gets neither. Its 256 KB is already 92% full.
 */

#ifndef RAM_PLACEMENT_H
#define RAM_PLACEMENT_H

#include "pico.h"

/*
 * SRAM_HOT_PATH is the A/B switch. It gates the data placement as well
 * as the linker script, because ".time_critical.*" is pulled into .data
 * by the *stock* SDK script too — so without this the ROMs stay resident
 * even in a build meant to represent "everything in flash", and an A/B
 * comparison silently measures only half the change.
 */
#ifndef SRAM_HOT_PATH
#define SRAM_HOT_PATH 1
#endif

#if PICO_RP2350 && SRAM_HOT_PATH
/*
 * ".time_critical.*" is pulled into .data by the linker script, so the
 * array is copied from flash to SRAM by crt0 before main() runs. Works
 * with the stock SDK script as well as our memmap.ld.
 */
#define EMU_RAM_DATA __attribute__((section(".time_critical.emu_data")))
#else
#define EMU_RAM_DATA
#endif

/*
 * The emulator's big arrays, gathered into one stretch of .bss
 * (memmap_c64.ld, __emu_bss_start__.. __emu_bss_end__): with the hot code
 * they are lent to the menus' 640x480 screen while the menus are shown, put
 * aside in PSRAM meanwhile (c64_mem.c). Only what nothing reads or writes
 * while the menus are up: core 0's emulation, core 1's SID renderer (held
 * off meanwhile), never an interrupt.
 */
#define EMU_BLOCK_BSS(name) __attribute__((section(".bss.emu_block." #name)))

#endif /* RAM_PLACEMENT_H */
