/*
 *  slave_main.c - FRANK Next's second RP2350: the SID
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Runs the SID, driven entirely by a cycle-stamped event stream from the
 *  master over frank-sdk's link (frank/link.h: HELLO, ECHO and REBOOT are
 *  its, the C64_OP_* operations ours, c64_link_proto.h). There is no video,
 *  no SD and no user input here: the link and the console (SL: UART1 on J4)
 *  are all this half talks to.
 *
 *  The renderer itself is sid_render.cpp, which drives the same MOS6581 and
 *  DigitalRenderer the master builds from SID_rp2350.cpp: two independent
 *  SID implementations would diverge. This file only decides when
 *  registers are written and where the samples go.
 *
 *  Built with FRANK_BOARD=SL (rev A) or SB (rev B), at the master's clock:
 *  the receive loop is timed against the master's byte period, and the
 *  master refuses a slave at another clock at HELLO.
 */
#include <stdio.h>
#include <string.h>

#include "frank/link.h"
#include "frank/platform.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "pico/stdlib.h"
#include "rp2350/c64_link_proto.h"
#include "rp2350/sid_render.h"

#ifndef C64_VERSION
#define C64_VERSION "?"
#endif

static link_session_t *link;

/* Event landing area. The master truncates rather than exceeding this, so
 * a frame is never split across exchanges. */
static link_event_t __attribute__((aligned(4))) events[LINK_MAX_EVENTS];

/* Rendered samples, mono. Two bytes of slack past LINK_MAX_SAMPLES because
 * bulk lengths are rounded up to a whole number of words (LINK_ALIGN4). */
static int16_t __attribute__((aligned(4))) samples[LINK_MAX_SAMPLES + 2];

/* Counters, for ~C stat~ */
static uint32_t frames_served, events_seen, frame_overflows, bad_frames;
static uint32_t last_event_count, last_sample_request, underruns;
static link_sid_config_t sid_config;
static bool config_seen;

/* Samples sitting in samples[], rendered during the previous exchange.
 * The pipeline is one exchange deep, so this is zero for the first frame
 * after bring-up and the master legitimately gets silence. */
static uint32_t have;

/* ---- C64_OP_FRAME ----
 *
 * Receive this frame's events, reply with the samples rendered during the
 * *previous* exchange, then render this frame's while the master runs the
 * next one. Replying before rendering is the whole reason the split is
 * worth having: frank-snes measured 683 us of master stall for the
 * render-then-reply ordering against 219 us for this one. */
static void serve_frame(const link_hdr_t *h) {
    uint32_t count = h->arg0;
    uint32_t want = h->arg1;

    if (count > LINK_MAX_EVENTS) {
        count = LINK_MAX_EVENTS;
        frame_overflows++;
    }
    if (want > LINK_MAX_SAMPLES) want = LINK_MAX_SAMPLES;

    if (count && !link_s_bulk_recv(link, events, LINK_ALIGN4(count * sizeof(link_event_t)))) {
        bad_frames++;
        return;
    }
    last_event_count = count;
    last_sample_request = want;
    events_seen += count;

    /* Reply with what is already in the buffer from the PREVIOUS exchange,
     * all of it: the master's request follows its clock and jitters, and
     * sending only up to this one's size dropped the difference whenever
     * it shrank. The master takes up to LINK_MAX_SAMPLES. */
    const uint32_t send = have;
    if (send < want) underruns++;

    link_frame_reply_t reply;
    memset(&reply, 0, sizeof(reply));
    reply.seq = h->seq;
    reply.samples = send;
    reply.events_replayed = count;
    reply.overflows = frame_overflows;
    reply.underruns = underruns;
    reply.render_us = sid_render_last_us();

    if (!link_s_send_ctrl(link, C64_OP_FRAME_ACK, 0, 0, &reply, sizeof(reply))) {
        bad_frames++;
        return;
    }
    if (send && !link_s_bulk_send(link, samples, LINK_ALIGN4(send * sizeof(int16_t)))) {
        bad_frames++;
        return;
    }

    /* Only now render, for the next exchange. */
    have = sid_render(events, count, want, samples);
    frames_served++;
}

