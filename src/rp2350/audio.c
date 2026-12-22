/*
 *  audio.c - SID samples to frank-sdk's sound output, and the frame pacing
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "audio.h"
#include "ram_placement.h"

#include <stdio.h>
#include <string.h>

#include "board_config.h"
#include "frank/audio.h"
#include "frank/platform.h"
#include "frank/video.h"
#include "hardware/sync.h"
#include "pico/stdlib.h"
#include "ui.h"

/* The SID's ring: a power of two of stereo frames. Large enough for a frame
 * that arrived late and the offloaded renderer's one-frame pipeline. */
#define RING 4096
static uint32_t ring[RING] EMU_BLOCK_BSS(ring);
static volatile uint32_t ring_w, ring_r;

/* two frames of lead before the first sample: the offloaded renderer's
 * samples come a frame late, and a late frame has a frame of slack */
#define LEAD_FRAMES (2 * SID_SAMPLES_PER_FRAME)

static bool have_output;
static uint64_t paced_time_us;     /* the clock, when there is no output */
static uint32_t frames_written;

static frank_audio_out_t to_sdk(int out) {
    switch (out) {
    case C64_AUDIO_HDMI: return FRANK_AUDIO_HDMI;
    case C64_AUDIO_SPEAKER: return FRANK_AUDIO_SPEAKER;
    case C64_AUDIO_HEADPHONES: return FRANK_AUDIO_HEADPHONES;
    case C64_AUDIO_HAT: return FRANK_AUDIO_HAT;
    default: return FRANK_AUDIO_AUTO;
    }
}

bool audio_available(int out) {
    switch (out) {
    case C64_AUDIO_ANALOG: return true;
    case C64_AUDIO_HDMI: return frank_audio_available(FRANK_AUDIO_HDMI);
    case C64_AUDIO_SPEAKER: return frank_audio_available(FRANK_AUDIO_SPEAKER);
    case C64_AUDIO_HEADPHONES: return frank_audio_available(FRANK_AUDIO_HEADPHONES);
#ifdef FRANK_HAS_AUDIO_HAT
    case C64_AUDIO_HAT: return true;
#endif
    default: return false;
    }
}


void audio_init(int out, int volume) {
    int got = frank_audio_init(to_sdk(out), SID_SAMPLE_RATE);
    if (got < 0 && out != C64_AUDIO_ANALOG) got = frank_audio_init(FRANK_AUDIO_AUTO, SID_SAMPLE_RATE);
    have_output = got >= 0;
    audio_set_volume(volume);
    audio_resume();
}

void audio_switch(int out) {
    int got = frank_audio_switch(to_sdk(out), SID_SAMPLE_RATE);
    if (got < 0 && out != C64_AUDIO_ANALOG) got = frank_audio_switch(FRANK_AUDIO_AUTO, SID_SAMPLE_RATE);
    have_output = got >= 0;
    audio_resume();
}

void audio_set_volume(int volume) {
    if (volume < 0) volume = 0;
    if (volume > 16) volume = 16;
    frank_audio_set_volume((unsigned)(16 - volume));
}

const char *audio_name(void) {
    return have_output ? frank_audio_name() : "none";
}

/* ---- the renderer's sink ---- */

#if !C64_SID_CORE1
/* DigitalRenderer's output: the ring, when the SID renders here (no
 * offload) or on the Next's slave (its DigitalRenderer is compiled but
 * never used); sid_render.cpp's reply buffer when core 1 renders. */
void __not_in_flash_func(sid_renderer_output)(int16_t left, int16_t right) {
    sid_add_sample(left, right);
}
#endif

void __not_in_flash_func(sid_add_sample)(int16_t left, int16_t right) {
    uint32_t w = ring_w;
    if (w - ring_r >= RING - 1) return;   /* full: drop */
    ring[w & (RING - 1)] = (uint16_t)left | (uint32_t)(uint16_t)right << 16;
    __dmb();
    ring_w = w + 1;
}

int sid_get_buffer_fill(void) {
    return (int)(ring_w - ring_r);
}

int sid_get_buffer_free(void) {
    int room = RING - 1 - sid_get_buffer_fill();
    return room > 0 ? room : 0;
}

int sid_audio_backlog(void) {
    const int out = have_output ? (int)(FRANK_AUDIO_RING - frank_audio_free()) : 0;
    return sid_get_buffer_fill() + out;
}

static uint32_t paced_consumed;  /* the DAC's count at the last pace */
static uint64_t req_time_us;     /* the clock at the last request */
static int level_at_start;       /* frames buffered when the last frame began */
static int last_request;
uint32_t audio_starved_exits, audio_timeout_exits;   /* ~C stat~ */

