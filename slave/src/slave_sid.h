/*
 *  slave_sid.h - the C2 slave's SID renderer
 *
 *  FRANK C64 - Commodore 64 Emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef SLAVE_SID_H
#define SLAVE_SID_H

#include <stdint.h>

#include "link_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

void slave_sid_init(void);

/* Apply the config the master sent at LINK_OP_CONFIG. */
void slave_sid_config(const link_sid_config_t *cfg);

/* Reset the SID, and seed it from all 25 writable registers. Used after
 * a master-side reset and after link recovery. */
void slave_sid_reset(void);
void slave_sid_set_state(const uint8_t *regs25, uint32_t len);

/*
 * Replay one frame's events in timestamp order and render `want` mono
 * samples into `out`. Returns how many were produced.
 *
 * Replay is interleaved with rendering rather than done up front: the
 * whole point of carrying a cycle stamp on each write is that a write
 * lands at the point in the frame it was made. Applying them all first
 * and then rendering would collapse every write onto the frame boundary
 * and produce exactly the aliasing the timestamps exist to avoid.
 */
uint32_t slave_sid_render(const link_event_t *events, uint32_t count,
                          uint32_t want, int16_t *out);

/* Microseconds spent inside the last slave_sid_render(). */
uint32_t slave_sid_last_render_us(void);

#ifdef __cplusplus
}
#endif

#endif /* SLAVE_SID_H */
