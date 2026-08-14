/*
 * FRANK C64 — C2 slave firmware
 *
 * Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Runs the SID on the second RP2350 of a FRANK Core 2 board, driven
 * entirely by a cycle-stamped event stream from the master.
 *
 * There is no video, no SD and no user input here. The only things this
 * firmware talks to are the link and its own console.
 *
 * Structure, the FS reset path, the CPACR assertion and the decision to
 * run the heartbeat from the serve loop rather than a timer are taken
 * from frank-genesis's slave, which earned all four the hard way. The
 * protocol handlers are ours.
 *
 * The renderer itself is slave_sid.cpp, which drives the same MOS6581
 * and DigitalRenderer the master builds from src/rp2350/SID_rp2350.cpp.
 * Two independent SID implementations would diverge, and the divergence
 * would present as "sounds slightly wrong in one game" — close to
 * undebuggable. This file only decides when registers are written and
 * where the samples go.
 */

#include <stdio.h>
#include <string.h>

#include "pico/stdlib.h"
#include "pico/time.h"
#include "pico/runtime_init.h"
#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/structs/qmi.h"
#include "hardware/structs/sysinfo.h"
#include "hardware/structs/watchdog.h"
#include "hardware/vreg.h"
#include "hardware/watchdog.h"

#include "link_bus.h"
#include "link_pins.h"
#include "link_proto.h"
#include "link_session.h"

#include "slave_sid.h"

#ifndef CPU_CLOCK_MHZ
#define CPU_CLOCK_MHZ 378
#endif
#ifndef CPU_VOLTAGE
#define CPU_VOLTAGE VREG_VOLTAGE_1_60
#endif
#ifndef SLAVE_FW_VERSION
#define SLAVE_FW_VERSION 0x0100   /* 1.0 */
#endif

/* Flash QMI timing for overclocked operation.
 *
 * Copied from the master's main_rp2350.c, and not optional: the XIP
 * flash divider is derived from the system clock, so raising the core
 * without widening it runs the QSPI far out of spec and the slave faults
 * before it reaches main(). */
#ifndef FLASH_MAX_FREQ_MHZ
#define FLASH_MAX_FREQ_MHZ 66
#endif

static void __no_inline_not_in_flash_func(set_flash_timings)(int cpu_mhz) {
    const int clock_hz = cpu_mhz * 1000000;
    const int max_flash_freq = FLASH_MAX_FREQ_MHZ * 1000000;

    int divisor = (clock_hz + max_flash_freq - (max_flash_freq >> 4) - 1) / max_flash_freq;
    if (divisor == 1 && clock_hz >= 166000000) {
        divisor = 2;
    }

    int rxdelay = divisor;
    if (clock_hz / divisor > 100000000 && clock_hz >= 166000000) {
        rxdelay += 1;
    }

    qmi_hw->m[0].timing = 0x60007000 |
                        rxdelay << QMI_M0_TIMING_RXDELAY_LSB |
                        divisor << QMI_M0_TIMING_CLKDIV_LSB;
}

/* ---- Link state ---- */
static uint8_t __attribute__((aligned(4))) ctrl_tx[LINK_CTRL_BYTES];
static uint8_t __attribute__((aligned(4))) ctrl_rx[LINK_CTRL_BYTES];
static link_t         link;
static link_session_t session;

/* Event landing area. The master truncates rather than exceeding this,
 * so a frame is never split across exchanges. */
static link_event_t __attribute__((aligned(4))) events[LINK_MAX_EVENTS];

/* Rendered samples, mono. Two bytes of slack past LINK_MAX_SAMPLES
 * because bulk lengths are rounded up to a whole number of 32-bit
 * words — see LINK_ALIGN4. */
static int16_t __attribute__((aligned(4))) samples[LINK_MAX_SAMPLES + 2];

/* ---- Counters, all readable over SWD ---- */
static uint32_t frames_served, events_seen, frame_overflows, bad_frames;
static uint32_t last_event_count, last_sample_request, underruns;
static link_sid_config_t sid_config;
static bool     config_seen;

/* Samples sitting in samples[], rendered during the previous exchange.
 * The pipeline is one exchange deep, so this is zero for the first
 * frame after bring-up and the master legitimately gets silence. */
static uint32_t have;