int sid_audio_request_size(void) {
    /* Real time, not the DAC's count: a starved ring counts nothing, and a
     * request sized from it would ask for nothing and never refill it. The
     * timer and the DAC run from one crystal; the drift between them, and
     * the start, are taken up by a slow pull towards the lead. */
    const uint64_t now = time_us_64();
    int n = (int)((now - req_time_us) * SID_SAMPLE_RATE / 1000000u);
    req_time_us = now;
    if (n > 2 * SID_SAMPLES_PER_FRAME) n = 2 * SID_SAMPLES_PER_FRAME;   /* a long stop: no catching up */
    int pull = (LEAD_FRAMES - level_at_start) / 8;
    if (pull > 16) pull = 16;
    if (pull < -16) pull = -16;
    n += pull;
    last_request = n < 0 ? 0 : n;
    return last_request;
}

/* ---- once a frame ---- */

void audio_frame(void) {
    if (!have_output) {
        ring_r = ring_w;   /* nowhere to go */
        return;
    }
    /* contiguous runs of the ring into the output, as far as there is room */
    for (;;) {
        uint32_t r = ring_r, w = ring_w;
        if (r == w) break;
        unsigned n = w - r;
        unsigned to_end = RING - (r & (RING - 1));
        if (n > to_end) n = to_end;
        unsigned took = frank_audio_write(&ring[r & (RING - 1)], n);
        if (!took) break;
        ring_r = r + took;
        frames_written += took;
    }
}

void audio_pace(void) {
    /* The DAC's clock paces the machine: a frame ends when the output has
     * taken a frame's worth of samples since the last one (50.0 fps, as
     * the DAC runs at 44.1 kHz), unless the output has nothing left to
     * take - an emulator slower than real time does not wait on a ring it
     * already starved, it goes on at once. The renderer's request is sized
     * from the same count (sid_audio_consumed_since_last), so a slow
     * frame's extra drain is rendered back and the sound never gaps.
     * Without an output: the clock. */
    const uint64_t deadline = paced_time_us + 20000;
    if (have_output) {
        const absolute_time_t give_up = make_timeout_time_ms(40);
        for (;;) {
            const uint32_t c = frank_audio_consumed();
            if ((int32_t)(c - paced_consumed) >= SID_SAMPLES_PER_FRAME) {
                paced_consumed += SID_SAMPLES_PER_FRAME;
                if ((int32_t)(c - paced_consumed) > 2 * SID_SAMPLES_PER_FRAME) paced_consumed = c;
                break;
            }
            if (frank_audio_free() >= FRANK_AUDIO_RING - 32) {
                /* starved: nothing drains, so the DAC cannot pace. The clock
                 * does for this frame; running free here instead made the
                 * requests (sized from the time between frames) too small
                 * to ever refill the ring. */
                while (time_us_64() < deadline) frank_watchdog_feed();
                paced_consumed = c;
                audio_starved_exits++;
                break;
            }
            if (time_reached(give_up)) {
                paced_consumed = c;
                audio_timeout_exits++;
                break;
            }
            frank_watchdog_feed();
            frank_console_poll(NULL, NULL);
            tight_loop_contents();
        }
        paced_time_us = time_us_64();
        level_at_start = sid_audio_backlog();
        return;
    }
    while (time_us_64() < deadline) {
        frank_watchdog_feed();
        tight_loop_contents();
    }
    paced_time_us = time_us_64() > deadline + 20000 ? time_us_64() : deadline;
}

void audio_resume(void) {
    /* Two frames of silence ahead of the first sample: the offloaded
     * renderer's samples come a frame late, and a late frame has a frame
     * of slack. Also after a stop (a window was open): the ring ran dry
     * meanwhile, and the pacing restarts from here. */
    if (have_output) {
        static const uint32_t silence[64];
        for (int n = LEAD_FRAMES; n > 0; n -= 64) frank_audio_write(silence, n > 64 ? 64 : (unsigned)n);
        paced_consumed = frank_audio_consumed();
    }
    paced_time_us = time_us_64();
    /* the first request a frame's worth bigger: the renderer's reply is
     * pipelined one exchange behind, and the pace's first wait drains a
     * frame before anything rendered arrives */
    req_time_us = paced_time_us - 20000;
    level_at_start = sid_audio_backlog();
}

uint32_t audio_frames_written(void) {
    return frames_written;
}

void audio_report(void) {
    printf("audio: backlog %d (output %u of %u, ring %d), level at frame start %d, last request %d, "
           "starved exits %lu, timeouts %lu\n", sid_audio_backlog(),
           have_output ? (unsigned)(FRANK_AUDIO_RING - frank_audio_free()) : 0u, (unsigned)FRANK_AUDIO_RING,
           sid_get_buffer_fill(), level_at_start, last_request, (unsigned long)audio_starved_exits,
           (unsigned long)audio_timeout_exits);
}

/* DEL held at power-on (frank-sdk: plain DVI this boot, no HDMI sound): a
 * saved HDMI sound back to Auto, now and saved, so the next boots start in
 * DVI too */
void audio_dvi_check(void) {
    static bool done;
    if (done || !frank_video_dvi_forced()) return;
    done = true;
    if (ui_cfg.audio != C64_AUDIO_HDMI) return;
    ui_cfg.audio = C64_AUDIO_ANALOG;
    audio_switch(C64_AUDIO_ANALOG);
    ui_cfg_save();
    printf("audio: DEL at power-on: auto, saved\n");
}
