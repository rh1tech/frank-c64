/*
 *  gcr_alloc.cpp - PSRAM arena for the GCR-encoded disk (RP2350)
 *
 *  FRANK C64 - Commodore 64 Emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  See src/gcr_alloc.h for why this exists.
 */

#include "../gcr_alloc.h"

#include <cstring>
#include <cstdlib>
#include <new>

#ifdef PSRAM_MAX_FREQ_MHZ
extern "C" {
void *psram_malloc(size_t size);   /* psram_compat.c */
}
#endif

extern "C" {
uint32_t gcr_alloc_diag[5];
}

/*
 * Big enough for the worst case that can actually be mounted: a 40-track
 * D64 GCR-encodes to about 284 KB, and a .g64 stores raw track data that
 * can reach roughly 660 KB across 84 halftracks. 768 KB covers both with
 * room to spare, and it is a tenth of the 8 MB part.
 */
static constexpr size_t GCR_ARENA_SIZE = 768u * 1024u;

static uint8_t *arena;        // nullptr until the first mount
static size_t arena_used;
static bool arena_unusable;   // PSRAM absent or not answering

/*
 * Claim the arena on first use rather than at boot.
 *
 * psram_malloc never gives memory back, so taking 768 KB unconditionally
 * would tax every build - including the overwhelming majority that never
 * turn on processor-level 1541 emulation and never mount a GCR image.
 */
static bool ensure_arena()
{
#ifdef PSRAM_MAX_FREQ_MHZ
    if (arena != nullptr) {
        return true;
    }
    if (arena_unusable) {
        return false;
    }

    arena = (uint8_t *)psram_malloc(GCR_ARENA_SIZE);
    if (arena == nullptr) {
        arena_unusable = true;
        return false;
    }

    /* Prove it before trusting it. An uninitialised or absent PSRAM
     * still returns an address and still accepts writes - it just does
     * not remember them, and a disk image silently decoded from
     * whatever the bus floated to is far worse than a failed mount. */
    static const uint8_t pattern[8] = { 0xc6, 0x4d, 0x15, 0x41,
                                        0x00, 0xff, 0xa5, 0x5a };
    volatile uint8_t *probe = arena;
    for (unsigned i = 0; i < sizeof pattern; ++i) {
        probe[i] = pattern[i];
    }
    __asm__ volatile ("" ::: "memory");
    for (unsigned i = 0; i < sizeof pattern; ++i) {
        if (probe[i] != pattern[i]) {
            arena = nullptr;
            arena_unusable = true;
            return false;
        }
    }

    arena_used = 0;
    gcr_alloc_diag[0] = 1;
    gcr_alloc_diag[1] = GCR_ARENA_SIZE;
    return true;
#else
    return false;
#endif
}

uint8_t *gcr_alloc(size_t size)
{
    if (ensure_arena()) {
        size_t aligned = (size + 3u) & ~(size_t)3u;
        if (arena_used + aligned > GCR_ARENA_SIZE) {
            gcr_alloc_diag[4] += 1;
            return nullptr;
        }
        uint8_t *p = arena + arena_used;
        arena_used += aligned;
        gcr_alloc_diag[2] = (uint32_t)arena_used;
        if (arena_used > gcr_alloc_diag[3]) {
            gcr_alloc_diag[3] = (uint32_t)arena_used;
        }
        return p;
    }

    /* No PSRAM: the old behaviour, which fits only on a build with the
     * hot path left in flash. Still nothrow - the caller checks. */
    gcr_alloc_diag[0] = 2;
    uint8_t *p = new(std::nothrow) uint8_t[size];
    if (p == nullptr) {
        gcr_alloc_diag[4] += 1;
    }
    return p;
}

void gcr_release(uint8_t *p)
{
    if (p == nullptr) {
        return;
    }
    if (arena != nullptr && p >= arena && p < arena + GCR_ARENA_SIZE) {
        return;                  // the arena frees as a whole
    }
    delete[] p;
}

void gcr_release_all(void)
{
    arena_used = 0;
    gcr_alloc_diag[2] = 0;
}