/* ---- Heartbeat ----
 *
 * Driven from the serve loop, NOT a timer interrupt. GCC compiles
 * pico_time's 64-bit timestamp maths onto VFP registers, so the SDK's
 * alarm handler starts with `vpush {d8}`. An alarm that fires while the
 * core is early in boot — after crt0 but before the runtime enables
 * CP10/CP11 — takes a UsageFault (NOCP) and escalates to a HardFault.
 * With no alarms in flight there is no such window, and the serve loop
 * runs at least once a second because link_s_wait_ctrl times out.
 */
static volatile uint32_t heartbeat_period_ms = 1000;
static bool     fs_reset_requested;
static uint64_t hb_next_toggle_us;
static bool     hb_level;

static void heartbeat_tick(void) {
    uint64_t now = time_us_64();
    if (now >= hb_next_toggle_us) {
        uint32_t period = heartbeat_period_ms;
        if (period < 50) period = 50;
        hb_next_toggle_us = now + (uint64_t)period * 500u;  /* half period */
        hb_level = !hb_level;
        gpio_put(S_LED_PIN, hb_level);
    }

    /* FS doubles as the master's "please reboot" request. Sampled here
     * rather than in an interrupt, for the reason above; the serve loop
     * still reaches it once a second even when the link is silent. */
    if (link_fs_get(&link)) fs_reset_requested = true;
}

/* ---- Coprocessor enable ----
 *
 * The SDK normally does this from its per-core preinit array, and when
 * the core is stepped from a debugger reset that is exactly what
 * happens. Free running, this board can reach main with CP0 (the GPIO
 * coprocessor) and the VFP still disabled, and then every gpio_put()
 * faults — gpio_put compiles to a CP0 instruction on RP2350 — as does
 * any VFP use. Asserting it is idempotent and costs one register write.
 */
#define CPACR_NEEDED 0x00F0C000u
static uint32_t cpacr_reasserts;

static inline void cpacr_ensure(void) {
    volatile uint32_t *cpacr = (volatile uint32_t *)0xE000ED88u;
    if ((*cpacr & CPACR_NEEDED) != CPACR_NEEDED) {
        *cpacr |= CPACR_NEEDED;
        __asm volatile ("dsb; isb" ::: "memory");
        cpacr_reasserts++;
    }
}

/* Boot accounting in watchdog scratch, so it survives a reset and can
 * tell an unexpected reboot from a fault that never rebooted. */
#define BOOT_MAGIC 0x34364353u   /* "SC64" */
static uint32_t boot_count;

static void boot_count_init(void) {
    if (watchdog_hw->scratch[6] != BOOT_MAGIC) {
        watchdog_hw->scratch[6] = BOOT_MAGIC;
        watchdog_hw->scratch[7] = 0;
    }
    boot_count = ++watchdog_hw->scratch[7];
}

/* ---- Identity ---- */
static void fill_node_info(link_node_info_t *info) {
    memset(info, 0, sizeof(*info));

    const volatile uint32_t *chip_id = (const volatile uint32_t *)SYSINFO_BASE;
    uint32_t id = *chip_id;
    memcpy(info->chip_id, &id, sizeof(id));

    uint32_t package_sel = *(const volatile uint32_t *)(SYSINFO_BASE + 0x04u);
    info->package_is_a = (package_sel & 1u) ? 1u : 0u;
    info->rp2350_rev   = (uint8_t)(id >> 28);
    info->fw_version   = SLAVE_FW_VERSION;
    info->sys_clk_hz   = clock_get_hz(clk_sys);
    info->psram_bytes  = 0;   /* the SID needs none; see slave/CMakeLists */
    info->proto_ver    = LINK_PROTO_VER;
}

/* ---- LINK_OP_FRAME ----
 *
 * Receive this frame's events, reply with the samples rendered during
 * the *previous* exchange, then render this frame's while the master
 * runs the next one.
 *
 * Replying before rendering is the whole reason the split is worth
 * having. frank-snes measured 683 us of master stall for the
 * render-then-reply ordering against 219 us for this one: mixing first
 * makes the two processors take turns instead of working at once, and
 * the offload becomes strictly worse than doing the work on the master.
 */
