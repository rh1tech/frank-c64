/*
 *  link_master.c - master half of the C2 inter-processor SID link
 *
 *  FRANK C64 - Commodore 64 Emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  Only built when C2_SID_LINK is set. See docs/C2_SID_SPLIT.md.
 */

#include "link_master.h"

#include <string.h>

#include "pico/stdlib.h"
#include "pico/time.h"
#include "hardware/clocks.h"

#include "debug_log.h"
#include "link_bus.h"
#include "link_pins.h"
#include "link_session.h"

uint32_t link_exchanges, link_failures, link_recoveries;
uint32_t link_last_stall_us, link_slave_render_us;
uint32_t link_last_fail;
uint32_t link_reprobes, link_reprobe_db_timeouts, link_hello_fails;

static uint8_t __attribute__((aligned(4))) ctrl_tx[LINK_CTRL_BYTES];
static uint8_t __attribute__((aligned(4))) ctrl_rx[LINK_CTRL_BYTES];
static link_t         link;
static link_session_t session;

static bool     online;
static bool     initialised;
static uint32_t next_probe_ms;

/* Saved so recovery can re-send it without the caller having to keep a
 * copy: after the link comes back the slave has no idea what it is
 * rendering for. */
static link_sid_config_t saved_config;
static bool              have_config;
static uint8_t           saved_regs[LINK_SID_REGS];
static bool              have_regs;

static void go_offline(link_fail_t why)
{
    if (online) {
        MII_DEBUG_PRINTF("link: offline (phase %d)\n", (int)why);
    }
    online = false;
    link_failures++;
    link_last_fail = (uint32_t)why;

    /* Leave the wire in a defined state. A half-completed exchange has
     * the doorbells in an unknown phase, and the next attempt must not
     * inherit it. */
    link_db_set(&link, false);
    link_rx_abort(&link);
}

/* One HELLO round trip. Returns true and fills `info` when the slave
 * answers with a frame we accept. */
static bool say_hello(link_node_info_t *info)
{
    session.handshake_timeout_us = 200000;   /* patient while probing */

    if (!link_m_send_ctrl(&session, LINK_OP_HELLO, 0, 0, NULL, 0)) {
        return false;
    }
    if (!link_m_recv_ctrl(&session)) {
        return false;
    }

    const link_hdr_t *h = link_rx_hdr(&session);
    if (h->op != LINK_OP_HELLO_ACK) {
        return false;
    }

    memcpy(info, ctrl_rx + sizeof(link_hdr_t), sizeof(*info));

    /* Protocol version and clock are fatal rather than clamped.
     *
     * The clock check is the important one and it is not a formality:
     * the receiving PIO program has to finish its three-instruction loop
     * inside the transmitter's byte period, and each side derives that
     * from its own system clock. A mismatched pair gives a link that
     * works in one direction and drops bytes in the other, which
     * presents as intermittent audio corruption — far harder to diagnose
     * than a refusal to start. */
    if (info->proto_ver != LINK_PROTO_VER) {
        MII_DEBUG_PRINTF("link: protocol mismatch, master %u slave %lu\n",
                         (unsigned)LINK_PROTO_VER,
                         (unsigned long)info->proto_ver);
        return false;
    }

    uint32_t ours = clock_get_hz(clk_sys);
    if (info->sys_clk_hz != ours) {
        MII_DEBUG_PRINTF("link: clock mismatch, master %lu Hz slave %lu Hz "
                         "- build both halves at the same CPU_SPEED\n",
                         (unsigned long)ours,
                         (unsigned long)info->sys_clk_hz);
        return false;
    }

    /* Steady state wants impatience, not patience. The slave uses the
     * same 100 ms, so one glitched handshake costs a single dropped
     * frame instead of seconds of stalled audio. */
    session.handshake_timeout_us = 100000;
    return true;
}

void link_master_init(void)
{
    if (initialised) {
        return;
    }
    initialised = true;

    /* Bus A is our transmitter (GPIO20..29), bus B our receiver
     * (GPIO30..39). FS is an output on this side.
     *
     * PIO2 is not a preference: bus B reaches GPIO39, and only a PIO
     * instance given the upper GPIO window (pio_set_gpio_base(16)) can
     * address it. PIO0 is I2S and PIO1 is HDMI. */
    link_init(&link, LINK_PIO_MASTER,
              M_LINK_A_DATA_BASE, M_LINK_B_DATA_BASE,
              M_LINK_DB_OUT, M_LINK_DB_IN, M_LINK_FS, true);

    memset(&session, 0, sizeof(session));
    session.link    = &link;
    session.ctrl_tx = ctrl_tx;
    session.ctrl_rx = ctrl_rx;

    MII_DEBUG_PRINTF("link: PIO2 claimed, %lu KiB/s\n",
                     (unsigned long)(link_byte_rate(&link) / 1024));

    link_node_info_t info;
    if (say_hello(&info)) {
        online = true;
        MII_DEBUG_PRINTF("link: slave up, package %s, fw %u.%u, %lu MHz\n",
                         info.package_is_a ? "A (QFN-60)" : "B (QFN-80)",
                         (unsigned)(info.fw_version >> 8),
                         (unsigned)(info.fw_version & 0xff),
                         (unsigned long)(info.sys_clk_hz / 1000000));
    } else {
        /* Not an error. Refusing to boot because one of two chips is
         * unprogrammed would be a far worse outcome than a quiet C64,
         * and it is exactly the state a board is in the first time it
         * is flashed. */
        MII_DEBUG_PRINTF("link: no slave - running with no sound\n");
        online = false;
    }
}

