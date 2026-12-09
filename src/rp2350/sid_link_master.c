/*
 *  sid_link_master.c - the SID rendered on the Next's slave, over frank-sdk's link
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  The master's half of the SID seam (sid_offload.h) on FRANK Next: the
 *  frame's register writes go to the slave RP2350 as a bulk transfer, the
 *  previous frame's samples come back. frank-sdk's link (frank/link.h):
 *  the pins and the PIO from the board file, HELLO with the clock check,
 *  our operations from LINK_OP_USER up (c64_link_proto.h). See
 *  docs/C2_SID_SPLIT.md.
 *
 *  Only built when C64_SID_OFFLOAD is "link" (C64_SID_LINK).
 */
#include "sid_offload.h"

#include <stdio.h>
#include <string.h>

#include "frank/link.h"
#include "frank/platform.h"
#include "hardware/clocks.h"
#include "pico/stdlib.h"
#include "pico/time.h"

uint32_t sid_offload_exchanges, sid_offload_failures, sid_offload_recoveries;
uint32_t sid_offload_last_stall_us, sid_offload_render_us;

static link_session_t *session;
static bool online;
static uint32_t next_probe_ms;

/* Saved so recovery can re-send it without the caller having to keep a
 * copy: after the link comes back the slave has no idea what it is
 * rendering for. */
static link_sid_config_t saved_config;
static bool have_config;
static uint8_t saved_regs[LINK_SID_REGS];
static bool have_regs;

/* Which phase last took the link down, for ~C sid~ */
enum {
    FAIL_NONE = 0, FAIL_CONFIG, FAIL_SID_STATE, FAIL_FRAME_HDR, FAIL_EVENT_BULK, FAIL_FRAME_ACK,
    FAIL_ACK_OPCODE, FAIL_REPLY_OVERRUN, FAIL_SAMPLE_BULK,
};
static uint32_t last_fail;

static void go_offline(uint32_t why) {
    if (online) printf("sid link: offline (phase %lu)\n", (unsigned long)why);
    online = false;
    sid_offload_failures++;
    last_fail = why;
    /* A half-completed exchange has the doorbells in an unknown phase: the
     * next attempt must not inherit it. */
    link_m_resync(session);
}

/* one control exchange with a plain ACK */
static bool ctrl(uint16_t op, uint16_t ack, const void *payload, uint32_t len, uint32_t fail) {
    if (!link_m_send_ctrl(session, op, 0, 0, payload, len) || !link_m_recv_ctrl(session) ||
        link_rx_hdr(session)->op != ack) {
        go_offline(fail);
        return false;
    }
    return true;
}

static void resend_state(void) {
    if (have_config && !ctrl(C64_OP_CONFIG, C64_OP_CONFIG_ACK, &saved_config, sizeof(saved_config), FAIL_CONFIG)) return;
    if (have_regs) ctrl(C64_OP_SID_STATE, C64_OP_SID_STATE_ACK, saved_regs, LINK_SID_REGS, FAIL_SID_STATE);
}

void sid_offload_init(void) {
    session = frank_link_init();
    /* Steady state wants impatience: the slave uses the same 100 ms, so
     * one glitched handshake costs a single dropped frame instead of
     * seconds of stalled audio. HELLO retries inside its own timeout. */
    session->handshake_timeout_us = 100000;
    link_node_info_t info;
    if (frank_link_hello(session, 3000, &info)) {
        online = true;
        printf("sid link: slave up, '%s', %lu MHz\n", info.build, (unsigned long)(info.sys_clk_hz / 1000000));
    } else {
        /* Not an error: refusing to boot because one of two chips is
         * unprogrammed would be far worse than a quiet C64. */
        printf("sid link: no slave - running with no sound\n");
        online = false;
    }
}

bool sid_offload_online(void) {
    return online;
}

const char *sid_offload_name(void) {
    return "SLAVE";
}

void sid_offload_send_config(bool is_8580, bool pal, uint32_t sid_clock_hz, uint32_t sample_rate,
                             uint32_t cycles_per_frame) {
    saved_config.sid_type = is_8580 ? 1 : 0;
    saved_config.region_pal = pal ? 1 : 0;
    saved_config.filters_enabled = 1;
    saved_config.reserved = 0;
    saved_config.sid_clock_hz = sid_clock_hz;
    saved_config.sample_rate = sample_rate;
    saved_config.cycles_per_frame = cycles_per_frame;
    have_config = true;
    if (online) ctrl(C64_OP_CONFIG, C64_OP_CONFIG_ACK, &saved_config, sizeof(saved_config), FAIL_CONFIG);
}

void sid_offload_push_sid_state(const uint8_t *regs25) {
    memcpy(saved_regs, regs25, LINK_SID_REGS);
    have_regs = true;
    if (online) ctrl(C64_OP_SID_STATE, C64_OP_SID_STATE_ACK, saved_regs, LINK_SID_REGS, FAIL_SID_STATE);
}

uint32_t sid_offload_frame(const link_event_t *events, uint32_t count, uint32_t want, int16_t *out) {
    if (!online) return 0;
    if (count > LINK_MAX_EVENTS) count = LINK_MAX_EVENTS;
    if (want > LINK_MAX_SAMPLES) want = LINK_MAX_SAMPLES;

    const uint32_t t0 = time_us_32();

    if (!link_m_send_ctrl(session, C64_OP_FRAME, count, want, NULL, 0)) {
        go_offline(FAIL_FRAME_HDR);
        return 0;
    }
    if (count && !link_m_bulk_send(session, events, LINK_ALIGN4(count * sizeof(link_event_t)))) {
        go_offline(FAIL_EVENT_BULK);
        return 0;
    }
    if (!link_m_recv_ctrl(session)) {
        go_offline(FAIL_FRAME_ACK);
        return 0;
    }
    const link_hdr_t *h = link_rx_hdr(session);
    if (h->op != C64_OP_FRAME_ACK) {
        go_offline(FAIL_ACK_OPCODE);
        return 0;
    }
    link_frame_reply_t reply;
    memcpy(&reply, session->ctrl_rx + sizeof(link_hdr_t), sizeof(reply));

    /* The reply carries what the slave rendered for the PREVIOUS request,
     * which may be more than this one asks for (the request follows the
     * clock). A reply past the buffer is fatal rather than clamped: the
     * slave is about to put those bytes on the wire whatever we do, and
     * receiving fewer would desynchronise every exchange after this one. */
    if (reply.samples > LINK_MAX_SAMPLES) {
        go_offline(FAIL_REPLY_OVERRUN);
        return 0;
    }
    if (reply.samples && !link_m_bulk_recv(session, out, LINK_ALIGN4(reply.samples * sizeof(int16_t)))) {
        go_offline(FAIL_SAMPLE_BULK);
        return 0;
    }
    sid_offload_render_us = reply.render_us;
    sid_offload_last_stall_us = time_us_32() - t0;
    sid_offload_exchanges++;
    return reply.samples;
}

void sid_offload_reprobe(void) {
    if (online || !session) return;
    const uint32_t now = to_ms_since_boot(get_absolute_time());
    if (now < next_probe_ms) return;
    next_probe_ms = now + 1000;

    /* Re-establishing the wire is only half of recovery: every register
     * write sent while the link was down is gone, so the whole of the
     * state the renderer reads goes over again. */
    link_m_resync(session);
    if (!frank_link_hello(session, 30, NULL)) return;
    online = true;
    sid_offload_recoveries++;
    printf("sid link: recovered (%lu)\n", (unsigned long)sid_offload_recoveries);
    resend_state();
}

void sid_offload_core1_idle(void) {}
