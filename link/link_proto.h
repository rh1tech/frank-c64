/*
 * FRANK C64 — C2 inter-processor sound link
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * link_proto.h — wire protocol between the C2 master (6510, VIC-II, CIAs,
 * video, SD, input, I2S) and the C2 slave (SID).
 *
 * This is the only file in link/ that is emulator-specific. link_bus.*,
 * link_session.* and link_proto.c are frank-genesis's, unchanged, because
 * the board is the same silicon and the transport does not know what it
 * is carrying.
 *
 * Control frames use the doorbell handshake from link_bus.h:
 *
 *   master                              slave
 *   ------                              -----
 *   DB_MS = 1  ------------------------>  sees DB_MS, arms RX
 *   waits for DB_SM  <-----------------   DB_SM = 1  ("armed")
 *   VALID_A=1, stream, VALID_A=0
 *   DB_MS = 0  ------------------------>  RX DMA completes
 *                    <-----------------   DB_SM = 0
 *
 * Nothing depends on the two chips agreeing about absolute time, so the
 * slave can boot seconds after the master and still join cleanly.
 *
 * The steady-state exchange is one LINK_OP_FRAME per emulated frame,
 * carrying that frame's SID register writes one way and the *previous*
 * frame's samples the other. See docs/C2_SID_SPLIT.md.
 *
 * ---------------------------------------------------------------------
 * Why the seam is here and not at $D400
 *
 * The 6510 reaches the SID through 29 registers, and only four of them
 * read back: $D419/$D41A (paddles, unimplemented), $D41B (voice 3
 * oscillator) and $D41C (voice 3 envelope). Frodo already answers all
 * four from a master-side model — MOS6581::update_osc3(), read_osc3(),
 * read_env3() and fake_v3_eg_state in src/SID.h — because the renderer
 * runs at the output sample rate and cannot be asked for a value at an
 * arbitrary cycle.
 *
 * So the read path needs *zero* link traffic, and everything crossing
 * the wire is fire-and-forget. That is a far better ratio than the SNES
 * had at $2140..$2143, where the 65816 spins on the SPC700 handshake.
 * ---------------------------------------------------------------------
 */
#ifndef LINK_PROTO_H
#define LINK_PROTO_H

#include <stdint.h>

#define LINK_MAGIC        0x44495336u   /* "6SID" little-endian */
#define LINK_PROTO_VER    1u

/* Fixed control-frame size. Must be a multiple of 4 (PIO autopush is
 * 32-bit) and large enough for the biggest payload struct below. */
#define LINK_CTRL_BYTES   128u

/* ---- Opcodes ---- */
enum {
    LINK_OP_HELLO        = 0x0001,  /* M->S: are you there?               */
    LINK_OP_HELLO_ACK    = 0x0002,  /* S->M: payload link_node_info_t     */

    LINK_OP_RESET        = 0x0010,  /* M->S: reset the SID                */
    LINK_OP_RESET_ACK    = 0x0011,

    LINK_OP_CONFIG       = 0x0012,  /* M->S: payload link_sid_config_t    */
    LINK_OP_CONFIG_ACK   = 0x0013,

    /* Steady state. arg0 = event count to follow as bulk, arg1 = how many
     * samples the master wants back. The reply carries the samples the
     * slave rendered during the *previous* exchange; see the pipelining
     * note at LINK_MAX_SAMPLES. */
    LINK_OP_FRAME        = 0x0030,  /* M->S: header, then the event bulk  */
    LINK_OP_FRAME_ACK    = 0x0031,  /* S->M: link_frame_reply_t, then the
                                     *       mono sample bulk             */

    /* Full register push, used after a reset and after link recovery.
     * Payload is all 25 writable SID registers in order. Not a normal
     * part of the steady state. */
    LINK_OP_SID_STATE    = 0x0032,
    LINK_OP_SID_STATE_ACK= 0x0033,

    LINK_OP_PING         = 0x0040,  /* M->S: liveness / latency probe     */
    LINK_OP_PONG         = 0x0041,
};

/* ---- Frame header (24 bytes), followed by payload, zero-padded to
 *      LINK_CTRL_BYTES. ---- */
typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t op;
    uint16_t proto_ver;
    uint32_t seq;
    uint32_t arg0;
    uint32_t arg1;
    uint32_t crc;      /* CRC-32 of the whole frame with crc treated as 0 */
} link_hdr_t;

#define LINK_PAYLOAD_BYTES (LINK_CTRL_BYTES - sizeof(link_hdr_t))

/* =====================================================================
 * The event stream
 *
 * Every master-side write to $D400..$D41C becomes one of these, tagged
 * with the cycle within the frame at which it happened. The slave
 * replays them in timestamp order, which is what makes rendering a frame
 * late equivalent to rendering inline — the SID sees the same writes at
 * the same emulated times either way.
 *
 * The timestamp is what buys the accuracy, not just the ordering. Frodo's
 * single-chip renderer samples mode_vol and res_filt once per raster line
 * (DigitalRenderer::EmulateLine) precisely because it cannot place a
 * write more finely than that. A cycle-stamped event list can, so digi
 * playback that writes $D418 faster than once per line is reproduced
 * rather than aliased — and $D418 digis are the case where the
 * single-chip renderer is most audibly wrong.
 *
 * Layout is deliberately identical to frank-genesis's link_event_t so
 * the transport, its DMA alignment rules and its buffer sizing all carry
 * over unexamined.
 * ===================================================================== */