static void serve_frame(const link_hdr_t *h) {
    uint32_t count    = h->arg0;
    uint32_t want     = h->arg1;

    if (count > LINK_MAX_EVENTS) {
        count = LINK_MAX_EVENTS;
        frame_overflows++;
    }
    if (want > LINK_MAX_SAMPLES) {
        want = LINK_MAX_SAMPLES;
    }

    if (count && !link_s_bulk_recv(&session, events,
                                   LINK_ALIGN4(count * sizeof(link_event_t)))) {
        bad_frames++;
        return;
    }

    last_event_count    = count;
    last_sample_request = want;
    events_seen        += count;

    /* Reply with what is already in the buffer from the PREVIOUS
     * exchange — not with what was just asked for. The two are different
     * numbers whenever the master's request size changes, which it does
     * every frame because it sizes each request from what its ring
     * actually consumed. Reporting `want` here and sending `have` bytes
     * would desynchronise the bulk phase and take the link down. */
    uint32_t send = (have < want) ? have : want;
    if (send < want) {
        underruns++;
    }

    link_frame_reply_t reply;
    memset(&reply, 0, sizeof(reply));
    reply.seq             = h->seq;
    reply.samples         = send;
    reply.events_replayed = count;
    reply.overflows       = frame_overflows;
    reply.underruns       = underruns;
    reply.render_us       = slave_sid_last_render_us();

    if (!link_s_send_ctrl(&session, LINK_OP_FRAME_ACK, 0, 0,
                          &reply, sizeof(reply))) {
        bad_frames++;
        return;
    }

    if (send && !link_s_bulk_send(&session, samples,
                                  LINK_ALIGN4(send * sizeof(int16_t)))) {
        bad_frames++;
        return;
    }

    /* Only now render, for the *next* exchange.
     *
     * This ordering is the whole reason the split is worth having.
     * Rendering before replying makes the master sit in the handshake
     * for the render as well as the wire — frank-snes measured 683 us
     * against 219 us — so the two processors take turns instead of
     * working at once, and the offload becomes strictly worse than
     * doing the work on the master. It also breaks outright under load,
     * when a long render outlasts the doorbell timeout.
     */
    have = slave_sid_render(events, count, want, samples);

    frames_served++;
}

/* ---- One control frame ---- */
static void serve_one(void) {
    uint16_t op = link_s_wait_ctrl(&session, 1000000);
    if (!op) {
        return;   /* timeout: normal when the master is not exchanging */
    }

    const link_hdr_t *h = link_rx_hdr(&session);

    switch (op) {
    case LINK_OP_HELLO: {
        link_node_info_t info;
        fill_node_info(&info);
        link_s_send_ctrl(&session, LINK_OP_HELLO_ACK, 0, 0,
                         &info, sizeof(info));
        heartbeat_period_ms = 200;      /* "serving" */
        break;
    }

    case LINK_OP_PING:
        link_s_send_ctrl(&session, LINK_OP_PONG, h->arg0, 0, NULL, 0);
        break;

    case LINK_OP_CONFIG:
        memcpy(&sid_config, ctrl_rx + sizeof(link_hdr_t), sizeof(sid_config));
        config_seen = true;
        slave_sid_config(&sid_config);
        link_s_send_ctrl(&session, LINK_OP_CONFIG_ACK, 0, 0, NULL, 0);
        break;

    case LINK_OP_RESET:
        memset(samples, 0, sizeof(samples));
        have = 0;
        slave_sid_reset();
        link_s_send_ctrl(&session, LINK_OP_RESET_ACK, 0, 0, NULL, 0);
        break;

    case LINK_OP_SID_STATE:
        /* Full resync: every register the renderer reads. Sent after a
         * reset and after link recovery, where a diff would be the whole
         * image anyway. */
        slave_sid_set_state(ctrl_rx + sizeof(link_hdr_t), LINK_SID_REGS);
        link_s_send_ctrl(&session, LINK_OP_SID_STATE_ACK, 0, 0, NULL, 0);
        break;

    case LINK_OP_FRAME:
        serve_frame(h);
        break;

    default:
        bad_frames++;
        break;
    }
}