static void cmd_stat(const char *a) {
    (void)a;
    printf("frames %lu, events %lu (last %lu, want %lu), overflows %lu, bad %lu, underruns %lu, "
           "config %s, %s %s, render %lu us\n",
           (unsigned long)frames_served, (unsigned long)events_seen, (unsigned long)last_event_count,
           (unsigned long)last_sample_request, (unsigned long)frame_overflows, (unsigned long)bad_frames,
           (unsigned long)underruns, config_seen ? "yes" : "no", sid_config.sid_type ? "8580" : "6581",
           sid_config.region_pal ? "PAL" : "NTSC", (unsigned long)sid_render_last_us());
}

int main(void) {
    frank_init("frank-c64-sid", C64_VERSION);
    frank_console_add("stat", cmd_stat, "frames served, events, the SID's config, render time");

    link = frank_link_init();
    /* Fail fast, and symmetrically with the master: it allows each in-frame
     * handshake step 100 ms. On the 2 s default, one glitched step keeps
     * the slave waiting while the master has moved on, and every exchange
     * until it expires fails too. */
    link->handshake_timeout_us = 100000;

    /* The renderer, here and now: an allocation that fails before the
     * console is up would panic into a lockup nobody sees. */
    sid_render_init();

#ifdef PICO_DEFAULT_LED_PIN
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
#endif
    printf("sid: ready at %lu MHz, serving\n", (unsigned long)(clock_get_hz(clk_sys) / 1000000));

    frank_watchdog_start(8000);
    frank_boot_ok();

    uint32_t hb_period_ms = 1000, hb_last = 0;
    bool hb_level = false;
    for (uint32_t n = 0;; n++) {
        frank_crumb(1, frames_served);
        frank_crumb_tick();
        frank_watchdog_feed();
        frank_console_poll(NULL, NULL);

        /* the heartbeat: slow until the master says hello, then quick */
        const uint32_t now = to_ms_since_boot(get_absolute_time());
        if (now - hb_last >= hb_period_ms / 2) {
            hb_last = now;
            hb_level = !hb_level;
#ifdef PICO_DEFAULT_LED_PIN
            gpio_put(PICO_DEFAULT_LED_PIN, hb_level);
#endif
        }

        const uint16_t op = frank_link_serve(link, 100000, "frank-c64-sid " C64_VERSION);
        switch (op) {
        case 0:
            break;   /* timeout: normal when the master is not exchanging */
        case LINK_OP_HELLO:
            hb_period_ms = 200;
            break;
        case C64_OP_CONFIG:
            memcpy(&sid_config, link->ctrl_rx + sizeof(link_hdr_t), sizeof(sid_config));
            config_seen = true;
            sid_render_config(&sid_config);
            link_s_send_ctrl(link, C64_OP_CONFIG_ACK, 0, 0, NULL, 0);
            break;
        case C64_OP_RESET:
            memset(samples, 0, sizeof(samples));
            have = 0;
            sid_render_reset();
            link_s_send_ctrl(link, C64_OP_RESET_ACK, 0, 0, NULL, 0);
            break;
        case C64_OP_SID_STATE:
            sid_render_set_state(link->ctrl_rx + sizeof(link_hdr_t), LINK_SID_REGS);
            link_s_send_ctrl(link, C64_OP_SID_STATE_ACK, 0, 0, NULL, 0);
            break;
        case C64_OP_FRAME:
            serve_frame(link_rx_hdr(link));
            break;
        case LINK_OP_ECHO:
        case LINK_OP_REBOOT:
            break;   /* frank-sdk's, served inside frank_link_serve */
        default:
            bad_frames++;
            break;
        }
    }
}