enum {
    LINK_EV_SID_WRITE    = 0x01,  /* addr = register 0..0x1C, val = data  */
    LINK_EV_SID_RESET    = 0x02,  /* val, addr unused                     */
    LINK_EV_RUN_UNTIL    = 0x03,  /* time marker: advance the SID to
                                   * `cycles` with no register change     */
};

typedef struct __attribute__((packed)) {
    uint32_t cycles;   /* cycle within the frame, 0 .. cycles_per_frame */
    uint8_t  type;     /* LINK_EV_*                                     */
    uint8_t  val;
    uint16_t addr;
} link_event_t;

/* ---- Payload: who am I ---- */
typedef struct __attribute__((packed)) {
    uint8_t  chip_id[8];
    uint8_t  package_is_a;     /* 1 = QFN-60 (RP2350A) — the slave  */
    uint8_t  rp2350_rev;
    uint16_t fw_version;       /* (major << 8) | minor              */
    uint32_t sys_clk_hz;
    uint32_t psram_bytes;      /* 0 if the probe failed             */
    uint32_t proto_ver;
} link_node_info_t;

/* ---- Payload: what the slave needs to render the same sound ----
 *
 * sys_clk_hz in link_node_info_t is checked against the master's at
 * HELLO and a mismatch is fatal: the receiving PIO program has to finish
 * its three-instruction loop inside the transmitter's byte period, and
 * each side derives that from its own system clock. Mismatched clocks
 * give a link that works in one direction and drops bytes in the other,
 * which is far harder to diagnose than a refusal to start.
 */
typedef struct __attribute__((packed)) {
    uint8_t  sid_type;           /* 0 = 6581, 1 = 8580                  */
    uint8_t  region_pal;         /* 1 = PAL (312 lines), 0 = NTSC (263) */
    uint8_t  filters_enabled;
    uint8_t  reserved;
    uint32_t sid_clock_hz;       /* 985248 PAL / 1022727 NTSC           */
    uint32_t sample_rate;        /* 44100                               */
    uint32_t cycles_per_frame;   /* the span event timestamps span      */
} link_sid_config_t;

/* ---- Payload: what came back with LINK_OP_FRAME_ACK ----
 *
 * The slave returns mono samples. The C64 has one SID, and the master's
 * ring buffer is stereo only because the I2S DAC is — duplicating a mono
 * sample to two channels is one instruction on the master and would be
 * twice the bytes on the wire. */
typedef struct __attribute__((packed)) {
    uint32_t seq;              /* which exchange these samples belong to */
    uint32_t samples;          /* mono int16 samples that follow         */
    uint32_t events_replayed;  /* what the slave actually consumed       */
    uint32_t render_us;        /* how long the slave spent rendering     */
    uint32_t overflows;        /* frames whose event list was truncated  */
    uint32_t underruns;        /* asked for more samples than rendered   */
} link_frame_reply_t;

/* Upper bound on SID writes in one frame.
 *
 * Ordinary music drivers write 25-ish registers once a frame. The case
 * that matters is $D418 digi playback: a sample-per-raster-line player
 * emits 312, and the fastest NMI-timer players reach roughly 1000. 2048
 * leaves headroom above the worst real player without reserving a buffer
 * the master cannot afford.
 *
 * A frame that would exceed this is truncated rather than dropped, and
 * the overflow is counted — losing the tail of a frame's writes degrades
 * one frame of sound, whereas losing frame alignment desynchronises
 * every exchange after it. */
#define LINK_MAX_EVENTS     2048u
#define LINK_EVENT_BYTES    (LINK_MAX_EVENTS * sizeof(link_event_t))

/* Samples per reply.
 *
 * PAL is 44100/50 = 882 per frame. The ceiling is higher because the
 * master sizes each request from what the audio ring actually consumed:
 * when emulation runs below 50 fps a frame legitimately owes more than
 * one frame's worth, and serving that with silence is what made
 * frank-snes's Doom mostly silent until they fixed it.
 *
 * It is not unbounded, though. The slave cannot answer the next frame's
 * doorbell until it has finished rendering, so an over-large request
 * turns into added latency and then into a dropped link on the handshake
 * timeout. 2048 is a little over two PAL frames; a backlog larger than
 * that is spread over several exchanges by the master's FIFO instead. */
#define LINK_MAX_SAMPLES    2048u
#define LINK_AUDIO_BYTES    (LINK_MAX_SAMPLES * sizeof(int16_t))

/* All 25 writable SID registers, for LINK_OP_SID_STATE. */
#define LINK_SID_REGS       25u

/* The PIO FIFOs are 32 bits wide and autopull/autopush are word-sized,
 * so every bulk length must be a whole number of words. Sample counts
 * are not naturally aligned, so both sides round the same way from the
 * same count in the reply and stay in step. Buffers therefore need two
 * bytes of slack past the largest count they will ever carry. */
#define LINK_ALIGN4(n) (((n) + 3u) & ~3u)

/* ---- Helpers shared by both firmwares ---- */
uint32_t link_crc32(const void *data, uint32_t len);

/* Build a control frame into `frame` (must be LINK_CTRL_BYTES, 4-byte
 * aligned). Copies `payload_len` bytes of payload and fills in the CRC. */
void link_frame_build(void *frame, uint16_t op, uint32_t seq,
                      uint32_t arg0, uint32_t arg1,
                      const void *payload, uint32_t payload_len);

/* Validate magic, version and CRC. Returns 1 on success. */
int link_frame_check(const void *frame);

#endif /* LINK_PROTO_H */
