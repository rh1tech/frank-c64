/*
 *  sid_osc.h - SID oscillator primitives, shared by the renderer and its test
 *
 *  FRANK C64 - Commodore 64 Emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  These four functions are the parts of the cycle-exact oscillator that
 *  are pure, exactly specified, and wrong in ways hardware will not tell
 *  you about. A noise LFSR with a mistyped tap still sounds like noise;
 *  a sync edge that fires on the falling edge instead of the rising one
 *  still sounds like sync. Both would pass "I listened to it".
 *
 *  So they live here rather than inline in SID_rp2350.cpp, and
 *  tests/sid_osc_test.c compiles this same header on the host and checks
 *  the properties that identify them uniquely - the LFSR's period, its
 *  tap positions, the edge polarity. See tests/README.md.
 */

#ifndef SID_OSC_H
#define SID_OSC_H

#include <stdint.h>

/* Power-on state of the noise shift register. Not arbitrary: 0 is an
 * absorbing state for this recurrence, so a zeroed register would give
 * silence forever. */
#define SID_NOISE_SEED 0x7ffff8u

/*
 * One step of the 23-bit Fibonacci LFSR that generates noise.
 * Taps at bits 22 and 17, which is what makes the period maximal.
 */
static inline uint32_t sid_noise_step(uint32_t lfsr)
{
    uint32_t bit0 = ((lfsr >> 22) ^ (lfsr >> 17)) & 1u;
    return ((lfsr << 1) | bit0) & 0x7fffffu;
}

/*
 * The eight bits the chip actually presents as the noise waveform,
 * pulled from fixed positions in the register. The result is 12-bit
 * with the low four bits clear; this port works in 16-bit waveform
 * units, hence the final shift.
 */
static inline uint16_t sid_noise_output(uint32_t lfsr)
{
    uint32_t v = ((lfsr & 0x400000u) >> 11) |
                 ((lfsr & 0x100000u) >> 10) |
                 ((lfsr & 0x010000u) >> 7)  |
                 ((lfsr & 0x002000u) >> 5)  |
                 ((lfsr & 0x000800u) >> 4)  |
                 ((lfsr & 0x000080u) >> 1)  |
                 ((lfsr & 0x000010u) << 1)  |
                 ((lfsr & 0x000004u) << 2);
    return (uint16_t)(v << 4);
}

/*
 * Hard sync fires on the RISING edge of the source oscillator's MSB -
 * once per accumulator wrap, not twice, and not on the falling edge.
 */
static inline int sid_sync_edge(uint32_t prev, uint32_t cur)
{
    return !(prev & 0x800000u) && (cur & 0x800000u);
}

/*
 * The noise register shifts when accumulator bit 19 rises, so the noise
 * rate tracks the voice frequency rather than the output sample rate.
 * Getting this from a per-sample pseudo-random source instead is the
 * single most audible thing the non-cycle-exact renderer does wrong.
 */
static inline int sid_noise_clock_edge(uint32_t prev, uint32_t cur)
{
    return !(prev & 0x080000u) && (cur & 0x080000u);
}

#endif /* SID_OSC_H */