bool link_master_online(void)
{
    return online;
}

void link_master_send_config(bool is_8580, bool pal,
                             uint32_t sid_clock_hz, uint32_t sample_rate,
                             uint32_t cycles_per_frame)
{
    saved_config.sid_type        = is_8580 ? 1 : 0;
    saved_config.region_pal      = pal ? 1 : 0;
    saved_config.filters_enabled = 1;
    saved_config.reserved        = 0;
    saved_config.sid_clock_hz    = sid_clock_hz;
    saved_config.sample_rate     = sample_rate;
    saved_config.cycles_per_frame= cycles_per_frame;
    have_config = true;

    if (!online) {
        return;
    }
    if (!link_m_send_ctrl(&session, LINK_OP_CONFIG, 0, 0,
                          &saved_config, sizeof(saved_config)) ||
        !link_m_recv_ctrl(&session)) {
        go_offline(LINK_FAIL_CONFIG);
    }
}

void link_master_push_sid_state(const uint8_t *regs25)
{
    memcpy(saved_regs, regs25, LINK_SID_REGS);
    have_regs = true;

    if (!online) {
        return;
    }
    if (!link_m_send_ctrl(&session, LINK_OP_SID_STATE, 0, 0,
                          saved_regs, LINK_SID_REGS) ||
        !link_m_recv_ctrl(&session)) {
        go_offline(LINK_FAIL_SID_STATE);
    }
}

uint32_t link_master_frame(const link_event_t *events, uint32_t count,
                           uint32_t want, int16_t *out)
{
    if (!online) {
        return 0;
    }
    if (count > LINK_MAX_EVENTS) count = LINK_MAX_EVENTS;
    if (want  > LINK_MAX_SAMPLES) want = LINK_MAX_SAMPLES;

    uint32_t t0 = time_us_32();

    if (!link_m_send_ctrl(&session, LINK_OP_FRAME, count, want, NULL, 0)) {
        go_offline(LINK_FAIL_FRAME_HDR);
        return 0;
    }

    if (count && !link_m_bulk_send(&session, events,
                                   LINK_ALIGN4(count * sizeof(link_event_t)))) {
        go_offline(LINK_FAIL_EVENT_BULK);
        return 0;
    }

    if (!link_m_recv_ctrl(&session)) {
        go_offline(LINK_FAIL_FRAME_ACK);
        return 0;
    }

    const link_hdr_t *h = link_rx_hdr(&session);
    if (h->op != LINK_OP_FRAME_ACK) {
        go_offline(LINK_FAIL_ACK_OPCODE);
        return 0;
    }

    link_frame_reply_t reply;
    memcpy(&reply, ctrl_rx + sizeof(link_hdr_t), sizeof(reply));

    /* A reply claiming more samples than were asked for is fatal rather
     * than clamped: the slave is about to put those bytes on the wire
     * whatever we do, and receiving fewer would desynchronise every
     * exchange after this one. */
    if (reply.samples > want) {
        go_offline(LINK_FAIL_REPLY_OVERRUN);
        return 0;
    }

    if (reply.samples &&
        !link_m_bulk_recv(&session, out,
                          LINK_ALIGN4(reply.samples * sizeof(int16_t)))) {
        go_offline(LINK_FAIL_SAMPLE_BULK);
        return 0;
    }

    link_slave_render_us = reply.render_us;
    link_last_stall_us   = time_us_32() - t0;
    link_exchanges++;
    return reply.samples;
}

void link_master_reprobe(void)
{
    if (online || !initialised) {
        return;
    }

    uint32_t now = to_ms_since_boot(get_absolute_time());
    if (now < next_probe_ms) {
        return;
    }
    next_probe_ms = now + 1000;

    /* Put the wire back into a known phase before trying again.
     *
     * Without this, one failed exchange is permanent: the doorbells are
     * left mid-handshake, the slave is still waiting on a phase that
     * will never come, and every subsequent HELLO fails the same way.
     * The symptom is a link that works exactly once — HELLO and CONFIG
     * succeed at boot, then nothing ever again, with no error counted
     * because nothing ever gets far enough to fail.
     *
     * Deliberately NOT link_init() again: that claims PIO state machines
     * and DMA channels and panics if claimed twice. */
    link_db_set(&link, false);
    link_rx_abort(&link);

    /* Give the slave a moment to finish whatever it was doing and drop
     * its own doorbell. It times out after a second and returns to
     * waiting for a control frame, so this does not need to be patient
     * — but starting a HELLO while it is still asserted would desync us
     * again immediately. */
    link_reprobes++;
    if (!link_db_wait(&link, false, 50000)) {
        link_reprobe_db_timeouts++;
        return;
    }

    /* Re-establishing the wire is only half of recovery. Every register
     * write sent while the link was down is gone, so replaying from here
     * would leave the SID holding whichever patch it had when the link
     * dropped — voices keyed on a waveform that has since changed, a
     * filter cutoff from another scene. Push the whole of the state the
     * renderer reads. */
    link_node_info_t info;
    if (!say_hello(&info)) {
        link_hello_fails++;
        return;
    }

    online = true;
    link_recoveries++;
    MII_DEBUG_PRINTF("link: recovered (%lu)\n", (unsigned long)link_recoveries);

    if (have_config) {
        link_m_send_ctrl(&session, LINK_OP_CONFIG, 0, 0,
                         &saved_config, sizeof(saved_config));
        link_m_recv_ctrl(&session);
    }
    if (have_regs) {
        link_master_push_sid_state(saved_regs);
    }
}
