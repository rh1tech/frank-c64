/*
 *  c64_link_proto.h - the SID seam's wire protocol
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  What crosses between the emulation core and the SID renderer, whether
 *  the renderer is the Next's slave (over frank-sdk's link: its control
 *  frames, link_proto.h, carry these as operations from LINK_OP_USER up)
 *  or core 1 of the same chip (the same structures, in SRAM).
 *
 *  The steady-state exchange is one C64_OP_FRAME per emulated frame,
 *  carrying that frame's SID register writes one way and the *previous*
 *  frame's samples the other. See docs/C2_SID_SPLIT.md.
 *
 *  Why the seam is here and not at $D400: the 6510 reaches the SID through
 *  29 registers, and only four read back ($D419..$D41C). Frodo answers all
 *  four from a master-side model (MOS6581::read_osc3/read_env3), so the
 *  read path needs zero traffic and everything crossing is fire-and-forget.
 */
#ifndef C64_LINK_PROTO_H
#define C64_LINK_PROTO_H

#include <stdint.h>

#ifdef C64_SID_LINK
#include "link_proto.h"   /* frank-sdk: LINK_OP_USER, link_hdr_t */
#endif
#ifndef LINK_OP_USER
#define LINK_OP_USER 0x0100
#endif
#ifndef LINK_ALIGN4
#define LINK_ALIGN4(n) (((n) + 3u) & ~3u)
#endif

/* ---- Operations (the slave's, on top of frank-sdk's HELLO/ECHO/REBOOT) ---- */
enum {
    C64_OP_RESET         = LINK_OP_USER + 0x10,  /* M->S: reset the SID              */
    C64_OP_RESET_ACK     = LINK_OP_USER + 0x11,
    C64_OP_CONFIG        = LINK_OP_USER + 0x12,  /* M->S: payload link_sid_config_t  */
    C64_OP_CONFIG_ACK    = LINK_OP_USER + 0x13,
    /* Steady state. arg0 = event count to follow as bulk, arg1 = how many
     * samples the master wants back. The reply carries the samples the
     * slave rendered during the *previous* exchange. */
    C64_OP_FRAME         = LINK_OP_USER + 0x30,  /* M->S: header, then the event bulk */
    C64_OP_FRAME_ACK     = LINK_OP_USER + 0x31,  /* S->M: link_frame_reply_t, then the
                                                  *       mono sample bulk            */
    /* Full register push, after a reset and after link recovery. Payload:
     * all 25 writable SID registers in order. */
    C64_OP_SID_STATE     = LINK_OP_USER + 0x32,
    C64_OP_SID_STATE_ACK = LINK_OP_USER + 0x33,
};

/* ---- The event stream ----
 *
 * Every write to $D400..$D41C becomes one of these, tagged with the cycle
 * within the frame at which it happened. The renderer replays them in
 * timestamp order, which is what makes rendering a frame late equivalent to
 * rendering inline. The timestamp is what buys the accuracy: a
 * cycle-stamped list reproduces $D418 digi players that write faster than
 * once per raster line, where a per-line renderer aliases them. */
enum {
    LINK_EV_SID_WRITE = 0x01,  /* addr = register 0..0x1C, val = data  */
    LINK_EV_SID_RESET = 0x02,  /* val, addr unused                     */
    LINK_EV_RUN_UNTIL = 0x03,  /* time marker: advance to `cycles`     */
};

typedef struct __attribute__((packed)) {
    uint32_t cycles;   /* cycle within the frame, 0 .. cycles_per_frame */
    uint8_t  type;     /* LINK_EV_*                                     */
    uint8_t  val;
    uint16_t addr;
} link_event_t;

/* ---- Payload: what the renderer needs to render the same sound ---- */
typedef struct __attribute__((packed)) {
    uint8_t  sid_type;           /* 0 = 6581, 1 = 8580                  */
    uint8_t  region_pal;         /* 1 = PAL (312 lines), 0 = NTSC (263) */
    uint8_t  filters_enabled;
    uint8_t  reserved;
    uint32_t sid_clock_hz;       /* 985248 PAL / 1022727 NTSC           */
    uint32_t sample_rate;        /* 44100                               */
    uint32_t cycles_per_frame;   /* the span event timestamps span      */
} link_sid_config_t;

/* ---- Payload: what came back with C64_OP_FRAME_ACK ----
 * Mono samples: the C64 has one SID. */
typedef struct __attribute__((packed)) {
    uint32_t seq;              /* which exchange these samples belong to */
    uint32_t samples;          /* mono int16 samples that follow         */
    uint32_t events_replayed;  /* what the renderer actually consumed    */
    uint32_t render_us;        /* how long the renderer spent            */
    uint32_t overflows;        /* frames whose event list was truncated  */
    uint32_t underruns;        /* asked for more samples than rendered   */
} link_frame_reply_t;

/* Upper bound on SID writes in one frame. Ordinary music drivers write
 * 25-ish registers a frame; a sample-per-raster-line $D418 digi player
 * emits 312, the fastest NMI players about 1000. A frame that would exceed
 * this is truncated, not dropped: losing frame alignment would
 * desynchronise every exchange after it. */
#define LINK_MAX_EVENTS     2048u
#define LINK_EVENT_BYTES    (LINK_MAX_EVENTS * sizeof(link_event_t))

/* Samples per reply. PAL is 882 a frame; the ceiling is higher because the
 * master sizes each request from what the audio ring consumed: an emulator
 * below 50 fps owes more than a frame's worth. Over two frames would turn
 * into latency and then a dropped link on the handshake timeout. */
#define LINK_MAX_SAMPLES    2048u
#define LINK_AUDIO_BYTES    (LINK_MAX_SAMPLES * sizeof(int16_t))

/* All 25 writable SID registers, for C64_OP_SID_STATE. */
#define LINK_SID_REGS       25u

#endif /* C64_LINK_PROTO_H */
