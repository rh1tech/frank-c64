/*
 *  link_master.h - master half of the C2 inter-processor SID link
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

#ifndef LINK_MASTER_H
#define LINK_MASTER_H

#include <stdbool.h>
#include <stdint.h>

#include "link_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Claim PIO2, the DMA channels and the link pins, then probe for the
 * slave. Safe to call when no slave is programmed: a slave that never
 * answers is logged and left offline, not treated as an error.
 *
 * Call once, after the system clock is final — the slave's clock is
 * compared against ours at HELLO and a mismatch is refused.
 */
void link_master_init(void);

/* False while the link is down. Every path short-circuits on this, so a
 * dead slave costs silence rather than a stall. */
bool link_master_online(void);

/*
 * One steady-state exchange.
 *
 * Ships `count` events and asks for `want` samples. Fills `out` with the
 * samples the slave rendered during the PREVIOUS exchange and returns
 * how many arrived — the reply is pipelined by one frame, so the first
 * exchange after bring-up legitimately returns silence.
 *
 * Returns 0 and takes the link offline on any mid-exchange failure: a
 * half-completed exchange leaves the doorbells in an unknown phase, and
 * guessing where the peer got to is worse than stopping.
 */
uint32_t link_master_frame(const link_event_t *events, uint32_t count,
                           uint32_t want, int16_t *out);

/*
 * Push the whole of the state the renderer reads: all 25 writable SID
 * registers. Used after a reset and after recovery, where a diff would
 * be the whole image anyway.
 */
void link_master_push_sid_state(const uint8_t *regs25);

/* Tell the slave which SID and which region it is rendering for. */
void link_master_send_config(bool is_8580, bool pal,
                             uint32_t sid_clock_hz, uint32_t sample_rate,
                             uint32_t cycles_per_frame);

/*
 * Called once per frame while offline. Retries about once a second:
 * drop the doorbell, abort any armed receive, wait for the slave to go
 * idle, then re-HELLO.
 *
 * Deliberately does NOT repeat link_master_init() — link_init() claims
 * PIO state machines and DMA channels and panics if claimed twice.
 */
void link_master_reprobe(void);

/*
 * Which phase last took the link down.
 *
 * The C2 master has no console - USB is a HID host and the UART header
 * is optional - so a reason that is only ever printed is a reason nobody
 * reads. This is an integer precisely so it can be recovered with a
 * single `mdw` over SWD.
 */
typedef enum {
    LINK_FAIL_NONE = 0,
    LINK_FAIL_CONFIG,          /* LINK_OP_CONFIG exchange            */
    LINK_FAIL_SID_STATE,       /* LINK_OP_SID_STATE exchange         */
    LINK_FAIL_FRAME_HDR,       /* sending the LINK_OP_FRAME header   */
    LINK_FAIL_EVENT_BULK,      /* streaming the event list           */
    LINK_FAIL_FRAME_ACK,       /* receiving the reply control frame  */
    LINK_FAIL_ACK_OPCODE,      /* reply was not LINK_OP_FRAME_ACK    */
    LINK_FAIL_REPLY_OVERRUN,   /* reply claimed more samples than asked */
    LINK_FAIL_SAMPLE_BULK,     /* receiving the samples              */
} link_fail_t;

/* Diagnostics, readable over SWD. */
extern uint32_t link_exchanges, link_failures, link_recoveries;
extern uint32_t link_last_stall_us, link_slave_render_us;

/* link_fail_t of the most recent failure, and where recovery is getting
 * stuck: how many times reprobe has run, and how many of those gave up
 * waiting for the slave to drop its doorbell rather than reaching HELLO. */
extern uint32_t link_last_fail;
extern uint32_t link_reprobes, link_reprobe_db_timeouts, link_hello_fails;

#ifdef __cplusplus
}
#endif

#endif /* LINK_MASTER_H */
