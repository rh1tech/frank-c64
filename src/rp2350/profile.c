/*
 *  profile.c - Per-subsystem frame profiler for FRANK C64 on RP2350
 *
 *  FRANK C64 - Commodore 64 Emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 */

#include "profile.h"

#if PROFILE_ENABLED

#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"
#include "hardware/clocks.h"

#include "font6x8.h"
#include "video.h"

/* ARMv8-M debug block. Addressed directly rather than through CMSIS so
 * this file does not depend on which core headers the SDK exposes. */
#define DEMCR      (*(volatile uint32_t *)0xE000EDFCu)
#define DWT_CTRL   (*(volatile uint32_t *)0xE0001000u)
#define DWT_CYCCNT (*(volatile uint32_t *)0xE0001004u)
#define DWT_LAR    (*(volatile uint32_t *)0xE0001FB0u)

#define DEMCR_TRCENA      (1u << 24)
#define DWT_CTRL_CYCCNTENA (1u << 0)
#define DWT_UNLOCK_KEY    0xC5ACCE55u

/* The C64's yellow over the picture */
#define PROF_OVERLAY_COLOR 7

uint32_t prof_acc[PROF_COUNT];
uint32_t prof_mark;

static uint32_t cycles_per_us = 1;      /* latched at prof_init()        */
static bool     cyccnt_ok;              /* false: every figure reads 0   */

static uint32_t frame_mark;             /* cycle stamp at frame start    */
static uint32_t frame_total;            /* summed frame cycles this sec  */
static uint32_t frame_worst;            /* worst single frame this sec   */
static uint32_t frame_count;

/* Work-only distribution: 100 us bins, with >=40 ms in the final bin. */
#define WORK_BIN_US 100u
#define WORK_BINS 401u
static uint32_t work_hist[WORK_BINS];
static uint32_t frame_audio_mark;
static uint32_t work_worst;
static uint32_t work_late;

static uint32_t last_report_us;

/* Rendered once per report and redrawn every frame by prof_overlay(),
 * because the VIC repaints the whole picture underneath it. */
static char overlay_l0[56];
static char overlay_l1[56];

void prof_init(void)
{
    DWT_LAR = DWT_UNLOCK_KEY;       /* no-op where the register is absent */
    DEMCR |= DEMCR_TRCENA;
    DWT_CYCCNT = 0;
    DWT_CTRL |= DWT_CTRL_CYCCNTENA;

    /* The counter is only writable with TRCENA set and it does not exist
     * at all on some debug configurations. Prove it is running before
     * trusting anything it says. */
    uint32_t a = DWT_CYCCNT;
    for (volatile int i = 0; i < 64; ++i) { }
    cyccnt_ok = (DWT_CYCCNT != a);

    cycles_per_us = (uint32_t)(clock_get_hz(clk_sys) / 1000000u);
    if (cycles_per_us == 0) {
        cycles_per_us = 1;
    }

    memset(prof_acc, 0, sizeof(prof_acc));
    last_report_us = time_us_32();

    printf("[prof] profiler %s, clk_sys %lu MHz\n",
           cyccnt_ok ? "armed" : "UNAVAILABLE (DWT cycle counter is dead)",
           (unsigned long)cycles_per_us);

    overlay_l0[0] = '\0';
    overlay_l1[0] = '\0';
}

void prof_frame_begin(void)
{
    frame_audio_mark = prof_acc[PROF_AUDIO];
    frame_mark = prof_cycles();
}

void prof_frame_end(void)
{
    uint32_t elapsed = prof_cycles() - frame_mark;

    frame_total += elapsed;
    frame_count++;

    if (elapsed > frame_worst) {
        frame_worst = elapsed;
    }

    uint32_t work = elapsed - (prof_acc[PROF_AUDIO] - frame_audio_mark);
    uint32_t bin = work / (cycles_per_us * WORK_BIN_US);
    if (bin >= WORK_BINS) {
        bin = WORK_BINS - 1;
    }
    work_hist[bin]++;
    if (work > work_worst) {
        work_worst = work;
    }
    if (work > cycles_per_us * 20000u) {
        work_late++;
    }
}

static inline uint32_t to_us(uint32_t cycles)
{
    return cycles / cycles_per_us;
}