static void report(void) {
    static uint64_t next_us;
    uint64_t now = time_us_64();
    if (now < next_us) return;

    /* Once every five seconds, not once a second.
     *
     * frank-genesis measured exactly one link failure per heartbeat
     * print: pico_stdio blocks inside printf until the host drains the
     * CDC buffer, and a blocked printf is an exchange the master cannot
     * start. Five seconds is frequent enough to see the slave is alive
     * and rare enough that the diagnostic stops being the fault it
     * appears to be reporting. */
    next_us = now + 5000000ull;

    printf("[slave] up %llus boot#%lu | frames %lu ev %lu (last %lu, want %lu) "
           "| overflow %lu bad %lu under %lu | cfg %s sid %s %s | render %luus | cpacr %lu\n",
           (unsigned long long)(now / 1000000ull),
           (unsigned long)boot_count,
           (unsigned long)frames_served,
           (unsigned long)events_seen,
           (unsigned long)last_event_count,
           (unsigned long)last_sample_request,
           (unsigned long)frame_overflows,
           (unsigned long)bad_frames,
           (unsigned long)underruns,
           config_seen ? "yes" : "no",
           sid_config.sid_type ? "8580" : "6581",
           sid_config.region_pal ? "PAL" : "NTSC",
           (unsigned long)slave_sid_last_render_us(),
           (unsigned long)cpacr_reasserts);
}

int main(void) {
#if CPU_CLOCK_MHZ > 252
    vreg_disable_voltage_limit();
    vreg_set_voltage(CPU_VOLTAGE);
    set_flash_timings(CPU_CLOCK_MHZ);
    sleep_ms(100);
#endif
    if (!set_sys_clock_khz(CPU_CLOCK_MHZ * 1000, false)) {
        set_sys_clock_khz(252 * 1000, true);
    }

    runtime_init_per_core_enable_coprocessors();
    cpacr_ensure();

    stdio_init_all();

    gpio_init(S_LED_PIN);
    gpio_set_dir(S_LED_PIN, GPIO_OUT);

    boot_count_init();

    printf("\nFRANK C64 C2 slave — SID (boot #%lu)\n", (unsigned long)boot_count);
    printf("Sys clock: %lu MHz\n",
           (unsigned long)(clock_get_hz(clk_sys) / 1000000));

    /* Bus A is our receiver (GPIO1..10), bus B our transmitter
     * (GPIO11..20). FS is an input on this side. */
    link_init(&link, LINK_PIO_SLAVE,
              S_LINK_B_DATA_BASE, S_LINK_A_DATA_BASE,
              S_LINK_DB_OUT, S_LINK_DB_IN, S_LINK_FS, false);

    memset(&session, 0, sizeof(session));
    session.link    = &link;
    session.ctrl_tx = ctrl_tx;
    session.ctrl_rx = ctrl_rx;

    /* Fail fast, and symmetrically with the master.
     *
     * The master allows each in-frame handshake step 100 ms. Leaving the
     * slave on the 2 s default means that when one step goes wrong the
     * master gives up and moves on while the slave is still waiting —
     * and every exchange until that 2 s expires fails too, so one glitch
     * becomes seconds of stalled audio instead of one dropped frame. */
    session.handshake_timeout_us = 100000;

    printf("Link: PIO0 claimed, %lu KiB/s\n",
           (unsigned long)(link_byte_rate(&link) / 1024));

    /* The renderer is NOT constructed here.
     *
     * slave_sid_init() is idempotent and the config and render paths
     * call it themselves, so building the SID on demand costs nothing
     * and keeps boot free of allocation. That matters: an allocation
     * failure before the console is up panics into a breakpoint, which
     * with no debugger attached escalates to lockup - no output, no USB
     * enumeration, and nothing to read but a halted core. */
    printf("SID: renderer deferred to first CONFIG\n");

    /* An 8 s watchdog underneath everything: the slave recovers from a
     * hang whether or not the master notices. Kicked in the serve loop,
     * which is the only place that should ever block for long. */
    watchdog_enable(8000, 1);

    printf("Serving. watchdog reason %08lx\n",
           (unsigned long)watchdog_hw->reason);

    for (;;) {
        cpacr_ensure();
        heartbeat_tick();

        if (fs_reset_requested) {
            printf("FS reset requested by master\n");
            watchdog_reboot(0, 0, 0);
            for (;;) tight_loop_contents();
        }

        serve_one();
        report();
        watchdog_update();
    }
}
