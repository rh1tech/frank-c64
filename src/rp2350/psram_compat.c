/*
 *  psram_compat.c - the Frodo sources' PSRAM allocator, on frank-sdk's heap
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Cartridge.cpp and gcr_alloc.cpp ask for PSRAM by name (psram_malloc:
 *  the EasyFlash's megabyte, the GCR disk's arena), through the C64_MALLOC
 *  macros of src/sysdeps.h. frank-sdk's heap is two dlmalloc spaces, SRAM
 *  and PSRAM, behind one malloc; these force the PSRAM side, and fall back
 *  to the ordinary heap on a board without PSRAM (a stock Pico 2 in an
 *  Olimex PICO-PC) so that a small cartridge still loads.
 */
#include <stdlib.h>

#include "frank/platform.h"

void *psram_malloc(size_t size) {
    void *p = frank_psram_size() ? frank_psram_malloc(size) : NULL;
    return p ? p : malloc(size);
}

void *psram_realloc(void *ptr, size_t size) {
    return realloc(ptr, size);
}

void psram_free(void *ptr) {
    free(ptr);
}
