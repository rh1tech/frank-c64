/*
 *  profile.h - Per-subsystem frame profiler for FRANK C64 on RP2350
 *
 *  FRANK C64 - Commodore 64 Emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  Compiled to nothing unless PROFILE_ENABLED is 1 (cmake -DPROFILE=ON).
 *
 *  The instrument is the Cortex-M33 DWT cycle counter, not the 1 us
 *  system timer: a raster line costs a few microseconds of host time, so
 *  microsecond quantisation would swamp the per-line buckets it is meant
 *  to separate.
 *
 *  Buckets partition the timeline rather than nesting. PROF_START() takes
 *  a timestamp and each PROF_TICK(id) charges everything since the last
 *  boundary to `id` and re-stamps - one counter read per boundary instead
 *  of two, and no way to leave a bucket open.
 *
 *  Output goes to whichever stdio backend the build enabled. With
 *  USB_HID_ENABLED=ON the USB port is a host and CDC is gone, so a
 *  profiling build wants either -DUSB_HID_ENABLED=OFF (console over CDC)
 *  or -DUART_ENABLED=ON (console over UART0).
 */

#ifndef PROFILE_H
#define PROFILE_H

#include <stdint.h>

#ifndef PROFILE_ENABLED
#define PROFILE_ENABLED 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Bucket order is report order. */
typedef enum {
    PROF_VIC = 0,   /* MOS6569::EmulateLine / EmulateCycle          */
    PROF_SID,       /* MOS6581::EmulateLine (sample generation)     */
    PROF_CIA,       /* both CIAs                                    */
    PROF_CPU,       /* MOS6510                                      */
    PROF_1541,      /* MOS6502_1541 + VIA + GCR, when Emul1541Proc  */
    PROF_INPUT,     /* keyboard/gamepad poll                        */
    PROF_AUDIO,     /* sid_i2s_update: ring -> I2S                  */
    PROF_COUNT
} prof_id_t;

#if PROFILE_ENABLED

/*
 * Enable the cycle counter and latch clk_sys. Call once, after
 * set_sys_clock_khz() - the cycles-to-microseconds conversion is fixed
 * at this point and a later clock change would silently rescale every
 * number the profiler prints.
 */
void prof_init(void);

/* Whole-frame wall clock, excluding the main loop's frame pacing. */
void prof_frame_begin(void);
void prof_frame_end(void);

/*
 * Print one line per second and reset the accumulators. Safe to call
 * every frame; it decides for itself when a second has passed.
 *
 * Call it after prof_frame_end(), which is where the main loop has it:
 * the print blocks on the console for a long time by emulator standards,
 * and outside the measured interval it cannot inflate the frame figures.
 * It does still eat into that frame's pacing slack, so a profiling build
 * is marginally more likely to run late once a second.
 */
void prof_report(void);

/* Draw the last report over the emulated screen. Call after the frame. */
void prof_overlay(void);

/* Internal - the macros below are the interface. */
extern uint32_t prof_acc[PROF_COUNT];
extern uint32_t prof_mark;

static inline uint32_t prof_cycles(void)
{
    return *(volatile uint32_t *)0xE0001004u;   /* DWT->CYCCNT */
}

#define PROF_START()   do { prof_mark = prof_cycles(); } while (0)

#define PROF_TICK(id)  do {                             \
        uint32_t now_ = prof_cycles();                  \
        prof_acc[id] += now_ - prof_mark;               \
        prof_mark = now_;                               \
    } while (0)

#else /* !PROFILE_ENABLED */

#define PROF_START()   do { } while (0)
#define PROF_TICK(id)  do { (void)(id); } while (0)

static inline void prof_init(void) {}
static inline void prof_frame_begin(void) {}
static inline void prof_frame_end(void) {}
static inline void prof_report(void) {}
static inline void prof_overlay(void) {}

#endif /* PROFILE_ENABLED */

#ifdef __cplusplus
}
#endif

#endif /* PROFILE_H */
