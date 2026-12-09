/*
 *  sid_offload.h - the master's side of the SID seam, over either transport
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  The emulation core does not render the SID. Its writes to $D400..$D41C
 *  are recorded with the cycle they happened at (sid_link.cpp) and traded
 *  once a frame for the samples rendered from the previous frame's writes,
 *  by whichever renderer this build has:
 *
 *    sid_link_master.c   the Next's slave RP2350, over frank-sdk's link
 *    sid_core1.c         core 1 of this chip, between the video output's
 *                        interrupts (every single-chip board)
 *
 *  Both implement these functions; CMake picks the file (C64_SID_OFFLOAD).
 *  See docs/C2_SID_SPLIT.md for why the seam is here and not at $D400.
 */
#ifndef SID_OFFLOAD_H
#define SID_OFFLOAD_H

#include <stdbool.h>
#include <stdint.h>

#include "c64_link_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Bring the renderer up. Call once, after the clocks are final (the slave's
 * clock is compared against ours at HELLO) and before c64_init(). A
 * renderer that never answers is logged and left offline, not an error:
 * the machine runs silent. */
void sid_offload_init(void);

/* False while the renderer is down. Every path short-circuits on this. */
bool sid_offload_online(void);

/* One steady-state exchange: ship `count` events and ask for `want`
 * samples. Fills `out` with the samples rendered during the PREVIOUS
 * exchange and returns how many arrived — the reply is pipelined by one
 * frame, so the first exchange legitimately returns silence. */
uint32_t sid_offload_frame(const link_event_t *events, uint32_t count, uint32_t want, int16_t *out);

/* All 25 writable SID registers, after a reset and after recovery. */
void sid_offload_push_sid_state(const uint8_t *regs25);

/* Which SID and which region the renderer is rendering for. */
void sid_offload_send_config(bool is_8580, bool pal, uint32_t sid_clock_hz, uint32_t sample_rate,
                             uint32_t cycles_per_frame);

/* Called once per frame while offline: retry, about once a second. */
void sid_offload_reprobe(void);

/* Core 1's share (sid_core1.c): called from the video output's idle loop on
 * core 1, in SRAM; a no-op in the link build (video.c calls it regardless). */
void sid_offload_core1_idle(void);

/* "SLAVE", "CORE 1" or "LOCAL": for the welcome screen and ~C sid~. */
const char *sid_offload_name(void);

/* Diagnostics: exchanges, failures, recoveries, the last exchange's stall
 * in microseconds and the renderer's own render time. */
extern uint32_t sid_offload_exchanges, sid_offload_failures, sid_offload_recoveries;
extern uint32_t sid_offload_last_stall_us, sid_offload_render_us;

#ifdef __cplusplus
}
#endif

#endif /* SID_OFFLOAD_H */
