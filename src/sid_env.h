/*
 *  sid_env.h - the SID envelope generator, clocked like the chip
 *
 *  FRANK C64 - Commodore 64 Emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  The renderer's original envelope is a fixed-point level with a
 *  per-output-sample increment: a_add = cycles_per_sample / EGDivTable[r].
 *  That is a fine approximation at 44.1 kHz and it cannot be moved to the
 *  SID clock by dividing again - the fastest release rate would go from
 *  46 to 2, and the slowest to zero.
 *
 *  The chip does not work that way and does not need to be approximated.
 *  It runs a 15-bit rate counter at the SID clock; each time the counter
 *  reaches the period for the current ADSR rate it wraps and the 8-bit
 *  envelope counter takes one step. Attack steps linearly. Decay and
 *  release step through a second divider - the exponential counter -
 *  whose period widens as the envelope falls, which is what gives the
 *  SID its characteristic curve instead of a straight line.
 *
 *  Represented that way there is nothing to scale and no precision to
 *  lose: the state is four small integers and the arithmetic is exact.
 *
 *  This header is shared with tests/sid_env_test.c, which checks the
 *  resulting attack and decay times against the values in the 6581 data
 *  sheet - an external reference, rather than the code agreeing with
 *  itself.
 */

#ifndef SID_ENV_H
#define SID_ENV_H

#include <stdint.h>

enum {
    SID_EG_ATTACK = 0,
    SID_EG_DECAY_SUSTAIN,
    SID_EG_RELEASE
};

/*
 * Rate-counter period in SID clocks, indexed by the 4-bit ADSR value.
 * Identical to MOS6581::EGDivTable in SID_rp2350.cpp - the same numbers
 * serve both, because that table always *was* the chip's rate periods;
 * the old path just divided them into a per-sample increment.
 */
static const uint16_t SID_ENV_RATE[16] = {
        9,    32,    63,    95,   149,   220,   267,   313,
      392,   977,  1954,  3126,  3906, 11720, 19531, 31251
};

typedef struct {
    uint16_t rate_counter;
    uint16_t rate_period;
    uint8_t  exp_counter;
    uint8_t  exp_period;
    uint8_t  envelope;      /* 0..255, what the mixer multiplies by */
    uint8_t  state;
    uint8_t  hold_zero;
    uint8_t  sustain;       /* 0..255 */
    uint8_t  attack, decay, release;   /* rate indices, 0..15 */
} sid_env_t;

/*
 * The exponential divider only changes at these envelope levels, and
 * holds between them. Returning 0 means "leave it alone".
 */
static inline uint8_t sid_env_exp_period(uint8_t envelope)
{
    switch (envelope) {
        case 255: return 1;
        case 93:  return 2;
        case 54:  return 4;
        case 26:  return 8;
        case 14:  return 16;
        case 6:   return 30;
        case 0:   return 1;
        default:  return 0;
    }
}

static inline void sid_env_reset(sid_env_t *e)
{
    e->rate_counter = 0;
    e->exp_counter  = 0;
    e->exp_period   = 1;
    e->envelope     = 0;
    e->state        = SID_EG_RELEASE;
    e->hold_zero    = 1;
    e->sustain      = 0;
    e->attack = e->decay = e->release = 0;
    e->rate_period  = SID_ENV_RATE[0];
}

static inline void sid_env_set_ad(sid_env_t *e, uint8_t byte)
{
    e->attack = (uint8_t)(byte >> 4);
    e->decay  = (uint8_t)(byte & 0x0f);
    if (e->state == SID_EG_ATTACK) {
        e->rate_period = SID_ENV_RATE[e->attack];
    } else if (e->state == SID_EG_DECAY_SUSTAIN) {
        e->rate_period = SID_ENV_RATE[e->decay];
    }
}

static inline void sid_env_set_sr(sid_env_t *e, uint8_t byte)
{
    e->sustain = (uint8_t)((byte >> 4) * 0x11);   /* 4 bits -> 0..255 */
    e->release = (uint8_t)(byte & 0x0f);
    if (e->state == SID_EG_RELEASE) {
        e->rate_period = SID_ENV_RATE[e->release];
    }
}

/*
 * Gate edge. Attack can start from any level - retriggering a note part
 * way through its release is normal, and starting from zero instead
 * would put a click on every one.
 */
static inline void sid_env_gate(sid_env_t *e, int on)
{
    if (on) {
        e->state       = SID_EG_ATTACK;
        e->rate_period = SID_ENV_RATE[e->attack];
        e->exp_counter = 0;
        e->exp_period  = 1;
        e->hold_zero   = 0;
    } else {
        e->state       = SID_EG_RELEASE;
        e->rate_period = SID_ENV_RATE[e->release];
    }
}

/* One SID clock. */
static inline void sid_env_clock(sid_env_t *e)
{
    if (++e->rate_counter < e->rate_period) {
        return;
    }
    e->rate_counter = 0;

    if (e->state == SID_EG_ATTACK) {
        /* Linear, and the only state that rises. */
        if (e->envelope < 0xff) {
            ++e->envelope;
        }
        if (e->envelope == 0xff) {
            e->state       = SID_EG_DECAY_SUSTAIN;
            e->rate_period = SID_ENV_RATE[e->decay];
        }
        return;
    }

    if (e->hold_zero) {
        return;
    }

    /* Decay and release share the exponential divider. Decay stops at
     * the sustain level; release runs to zero and stays there. */
    if (e->state == SID_EG_DECAY_SUSTAIN && e->envelope == e->sustain) {
        return;
    }

    if (++e->exp_counter < e->exp_period) {
        return;
    }
    e->exp_counter = 0;

    if (e->envelope > 0) {
        --e->envelope;
    }
    uint8_t p = sid_env_exp_period(e->envelope);
    if (p != 0) {
        e->exp_period = p;
    }
    if (e->envelope == 0) {
        e->hold_zero = 1;
    }
}

#endif /* SID_ENV_H */
