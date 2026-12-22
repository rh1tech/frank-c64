/*
 *  sid_core1.c - the SID rendered on core 1, between the video output's interrupts
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  The single-chip boards' SID renderer: the same seam as the Next's slave
 *  (sid_offload.h, docs/C2_SID_SPLIT.md) with core 1 of this RP2350 on
 *  the other side instead of a second chip. Core 1 runs the video output's
 *  interrupt and nothing else; frank_video_run() calls our idle function
 *  over and over between the interrupts (video.c), and that is where a
 *  frame's register writes are replayed and its samples rendered, while
 *  core 0 emulates the next frame. One frame of pipeline, as over the link.
 *
 *  What this buys: on a 504 MHz M2 the SID was a fifth of Frodo Lite's
 *  frame, and the whole of what accurate mode (Frodo SC) lacked to fit a
 *  20 ms frame (docs/PERFORMANCE.md). With it off core 0, accurate mode
 *  runs on every board, not only the Next. And core 1 has the time to run
 *  the renderer's oscillators at the SID clock (SID_CYCLE_EXACT), which the
 *  emulation core never could afford.
 *
 *  Rules: everything core 1 runs is in SRAM (memmap_c64.ld puts this file,
 *  sid_render.cpp and SID_rp2350.cpp there) and never masks interrupts
 *  (frank-sdk gotchas/video-irq-core1). Nothing here allocates: the SID is
 *  created on core 0 at init. The two cores meet on volatile flags with
 *  barriers, never on a lock the video interrupt could wait behind.
 */
#include "sid_offload.h"
#include "ram_placement.h"

#include <string.h>

#include "hardware/sync.h"
#include "pico/stdlib.h"
#include "pico/time.h"
#include "sid_render.h"

uint32_t sid_offload_exchanges, sid_offload_failures, sid_offload_recoveries;
uint32_t sid_offload_last_stall_us, sid_offload_render_us;

/* The job: core 0 fills events and want, sets `pending`; core 1 renders
 * into samples[next], sets `have` and clears `pending`. */
static link_event_t __attribute__((aligned(4))) job_events[LINK_MAX_EVENTS] EMU_BLOCK_BSS(job_events);
static int16_t __attribute__((aligned(4))) samples[2][LINK_MAX_SAMPLES + 2] EMU_BLOCK_BSS(samples);
static volatile uint32_t job_count, job_want;
static volatile bool job_pending;
static volatile uint32_t have;        /* samples in samples[done], from the last render */
static volatile int done;             /* which half holds them */

/* Requests besides the frame, applied by core 1 before its next render so
 * the renderer is never touched from both cores at once. */
static link_sid_config_t pending_config;
static volatile bool config_pending;
static uint8_t pending_regs[LINK_SID_REGS];
static volatile bool regs_pending;
static volatile bool reset_pending;

static bool up;

/* ---- core 1 ---- */

void __not_in_flash_func(sid_offload_core1_idle)(void) {
    if (!up) return;
    if (config_pending) {
        link_sid_config_t c = pending_config;
        __dmb();
        config_pending = false;
        sid_render_config(&c);
    }
    if (reset_pending) {
        reset_pending = false;
        sid_render_reset();
    }
    if (regs_pending) {
        uint8_t r[LINK_SID_REGS];
        memcpy(r, pending_regs, LINK_SID_REGS);
        __dmb();
        regs_pending = false;
        sid_render_set_state(r, LINK_SID_REGS);
    }
    if (!job_pending) {
        /* Nothing to render: sleep until the next event rather than spin on
         * these flags. A spinning core 1 keeps the SRAM bus busy and takes
         * cycles from core 0's interpreter; the video interrupt wakes us
         * every line (31 us), so a frame's job waits a line at most. */
        __wfe();
        return;
    }
    const int next = done ^ 1;
    const uint32_t n = sid_render(job_events, job_count, job_want, samples[next]);
    sid_offload_render_us = sid_render_last_us();
    have = n;
    done = next;
    __dmb();
    job_pending = false;
}

/* ---- core 0 ---- */

void sid_offload_init(void) {
    sid_render_init();   /* allocates: here, on core 0, before core 1 renders */
    up = true;
}

bool sid_offload_online(void) {
    return up;
}

void sid_offload_reprobe(void) {}

const char *sid_offload_name(void) {
    return "CORE 1";
}

void sid_offload_send_config(bool is_8580, bool pal, uint32_t sid_clock_hz, uint32_t sample_rate,
                             uint32_t cycles_per_frame) {
    pending_config.sid_type = is_8580 ? 1 : 0;
    pending_config.region_pal = pal ? 1 : 0;
    pending_config.filters_enabled = 1;
    pending_config.reserved = 0;
    pending_config.sid_clock_hz = sid_clock_hz;
    pending_config.sample_rate = sample_rate;
    pending_config.cycles_per_frame = cycles_per_frame;
    __dmb();
    config_pending = true;
}

void sid_offload_push_sid_state(const uint8_t *regs25) {
    memcpy(pending_regs, regs25, LINK_SID_REGS);
    __dmb();
    regs_pending = true;
}

uint32_t sid_offload_frame(const link_event_t *events, uint32_t count, uint32_t want, int16_t *out) {
    if (!up) return 0;
    if (count > LINK_MAX_EVENTS) count = LINK_MAX_EVENTS;
    if (want > LINK_MAX_SAMPLES) want = LINK_MAX_SAMPLES;

    /* A mount or UI pause can ask for two frames of catch-up audio. With
     * the faster emulation loop that render may still be running here:
     * allow one PAL frame to finish it, rather than dropping this frame's
     * writes after 4 ms. A stuck renderer must still time out. */
    const uint32_t t0 = time_us_32();
    while (job_pending) {
        if (time_us_32() - t0 > 20000) {
            sid_offload_failures++;
            return 0;
        }
        tight_loop_contents();
    }
    sid_offload_last_stall_us = time_us_32() - t0;

    /* the samples rendered during the previous exchange: all of them, even
     * when this request is smaller than the last (the request follows the
     * clock and jitters; clamping to it dropped the difference every time
     * it shrank, and the output starved) */
    __dmb();
    const uint32_t got = have;
    memcpy(out, samples[done], got * sizeof(int16_t));

    /* this frame's events, for the next */
    memcpy(job_events, events, count * sizeof(link_event_t));
    job_count = count;
    job_want = want;
    __dmb();
    job_pending = true;
    sid_offload_exchanges++;
    return got;
}
