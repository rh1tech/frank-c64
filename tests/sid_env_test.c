/*
 *  sid_env_test.c - SID envelope timings against the 6581 data sheet
 *
 *  FRANK C64 - Commodore 64 Emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Build and run:
 *      cc -O2 -o /tmp/sid_env_test tests/sid_env_test.c && /tmp/sid_env_test
 *
 *  This tests src/sid_env.h, which the renderer itself includes. The
 *  reference is external: the attack and decay/release times printed in
 *  the 6581 data sheet, one pair per ADSR value. That is worth more than
 *  any self-consistency check, because an envelope that is uniformly too
 *  fast or too slow still sounds like an envelope - it just makes every
 *  instrument wrong in the same direction, which is exactly the kind of
 *  thing nobody notices until they compare against real hardware.
 */

#include "../src/sid_env.h"

#include <stdio.h>
#include <stdlib.h>

#define SID_FREQ 985248.0      /* PAL */

static int failures;

static void check(int ok, const char *what)
{
    if (!ok) {
        printf("FAIL: %s\n", what);
        ++failures;
    }
}

/* 6581 data sheet, milliseconds. Attack 0->peak; decay/release peak->0. */
static const double ds_attack_ms[16] = {
    2, 8, 16, 24, 38, 56, 68, 80, 100, 250, 500, 800, 1000, 3000, 5000, 8000
};
static const double ds_decay_ms[16] = {
    6, 24, 48, 72, 114, 168, 204, 240, 300, 750, 1500, 2400, 3000, 9000, 15000, 24000
};

static double clocks_to_ms(double clocks) { return clocks * 1000.0 / SID_FREQ; }

/*
 * 1. Attack: gate on from silence, count clocks until the envelope
 *    reaches 255.
 */
static void test_attack_times(void)
{
    printf("\nAttack (gate on, 0 -> 255):\n");
    printf("  rate    measured     datasheet    error\n");

    for (unsigned r = 0; r < 16; ++r) {
        sid_env_t e;
        sid_env_reset(&e);
        sid_env_set_ad(&e, (uint8_t)(r << 4));      /* attack = r */
        sid_env_set_sr(&e, 0xf0);                   /* sustain = max */
        sid_env_gate(&e, 1);

        double clocks = 0;
        while (e.envelope < 255 && clocks < 60.0 * SID_FREQ) {
            sid_env_clock(&e);
            ++clocks;
        }
        double ms = clocks_to_ms(clocks);
        double err = (ms - ds_attack_ms[r]) / ds_attack_ms[r] * 100.0;
        printf("  %2u   %9.2f ms  %8.0f ms  %+6.1f%%\n",
               r, ms, ds_attack_ms[r], err);

        check(e.envelope == 255, "attack never reached full level");
        /* The periods are integers chosen to land near the data sheet,
         * so a few percent is the table, not the implementation. */
        check(err > -12.0 && err < 20.0, "attack time is off the data sheet");
    }
}

/*
 * 2. Decay/release: from full, gate off, count clocks to zero. The
 *    exponential divider is what makes this roughly three times the
 *    attack at the same rate; a linear decay would come out ~3x too
 *    fast and this is where that would show.
 */
static void test_release_times(void)
{
    printf("\nRelease (255 -> 0, exponential):\n");
    printf("  rate    measured     datasheet    error\n");

    for (unsigned r = 0; r < 16; ++r) {
        sid_env_t e;
        sid_env_reset(&e);
        sid_env_set_ad(&e, 0x00);
        sid_env_set_sr(&e, (uint8_t)(0xf0 | r));    /* sustain max, release r */
        sid_env_gate(&e, 1);
        while (e.envelope < 255) sid_env_clock(&e); /* charge up */
        sid_env_gate(&e, 0);

        double clocks = 0;
        while (e.envelope > 0 && clocks < 120.0 * SID_FREQ) {
            sid_env_clock(&e);
            ++clocks;
        }
        double ms = clocks_to_ms(clocks);
        double err = (ms - ds_decay_ms[r]) / ds_decay_ms[r] * 100.0;
        printf("  %2u   %9.2f ms  %8.0f ms  %+6.1f%%\n",
               r, ms, ds_decay_ms[r], err);

        check(e.envelope == 0, "release never reached zero");
        check(err > -20.0 && err < 25.0, "release time is off the data sheet");
    }
}

/*
 * 3. Decay stops at sustain and stays there - it must not creep to zero,
 *    which is what a missing sustain comparison sounds like: every held
 *    note fading out.
 */
static void test_sustain_holds(void)
{
    sid_env_t e;
    sid_env_reset(&e);
    sid_env_set_ad(&e, 0x00);
    sid_env_set_sr(&e, 0x80);           /* sustain = 8 -> 0x88 */
    sid_env_gate(&e, 1);
    while (e.envelope < 255) sid_env_clock(&e);

    for (long i = 0; i < 5L * (long)SID_FREQ; ++i) sid_env_clock(&e);

    printf("\nSustain: settled at %u after 5 s (expected %u)\n",
           e.envelope, 0x88);
    check(e.envelope == 0x88, "decay did not stop at the sustain level");
}

/*
 * 4. Release is exponential, not linear: the first half of the fall must
 *    take far less time than the second. Distinguishes a real curve from
 *    a straight line that happens to have the right total duration.
 */
static void test_release_is_exponential(void)
{
    sid_env_t e;
    sid_env_reset(&e);
    sid_env_set_ad(&e, 0x00);
    sid_env_set_sr(&e, 0xf8);           /* sustain max, release 8 */
    sid_env_gate(&e, 1);
    while (e.envelope < 255) sid_env_clock(&e);
    sid_env_gate(&e, 0);

    double first = 0, second = 0;
    while (e.envelope > 127) { sid_env_clock(&e); ++first; }
    while (e.envelope > 0)   { sid_env_clock(&e); ++second; }

    printf("Release shape: 255->127 took %.0f clocks, 127->0 took %.0f (ratio %.2f)\n",
           first, second, first > 0 ? second / first : 0.0);
    check(second > first * 2.0, "release is not exponential");
}

/*
 * 5. Retriggering mid-release attacks from where it is, not from zero.
 *    Restarting at zero puts a click on every retriggered note.
 */
static void test_retrigger_from_current_level(void)
{
    sid_env_t e;
    sid_env_reset(&e);
    sid_env_set_ad(&e, 0x44);
    sid_env_set_sr(&e, 0xf8);
    sid_env_gate(&e, 1);
    while (e.envelope < 255) sid_env_clock(&e);
    sid_env_gate(&e, 0);
    while (e.envelope > 100) sid_env_clock(&e);

    uint8_t before = e.envelope;
    sid_env_gate(&e, 1);
    sid_env_clock(&e);
    printf("Retrigger: released to %u, attack resumed at %u\n", before, e.envelope);
    check(e.envelope >= before, "retrigger restarted the attack from zero");
}

int main(void)
{
    printf("SID envelope generator (src/sid_env.h) vs the 6581 data sheet\n");
    test_attack_times();
    test_release_times();
    test_sustain_holds();
    test_release_is_exponential();
    test_retrigger_from_current_level();

    if (failures) {
        printf("\n%d check(s) FAILED\n", failures);
        return 1;
    }
    printf("\nall checks passed\n");
    return 0;
}