void prof_report(void)
{
    uint32_t now = time_us_32();
    uint32_t span = now - last_report_us;

    if (span < 1000000u || frame_count == 0) {
        return;
    }
    last_report_us = now;

    uint32_t n = frame_count;
    uint32_t frame_us = to_us(frame_total / n);
    uint32_t worst_us = to_us(frame_worst);

    uint32_t part_us[PROF_COUNT];
    uint32_t parts_total = 0;
    for (int i = 0; i < PROF_COUNT; ++i) {
        part_us[i] = to_us(prof_acc[i] / n);
        parts_total += part_us[i];
    }
    /* Everything inside the frame that no bucket claimed: the run loop
     * itself, the disk UI, interrupts landing on core 0. */
    uint32_t other_us = (frame_us > parts_total) ? (frame_us - parts_total) : 0;

    /*
     * PROF_AUDIO is a WAIT, not work.
     *
     * sid_i2s_update() blocks until the I2S DMA has drained, which is
     * what paces the emulator to real time. Measured at 504 MHz it is
     * ~86% of the frame, dwarfing everything else. Reporting it in the
     * same total as the emulation buckets made the overlay's frame
     * figure and its per-bucket figures disagree by an order of
     * magnitude, and cost real time to unpick.
     *
     * So "emu" is the number that answers "how much room is left":
     * the work the emulator actually does, excluding the wait it does
     * afterwards. The frame figure keeps its original meaning.
     */
    uint32_t emu_us = part_us[PROF_VIC] + part_us[PROF_CPU]
                    + part_us[PROF_SID] + part_us[PROF_CIA]
                    + part_us[PROF_1541] + part_us[PROF_INPUT]
                    + other_us;

    /* fps to one decimal without dragging in float printf. */
    uint32_t fps_x10 = (uint32_t)(((uint64_t)n * 10000000u) / span);

    uint32_t rank = n - n / 20u;  /* nearest-rank p95 */
    uint32_t p95_bin = 0;
    while (p95_bin < WORK_BINS - 1 && rank > work_hist[p95_bin]) {
        rank -= work_hist[p95_bin++];
    }
    bool p95_overflow = p95_bin == WORK_BINS - 1;
    uint32_t p95_us = (p95_bin + (p95_overflow ? 0u : 1u)) * WORK_BIN_US;

    printf("[prof] %lu.%lufps emu %luus frame %luus (worst %lu) | "
           "vic %lu cpu %lu sid %lu cia %lu d1541 %lu in %lu aud(wait) %lu other %lu | "
           "work p95%s%luus max %luus >20ms %lu/%lu\n",
           (unsigned long)(fps_x10 / 10), (unsigned long)(fps_x10 % 10),
           (unsigned long)emu_us,
           (unsigned long)frame_us, (unsigned long)worst_us,
           (unsigned long)part_us[PROF_VIC],
           (unsigned long)part_us[PROF_CPU],
           (unsigned long)part_us[PROF_SID],
           (unsigned long)part_us[PROF_CIA],
           (unsigned long)part_us[PROF_1541],
           (unsigned long)part_us[PROF_INPUT],
           (unsigned long)part_us[PROF_AUDIO],
           (unsigned long)other_us,
           p95_overflow ? ">=" : "<",
           (unsigned long)p95_us,
           (unsigned long)to_us(work_worst),
           (unsigned long)work_late,
           (unsigned long)n);

    snprintf(overlay_l0, sizeof(overlay_l0),
             "%lu.%luFPS EMU %lu.%luMS WAIT %lu.%luMS",
             (unsigned long)(fps_x10 / 10), (unsigned long)(fps_x10 % 10),
             (unsigned long)(emu_us / 1000), (unsigned long)((emu_us % 1000) / 100),
             (unsigned long)(part_us[PROF_AUDIO] / 1000),
             (unsigned long)((part_us[PROF_AUDIO] % 1000) / 100));

    snprintf(overlay_l1, sizeof(overlay_l1),
             "VIC%lu CPU%lu SID%lu CIA%lu D%lu OTH%lu",
             (unsigned long)part_us[PROF_VIC],
             (unsigned long)part_us[PROF_CPU],
             (unsigned long)part_us[PROF_SID],
             (unsigned long)part_us[PROF_CIA],
             (unsigned long)part_us[PROF_1541],
             (unsigned long)other_us);

    memset(prof_acc, 0, sizeof(prof_acc));
    frame_total = 0;
    frame_worst = 0;
    frame_count = 0;
    memset(work_hist, 0, sizeof(work_hist));
    work_worst = work_late = 0;
}

/* 6x8 text straight into the VIC's picture (video_row), over this frame */
static void overlay_text(int x, int y, const char *t)
{
    for (; *t && x + 6 <= 320; t++, x += 6) {
        const unsigned c = (unsigned char)*t;
        if (c < 32 || c > 126) continue;
        for (int r = 0; r < 8; r++)
            for (int k = 0; k < 6; k++)
                if (font6x8[c - 32][r] & (0x80 >> k)) video_row(y + r)[x + k] = PROF_OVERLAY_COLOR;
    }
}

void prof_overlay(void)
{
    if (overlay_l0[0] == '\0') {
        return;
    }
    overlay_text(2, 2, overlay_l0);
    overlay_text(2, 12, overlay_l1);
}

#endif /* PROFILE_ENABLED */
