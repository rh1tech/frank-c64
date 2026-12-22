/*
 *  sid_link.cpp - the emulation core's half of the SID seam
 *
 *  FRANK C64 - Commodore 64 Emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  Replaces DigitalRenderer when the SID renders elsewhere (the Next's
 *  slave, or core 1: sid_offload.h). Instead of generating samples it
 *  records every $D400..$D41C write with the cycle it happened at, and
 *  once per frame trades that list for the samples the slave rendered
 *  from the previous one.
 *
 *  Reads need nothing from here: MOS6581 answers $D419..$D41C from its
 *  own master-side model (src/SID.h:227), so this class is write-only
 *  and the link is never in a read path. See docs/C2_SID_SPLIT.md.
 *
 *  Only built when the SID is offloaded (C64_SID_OFFLOAD).
 */

#include "../sysdeps.h"
#include "ram_placement.h"
#include "../SID.h"
#include "../Prefs.h"
#include "../board_config.h"

extern "C" {
#include "debug_log.h"
#include "pico/stdlib.h"
#include "sid_offload.h"
#include "audio.h"

}

#include <cstring>

/*
 * Cycle within the current frame, maintained by the emulation loop in
 * C64_rp2350.cpp. Frodo Lite advances the CPU a whole raster line at a
 * time, so this has line granularity — which is exactly the resolution
 * DigitalRenderer::EmulateLine() already worked at when it sampled
 * mode_vol and res_filt once per line. Nothing is lost.
 *
 * Under Frodo SC it becomes a true per-cycle value, and the timestamps
 * get finer without this file changing.
 */
extern "C" { uint32_t sid_link_frame_cycle = 0; uint32_t sid_link_cycle_now(void); }

// PAL: 44100 / 50 = 882 samples per frame.
static constexpr uint32_t SAMPLES_PER_FRAME = 882;


static link_event_t __attribute__((aligned(4))) events[LINK_MAX_EVENTS] EMU_BLOCK_BSS(events);
static uint32_t     event_count;
static uint32_t     events_dropped;

static int16_t __attribute__((aligned(4))) rx_samples[LINK_MAX_SAMPLES + 2] EMU_BLOCK_BSS(rx_samples);

class LinkRenderer : public SIDRenderer {
public:
    LinkRenderer(MOS6581 *sid) : the_sid(sid)
    {
        memset(regs, 0, sizeof(regs));
        event_count = 0;

        // Send the config here, not only from NewPrefs(). Nothing calls
        // NewPrefs during startup — C64::NewPrefs is only reached when
        // preferences actually change — so a slave that was told nothing
        // would render with its own defaults, which is NTSC. On a PAL
        // machine that misplaces every event timestamp by the ratio of
        // 263 lines to 312.
        send_config();
    }

    void Reset() override
    {
        memset(regs, 0, sizeof(regs));
        event_count = 0;
        push_event(LINK_EV_SID_RESET, 0, 0);
    }

    void EmulateLine() override
    {
        // Nothing per line. The exchange is once per frame, in
        // sid_link_end_frame(); doing it here would be 312 doorbell
        // round trips per frame against a 139 us control round trip.
    }

    void WriteRegister(uint16_t adr, uint8_t byte) override
    {
        if (adr < LINK_SID_REGS) {
            regs[adr] = byte;
        }
        push_event(LINK_EV_SID_WRITE, byte, adr);
    }

    void NewPrefs(const Prefs *prefs) override
    {
        send_config(prefs->SIDType == SIDTYPE_DIGITAL_8580);
    }

    static void send_config(bool is_8580 = (ThePrefs.SIDType == SIDTYPE_DIGITAL_8580))
    {
        sid_offload_send_config(is_8580,
                                C64_SCREEN_FREQ == 50,
                                C64_CPU_FREQ, SID_SAMPLE_RATE,
                                C64_CYCLES_PER_FRAME);
    }

    void Pause() override {}
    void Resume() override {}

    const uint8_t *shadow() const { return regs; }

private:
    static void push_event(uint8_t type, uint8_t val, uint16_t addr)
    {
        if (event_count >= LINK_MAX_EVENTS) {
            // Truncate rather than drop the frame. Losing the tail of a
            // frame's writes degrades one frame of sound; losing frame
            // alignment desynchronises every exchange after it.
            events_dropped++;
            return;
        }
        link_event_t *e = &events[event_count++];
        e->cycles = sid_link_cycle_now();
        e->type   = type;
        e->val    = val;
        e->addr   = addr;
    }

    MOS6581 *the_sid;
    uint8_t  regs[LINK_SID_REGS];
};

static LinkRenderer *g_renderer;

// Factory, called from MOS6581::open_close_renderer().
SIDRenderer *sid_link_create_renderer(MOS6581 *sid)
{
    g_renderer = new LinkRenderer(sid);
    return g_renderer;
}

extern "C" {

/*
 * End of an emulated frame: trade this frame's events for the samples
 * the slave rendered from the previous one.
 *
 * How many samples to ask for is not a constant. The emulator does not
 * always hit 50 fps, and when it runs slow a frame legitimately owes
 * more than one frame's worth of audio — serving that with silence is
 * what made frank-snes's Doom mostly silent until they sized the
 * request from what the ring had actually consumed. So: ask for a
 * frame's worth, plus however far the backlog has fallen below target.
 */
void sid_link_end_frame(void)
{
    sid_link_frame_cycle = 0;

    if (!sid_offload_online()) {
        // Offline is not permanent. Retry about once a second; the
        // machine runs silent in the meantime rather than stalling.
        sid_offload_reprobe();
        event_count = 0;
        return;
    }

    // Ask for the real time since the last exchange: 882 at speed, more
    // after a slow frame, so the ring is refilled by what drained
    // (frank-snes's rule, on the clock: audio.c). A fixed frame's worth
    // left a slow frame's gap for good; a target backlog measured here, at
    // the end of emulation, depended on how long the frame took and had
    // core 1 rendering 2048 samples a frame.
    int want = sid_audio_request_size();
    if (want < 0) {
        want = 0;
    }
    if (want > (int)LINK_MAX_SAMPLES) {
        want = LINK_MAX_SAMPLES;
    }

    // Never ask for more than the ring can absorb. Samples that arrive
    // with nowhere to go are not spare audio — the slave has already
    // advanced its renderer past them, so dropping one is skipping
    // forward in the music, which is audible.
    int room = sid_get_buffer_free();
    if (want > room) {
        want = room;
    }

    uint32_t got = sid_offload_frame(events, event_count,
                                     (uint32_t)want, rx_samples);
    event_count = 0;

    // The C64 has one SID. The ring is stereo only because the DAC is.
    for (uint32_t i = 0; i < got; ++i) {
        sid_add_sample(rx_samples[i], rx_samples[i]);
    }
}

/* Push the register shadow, for reset and post-recovery resync. */
void sid_link_push_state(void)
{
    if (g_renderer) {
        sid_offload_push_sid_state(g_renderer->shadow());
    }
}

uint32_t sid_link_events_dropped(void) { return events_dropped; }

}  // extern "C"
