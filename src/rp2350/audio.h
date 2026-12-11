/*
 *  audio.h - SID samples to frank-sdk's sound output, and the frame pacing
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  The SID renderer emits through sid_add_sample() into a ring here (one
 *  writer: the emulation, or the exchange that brings the offloaded
 *  renderer's samples). Once a frame audio_frame() moves the ring into
 *  frank_audio's ring, which the output (I2S DAC, PWM, HDMI) drains at
 *  44.1 kHz; and audio_pace() holds the emulator until the output has
 *  taken a frame's worth, which is what keeps it at 50 fps and the sound
 *  continuous. Without a sound output the pacing falls back to the clock.
 */
#ifndef AUDIO_H
#define AUDIO_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* out: a C64_AUDIO_* choice (ui_cfg.h); volume 0..16, 16 full. */
void audio_init(int out, int volume);
/* The same at run time: the output stopped and restarted. */
void audio_switch(int out);
/* From the input poll: after DEL at power-on (DVI), the sound off HDMI */
void audio_dvi_check(void);
void audio_set_volume(int volume);
const char *audio_name(void);      /* frank-sdk's name of the output in use */
bool audio_available(int out);     /* can this board (this build) play through out */

/* After each emulated frame: the ring into the output. */
void audio_frame(void);
/* Then hold until the output has consumed a frame, or 20 ms passed with
 * no output (also feeds the watchdog and polls the console meanwhile). */
void audio_pace(void);
/* The emulator was stopped (a UI was open): start the pacing afresh. */
void audio_resume(void);

/* The renderer's sink (also reached from sid_link.cpp and sid_core1.c). */
void sid_add_sample(int16_t left, int16_t right);
int sid_get_buffer_fill(void);
int sid_get_buffer_free(void);
/* Frames buffered towards the output altogether: this ring and the output's. */
int sid_audio_backlog(void);
/* How many frames the offloaded renderer should render this exchange: the
 * real time since the last one (882 at speed, more after a slow frame, so
 * the sound never gaps), pulled slowly towards the lead. */
int sid_audio_request_size(void);

/* Frames the emulator produced and the output took so far, for ~C stat~. */
uint32_t audio_frames_written(void);
void audio_report(void);   /* the pacing's state, for ~C stat~ */

#ifdef __cplusplus
}
#endif

#endif /* AUDIO_H */
