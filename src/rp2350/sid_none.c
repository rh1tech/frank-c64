/*
 *  sid_none.c - no SID offload: the renderer on the emulation core
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  The A/B control (C64_SID_OFFLOAD=none): MOS6581 drives its DigitalRenderer
 *  on core 0 as upstream Frodo does, and the seam's functions are the empty
 *  shapes the platform layer calls regardless.
 */
#include "sid_offload.h"

uint32_t sid_offload_exchanges, sid_offload_failures, sid_offload_recoveries;
uint32_t sid_offload_last_stall_us, sid_offload_render_us;

void sid_offload_init(void) {}
bool sid_offload_online(void) { return true; }
uint32_t sid_offload_frame(const link_event_t *events, uint32_t count, uint32_t want, int16_t *out) {
    (void)events; (void)count; (void)want; (void)out;
    return 0;
}
void sid_offload_push_sid_state(const uint8_t *regs25) { (void)regs25; }
void sid_offload_send_config(bool is_8580, bool pal, uint32_t sid_clock_hz, uint32_t sample_rate,
                             uint32_t cycles_per_frame) {
    (void)is_8580; (void)pal; (void)sid_clock_hz; (void)sample_rate; (void)cycles_per_frame;
}
void sid_offload_reprobe(void) {}
void sid_offload_core1_idle(void) {}
const char *sid_offload_name(void) { return "LOCAL"; }
