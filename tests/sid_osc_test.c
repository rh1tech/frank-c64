/*
 *  sid_osc_test.c - properties of the cycle-exact SID oscillator
 *
 *  FRANK C64 - Commodore 64 Emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Build and run:
 *      cc -O2 -o /tmp/sid_osc_test tests/sid_osc_test.c && /tmp/sid_osc_test
 *
 *  This tests src/sid_osc.h, which the renderer itself includes - not a
 *  copy of it. The point is the class of bug that hardware will not
 *  report: a mistyped LFSR tap still sounds like noise, and a sync edge
 *  on the wrong polarity still sounds like sync. Each check below fails
 *  for a different specific mistake, rather than restating the code.
 */

#include "../src/sid_osc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

static void check(int ok, const char *what)
{
    if (!ok) {
        printf("FAIL: %s\n", what);
        ++failures;
    }
}

/*
 * 1. The register is a maximal-length 23-bit LFSR.
 *
 * Period must be exactly 2^23 - 1. A wrong tap pair still cycles, but
 * over a shorter orbit - which is audible as a periodic "tone" buried in
 * the noise, and is the classic symptom of getting this wrong.
 */
static void test_period(void)
{
    uint32_t lfsr = SID_NOISE_SEED;
    uint32_t steps = 0;
    const uint32_t expect = (1u << 23) - 1u;

    do {
        lfsr = sid_noise_step(lfsr);
        ++steps;
        check(lfsr != 0, "LFSR reached the absorbing zero state");
        if (lfsr == 0) return;
    } while (lfsr != SID_NOISE_SEED && steps <= expect + 1);

    printf("  LFSR period: %u (expected %u)\n", steps, expect);
    check(steps == expect, "LFSR period is not maximal (2^23-1)");
}

/*
 * 2. Every one of the 2^23-1 states is visited exactly once.
 *
 * Stronger than the period check and catches a tap that happens to give
 * the right length by coincidence.
 */
static void test_state_coverage(void)
{
    unsigned char *seen = calloc(1u << 23, 1);
    uint32_t lfsr = SID_NOISE_SEED;
    uint32_t dupes = 0;

    if (!seen) { printf("FAIL: out of memory\n"); ++failures; return; }

    for (uint32_t i = 0; i < (1u << 23) - 1u; ++i) {
        if (seen[lfsr]) ++dupes;
        seen[lfsr] = 1;
        lfsr = sid_noise_step(lfsr);
    }
    check(dupes == 0, "LFSR revisits a state before completing its orbit");
    check(seen[0] == 0, "LFSR visits the zero state");
    free(seen);
}

/*
 * 3. The output taps.
 *
 * The low four bits must always be clear (the chip presents 8 bits into
 * a 12-bit field, then this port shifts to 16), and across a full orbit
 * every one of the 256 possible tap combinations must appear. A dropped
 * or duplicated tap shows up here as missing combinations.
 */
static void test_output_taps(void)
{
    unsigned char seen[256];
    uint32_t lfsr = SID_NOISE_SEED;
    uint32_t low_bits_set = 0;
    unsigned distinct = 0;

    memset(seen, 0, sizeof seen);

    for (uint32_t i = 0; i < (1u << 23) - 1u; ++i) {
        uint16_t out = sid_noise_output(lfsr);
        if (out & 0x00ffu) ++low_bits_set;
        seen[out >> 8] = 1;
        lfsr = sid_noise_step(lfsr);
    }
    for (unsigned i = 0; i < 256; ++i) distinct += seen[i];

    printf("  noise output: %u distinct top bytes, %u with low bits set\n",
           distinct, low_bits_set);
    check(low_bits_set == 0, "noise output has bits below the 8 tapped ones");
    check(distinct == 256, "noise output does not cover all 256 tap values");
}

/*
 * 4. Sync fires once per accumulator wrap, on the rising MSB edge.
 *
 * Counted over a long run at an awkward frequency so the wrap does not
 * land on a convenient boundary. Firing on both edges - the easy mistake
 * - doubles this count and would double the sync frequency.
 */
static void test_sync_edges(void)
{
    const uint32_t freq = 0x1234;
    const uint32_t clocks = 4000000;
    uint32_t acc = 0, edges = 0;

    for (uint32_t i = 0; i < clocks; ++i) {
        uint32_t prev = acc;
        acc = (acc + freq) & 0xffffffu;
        if (sid_sync_edge(prev, acc)) ++edges;
    }

    /* One rising MSB edge per full 24-bit wrap. */
    uint32_t expect = (uint32_t)(((uint64_t)freq * clocks) >> 24);
    printf("  sync edges: %u (expected ~%u)\n", edges, expect);
    check(edges == expect || edges == expect + 1, "sync edge count is wrong");
}

/*
 * 5. The noise register clocks off accumulator bit 19, so it shifts 16x
 *    more often than the oscillator wraps. This is what ties the noise
 *    spectrum to the voice frequency instead of to the sample rate.
 */
static void test_noise_clock_rate(void)
{
    const uint32_t freq = 0x1234;
    const uint32_t clocks = 4000000;
    uint32_t acc = 0, shifts = 0, wraps = 0;

    for (uint32_t i = 0; i < clocks; ++i) {
        uint32_t prev = acc;
        acc = (acc + freq) & 0xffffffu;
        if (sid_noise_clock_edge(prev, acc)) ++shifts;
        if (sid_sync_edge(prev, acc)) ++wraps;
    }

    printf("  noise shifts %u vs %u wraps (ratio %.2f, expected 16)\n",
           shifts, wraps, wraps ? (double)shifts / wraps : 0.0);
    check(wraps > 0 && shifts >= 15 * wraps && shifts <= 17 * wraps,
          "noise register does not clock at 16x the wrap rate");
}

/*
 * 6. Sync does not fire while the test bit holds the accumulator.
 *
 * Modelled the way the renderer does it: a held accumulator produces no
 * edges, so a synced pair stays silent rather than free-running.
 */
static void test_held_accumulator(void)
{
    uint32_t acc = 0x7fffff;      /* just below the MSB boundary */
    uint32_t edges = 0;

    for (uint32_t i = 0; i < 1000; ++i) {
        uint32_t prev = acc;      /* test bit set: no advance */
        if (sid_sync_edge(prev, acc)) ++edges;
    }
    check(edges == 0, "a held accumulator still produces sync edges");
}

int main(void)
{
    printf("SID oscillator primitives (src/sid_osc.h)\n");
    test_period();
    test_state_coverage();
    test_output_taps();
    test_sync_edges();
    test_noise_clock_rate();
    test_held_accumulator();

    if (failures) {
        printf("\n%d check(s) FAILED\n", failures);
        return 1;
    }
    printf("\nall checks passed\n");
    return 0;
}
