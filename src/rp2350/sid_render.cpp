/*
 *  sid_render.cpp - the offloaded SID renderer: replay a frame's writes, render
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  This drives the *same* MOS6581 and DigitalRenderer the emulator builds
 *  from SID_rp2350.cpp. That is deliberate and worth protecting: two
 *  independent implementations of a SID would diverge, and the divergence
 *  would show up as "sounds slightly wrong in one game", which is close to
 *  undebuggable. The only thing this file adds is where the samples go and
 *  when the registers are written.
 */
#include "sid_render.h"

#include "../sysdeps.h"
#include "../SID.h"
#include "../Prefs.h"
#include "../board_config.h"

extern "C" {
#include "pico/stdlib.h"
#include "pico/time.h"
}

#include <cstring>

/* ---- Sample sink ----
 *
 * DigitalRenderer emits through sid_renderer_output(). On the emulation core
 * (no offload) audio.c gives it the output ring; here it fills the reply
 * buffer instead. Same renderer, different sink, no #ifdef inside the
 * shared code.
 */
static int16_t *sink_buf;
static uint32_t sink_cap;
static uint32_t sink_len;

extern "C" void sid_renderer_output(int16_t left, int16_t right)
{
    (void)right;              /* the C64 has one SID; the master duplicates */
    if (sink_len < sink_cap) {
        sink_buf[sink_len++] = left;
    }
}

/* SID_rp2350.cpp: which renderer MOS6581 makes - the recorder that ships
 * writes away (the emulator's SID), or the DigitalRenderer itself (ours) */
extern "C" bool sid_make_local_renderer;

static MOS6581 *the_sid;
static uint32_t cycles_per_line = C64_CYCLES_PER_LINE;
static uint32_t total_rasters   = C64_TOTAL_RASTERS;
static uint32_t last_render_us;

void sid_render_init(void)
{
    if (!the_sid) {
        const bool was = sid_make_local_renderer;
        sid_make_local_renderer = true;
        the_sid = new MOS6581;
        sid_make_local_renderer = was;
        the_sid->Reset();
    }
}

void sid_render_config(const link_sid_config_t *cfg)
{
    sid_render_init();

    /* Region decides how event timestamps map onto raster lines. Getting
     * this wrong is not subtle in effect but is silent in diagnosis:
     * frank-snes hardcoded NTSC and every write from scanline 262 to 311
     * on a PAL ROM collapsed onto a single timestamp at the frame edge -
     * which is most of PAL V-blank, exactly where a sound driver does
     * its work. */
    total_rasters   = cfg->region_pal ? 312u : 263u;
    cycles_per_line = cfg->cycles_per_frame / (total_rasters ? total_rasters : 1u);
    if (!cycles_per_line) {
        cycles_per_line = C64_CYCLES_PER_LINE;
    }

    /* Mutate ThePrefs in place. Do NOT copy it: `Prefs p = ThePrefs;`
     * deep-copies five std::string members, and on the slave that
     * allocation once panicked with "Out of memory" into a lockup nobody
     * could see. The SID type is the only field that changes, and
     * MOS6581::NewPrefs only reads that one. */
    ThePrefs.SIDType = cfg->sid_type ? SIDTYPE_DIGITAL_8580
                                     : SIDTYPE_DIGITAL_6581;
    the_sid->NewPrefs(&ThePrefs);
}

void sid_render_reset(void)
{
    sid_render_init();
    the_sid->Reset();
}

void sid_render_set_state(const uint8_t *regs25, uint32_t len)
{
    sid_render_init();
    if (len > 25) len = 25;
    for (uint32_t i = 0; i < len; ++i) {
        the_sid->WriteRegister(i, regs25[i]);
    }
}

uint32_t sid_render(const link_event_t *events, uint32_t count,
                    uint32_t want, int16_t *out)
{
    sid_render_init();

    uint32_t t0 = time_us_32();

    sink_buf = out;
    sink_cap = want;
    sink_len = 0;

    uint32_t ev = 0;

    /*
     * Replay at the cycle each write actually happened, not at the line
     * it fell in. Advancing the renderer to an event's timestamp before
     * applying it is the entire point of carrying the timestamp: under
     * Frodo SC the master stamps every $D400 write with its exact cycle,
     * and stepping a whole raster line at a time would quantise that
     * straight back to 63-cycle granularity. $D418 digi players write
     * faster than that, and they are exactly the case the line-based
     * renderer gets wrong.
     *
     * Events arrive in timestamp order because the master appends them
     * in emulation order, but a non-monotonic one would otherwise make
     * `advance` underflow, so it is clamped rather than trusted.
     */
    uint32_t now = 0;

    while (ev < count && sink_len < want) {
        const link_event_t *e = &events[ev++];

        if (e->cycles > now) {
            the_sid->EmulateCycles(e->cycles - now);
            now = e->cycles;
        }

        switch (e->type) {
        case LINK_EV_SID_WRITE:
            the_sid->WriteRegister(e->addr, e->val);
            break;
        case LINK_EV_SID_RESET:
            the_sid->Reset();
            break;
        case LINK_EV_RUN_UNTIL:
        default:
            break;
        }
    }

    /*
     * Then run on until the master's request is filled. Not "until the
     * end of the frame": when the emulator runs below 50 fps a frame
     * legitimately owes more than one frame of audio, and serving the
     * difference with silence is the failure frank-snes hit on anything
     * slower than full speed. The chunk is a whole line so the loop
     * cannot spin without producing samples.
     */
    uint32_t guard = total_rasters * 4u;
    while (sink_len < want && guard--) {
        the_sid->EmulateCycles(cycles_per_line);
    }

    /* Any events past the last line rendered still have to be applied,
     * or they would be silently lost: the master will not send them
     * again, and a dropped $D418 write leaves the volume where the
     * previous frame left it. */
    while (ev < count) {
        const link_event_t *e = &events[ev++];
        if (e->type == LINK_EV_SID_WRITE) {
            the_sid->WriteRegister(e->addr, e->val);
        } else if (e->type == LINK_EV_SID_RESET) {
            the_sid->Reset();
        }
    }

    last_render_us = time_us_32() - t0;
    return sink_len;
}

uint32_t sid_render_last_us(void)
{
    return last_render_us;
}
