/*
 *  gcr_alloc.h - where the GCR-encoded disk lives
 *
 *  FRANK C64 - Commodore 64 Emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  GCRDisk encodes the whole disk up front: 370 bytes per sector, 683
 *  sectors on a 35-track D64, about 247 KB - and a .g64 can be more than
 *  twice that. On a desktop that is unremarkable. On an RP2350 whose
 *  emulator is already resident in SRAM it does not fit in the heap at
 *  all, and the allocation failure used to take the board down silently.
 *
 *  Every track is allocated together and freed together, which is the
 *  one shape a bump allocator handles perfectly. So on RP2350 this hands
 *  out slices of a PSRAM arena and throws the whole thing away at once;
 *  elsewhere it is new[]/delete[] and nothing changes.
 */

#ifndef GCR_ALLOC_H
#define GCR_ALLOC_H

#include <stddef.h>
#include <stdint.h>

/*
 * Returns nullptr if the disk will not fit. Callers must check - a null
 * here is an ordinary "this image is too big", not an assertion.
 */
uint8_t *gcr_alloc(size_t size);

/* Release one block. A no-op when the arena is in use. */
void gcr_release(uint8_t *p);

/* Release everything handed out since the last release_all. */
void gcr_release_all(void);

/*
 * Diagnostics, since none of this reaches a console on the C2 master:
 *   [0] backend: 1 = PSRAM arena, 2 = heap
 *   [1] arena size in bytes (0 for heap)
 *   [2] bytes currently handed out
 *   [3] high-water mark
 *   [4] allocations refused for want of room
 */
extern "C" {
extern uint32_t gcr_alloc_diag[5];
}

#endif /* GCR_ALLOC_H */
