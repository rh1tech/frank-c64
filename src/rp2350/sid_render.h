/*
 *  sid_render.h - the offloaded SID renderer: replay a frame's writes, render
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Runs on whichever processor renders the SID: the Next's slave
 *  (slave_main.c) or core 1 of a single-chip board (sid_core1.c). It drives
 *  the same MOS6581 and DigitalRenderer the emulator builds from
 *  SID_rp2350.cpp, so there is one SID implementation to get right.
 */
#ifndef SID_RENDER_H
#define SID_RENDER_H

#include <stdint.h>

#include "c64_link_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Create the SID (once; idempotent). On the calling core, before any
 * render: it allocates. */
void sid_render_init(void);

/* Apply the config the master sent. */
void sid_render_config(const link_sid_config_t *cfg);

/* Reset the SID; seed it from all 25 writable registers (after a
 * master-side reset and after link recovery). */
void sid_render_reset(void);
void sid_render_set_state(const uint8_t *regs25, uint32_t len);

/* Replay one frame's events in timestamp order and render `want` mono
 * samples into `out`. Returns how many were produced. Replay is
 * interleaved with rendering: the point of the cycle stamps is that a
 * write lands at the point in the frame it was made. */
uint32_t sid_render(const link_event_t *events, uint32_t count, uint32_t want, int16_t *out);

/* Microseconds spent inside the last sid_render(). */
uint32_t sid_render_last_us(void);

#ifdef __cplusplus
}
#endif

#endif /* SID_RENDER_H */
