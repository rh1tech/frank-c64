/*
 *  main.c - FRANK C64 on frank-sdk: the boot, the main loop, the console
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Core 0: the 6510, the VIC, both CIAs, the 1541 and the SID's register
 *  writes (recorded, not rendered), one PAL frame at a time, paced by the
 *  sound output. Core 1: the video output's interrupt, and the SID renderer
 *  between its interrupts (sid_core1.c), or nothing but the picture when
 *  the Next's slave renders the SID over the link.
 *
 *  The clocks, the flash's Quad Enable, PSRAM and the heap are frank-sdk's
 *  (its constructor, before main). Every software reboot goes through
 *  frank_reboot*(): core 1 forced off and the PSRAM out of QPI mode first,
 *  or the boot ROM cannot read the flash after the warm reset.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio.h"
#include "board_config.h"
#include "c64_mem.h"
#include "c64_api.h"
#include "c64_roms.h"
#include "console_upload.h"
#include "frank/platform.h"
#include "frank/storage.h"
#include "hardware/clocks.h"
#include "input.h"
#include "pico/stdlib.h"
#include "profile.h"
#include "sid_offload.h"
#include "ui.h"
#include "video.h"

#ifndef C64_VERSION
#define C64_VERSION "?"
#endif

bool sd_card_ok;

static uint32_t total_frames;
static uint32_t fps_frames, fps_t0, fps_last;
static char upload_request[256];
static bool upload_pending;

/* ---- the console's commands (~C name args~) ---- */

/* The console is polled while the menus are shown, when the emulator's
 * code is their screen (c64_mem.c): the commands that call into it wait */
static bool menus_up(void) {
    if (!c64_mem_is_out()) return false;
    printf("the menus are shown: close them first\n");
    return true;
}

static void cmd_load(const char *a) {
    if (menus_up()) return;
    if (!*a) { printf("load PATH: a .prg, .d64, .g64, .d81 or .crt on the card\n"); return; }
    c64_unmount_disk();
    c64_eject_cartridge();
    c64_load_file(a);
    printf("loading %s\n", a);
}

static void cmd_mount(const char *a) {
    if (menus_up()) return;
    if (!*a) { printf("mount PATH: a disk image into drive 8\n"); return; }
    c64_unmount_disk();
    c64_mount_disk(NULL, 0, a);
    printf("mounted %s\n", a);
}

static void cmd_type(const char *a) {
    if (menus_up()) return;
    /* \n in the argument is RETURN */
    char buf[12];
    int n = 0;
    for (; *a && n < 10; a++) {
        if (a[0] == '\\' && a[1] == 'n') { buf[n++] = '\r'; a++; }
        else buf[n++] = *a;
    }
    buf[n] = 0;
    c64_type_string(buf);
    printf("typed %d\n", n);
}

static void cmd_reset(const char *a) {
    if (menus_up()) return;
    (void)a;
    c64_unmount_disk();
    c64_eject_cartridge();
    c64_reset();
    printf("reset\n");
}

static void cmd_stat(const char *a) {
    if (menus_up()) return;
    (void)a;
    printf("frames %lu, %lu fps, video frames %lu, audio frames written %lu, output %s\n",
           (unsigned long)total_frames, (unsigned long)fps_last, (unsigned long)video_frame_count(),
           (unsigned long)audio_frames_written(), audio_name());
    printf("core: %s, SID %s, disk '%s', cartridge %s, last loaded '%s'\n",
#ifdef FRODO_SC
           "accurate (Frodo SC)",
#else
           "line (Frodo Lite)",
#endif
           sid_offload_name(), c64_mounted_disk, c64_has_cartridge ? "yes" : "no", c64_last_loaded);
    audio_report();
}

static void cmd_sid(const char *a) {
    if (menus_up()) return;
    (void)a;
    printf("SID %s: %s, exchanges %lu, failures %lu, recoveries %lu, stall %lu us, render %lu us\n",
           sid_offload_name(), sid_offload_online() ? "online" : "OFFLINE",
           (unsigned long)sid_offload_exchanges, (unsigned long)sid_offload_failures,
           (unsigned long)sid_offload_recoveries, (unsigned long)sid_offload_last_stall_us,
           (unsigned long)sid_offload_render_us);
}

static void cmd_files(const char *a) {
    const char *dir = *a ? a : ui_cfg.dir;
    FFDIR d;
    FILINFO fi;
    if (f_opendir(&d, dir) != FR_OK) {
        printf("files: cannot open %s\n", dir);
        return;
    }
    printf("%s:\n", dir);
    while (f_readdir(&d, &fi) == FR_OK && fi.fname[0])
        printf("  %s%s %lu\n", fi.fname, fi.fattrib & AM_DIR ? "/" : "", (unsigned long)fi.fsize);
    f_closedir(&d);
}

static void cmd_upload(const char *a) {
    if (upload_pending || strlen(a) >= sizeof(upload_request)) {
        printf("UPLOAD ERROR request busy or too long\n");
        return;
    }
    strcpy(upload_request, a);
    upload_pending = true;
}

bool console_upload_poll(void) {
    if (!upload_pending) return false;
    upload_pending = false;
    return console_upload(upload_request);
}

/* ~C key TOKEN...~: keystrokes from the console, for the bench (tools/keys.py).
 * A token is a key's name, tapped (down, then up three polls later); +name
 * holds it, -name releases it, name*N taps it N times. Names: a-z, 0-9,
 * enter esc bksp tab space minus equals lbracket rbracket backslash
 * semicolon quote grave comma period slash caps f1-f12 ins home pgup del end
 * pgdn right left down up lctrl lshift lalt rctrl rshift ralt. */
static const struct { const char *name; uint8_t usage; } key_names[] = {
    {"enter", 0x28}, {"esc", 0x29}, {"bksp", 0x2A}, {"tab", 0x2B}, {"space", 0x2C}, {"minus", 0x2D},
    {"equals", 0x2E}, {"lbracket", 0x2F}, {"rbracket", 0x30}, {"backslash", 0x31}, {"semicolon", 0x33},
    {"quote", 0x34}, {"grave", 0x35}, {"comma", 0x36}, {"period", 0x37}, {"slash", 0x38}, {"caps", 0x39},
    {"ins", 0x49}, {"home", 0x4A}, {"pgup", 0x4B}, {"del", 0x4C}, {"end", 0x4D}, {"pgdn", 0x4E},
    {"right", 0x4F}, {"left", 0x50}, {"down", 0x51}, {"up", 0x52},
    {"lctrl", 0xE0}, {"lshift", 0xE1}, {"lalt", 0xE2}, {"rctrl", 0xE4}, {"rshift", 0xE5}, {"ralt", 0xE6},
};

static int key_usage(const char *name) {
    if (name[1] == 0) {
        if (name[0] >= 'a' && name[0] <= 'z') return 0x04 + name[0] - 'a';
        if (name[0] >= '1' && name[0] <= '9') return 0x1E + name[0] - '1';
        if (name[0] == '0') return 0x27;
    }
    if (name[0] == 'f' && name[1] >= '1' && name[1] <= '9') {
        const int n = atoi(name + 1);
        if (n >= 1 && n <= 12) return 0x3A + n - 1;
    }
    for (unsigned i = 0; i < sizeof(key_names) / sizeof(key_names[0]); i++)
        if (!strcmp(name, key_names[i].name)) return key_names[i].usage;
    return -1;
}

static void cmd_key(const char *a) {
    char buf[200];
    snprintf(buf, sizeof(buf), "%s", a);
    int sent = 0;
    for (char *tok = strtok(buf, " "); tok; tok = strtok(NULL, " ")) {
        int mode = 0;   /* 0 tap, 1 hold, -1 release */
        if (*tok == '+') { mode = 1; tok++; }
        else if (*tok == '-') { mode = -1; tok++; }
        int times = 1;
        char *star = strchr(tok, '*');
        if (star) { *star = 0; times = atoi(star + 1); }
        const int u = key_usage(tok);
        if (u < 0) { printf("key: unknown key '%s'\n", tok); return; }
        for (int i = 0; i < times; i++) {
            if (mode >= 0 && !input_inject((uint8_t)u, true, 0)) break;
            if (mode <= 0 && !input_inject((uint8_t)u, false, 3)) break;
            sent++;
        }
    }
    printf("key: %d events queued\n", sent);
}

static void on_cmd(const char *line) {
    printf("unknown command: %s (try ~C help~)\n", line);
}

/* ---- the main loop ---- */

int main(void) {
    frank_init("frank-c64", C64_VERSION);
    frank_console_add("load", cmd_load, "PATH: load and run a .prg/.d64/.g64/.d81/.crt");
    frank_console_add("mount", cmd_mount, "PATH: a disk image into drive 8");
    frank_console_add("type", cmd_type, "TEXT: into the C64's keyboard buffer (\\n = RETURN, 10 chars)");
    frank_console_add("reset", cmd_reset, "reset the C64 (disk and cartridge out)");
    frank_console_add("stat", cmd_stat, "frames, fps, the sound output, what is loaded");
    frank_console_add("sid", cmd_sid, "the SID renderer: where, online, exchanges");
    frank_console_add("files", cmd_files, "[DIR]: list a folder (the file browser's)");
    frank_console_add("upload", cmd_upload, "SIZE CRC32 /PATH: checked serial upload (tools/upload.py)");
    frank_console_add("key", cmd_key, "KEY...: keystrokes (f11, down*3, enter, +lshift, -lshift; a-z 0-9 esc space...)");

    /* The SD card first: frank-c64.ini may change the CPU and PSRAM clocks,
     * which has to happen before the picture and the sound start. */
    FRESULT fr = frank_sd_mount();
    sd_card_ok = fr == FR_OK;
    if (ui_cfg_boot() && sd_card_ok) {   /* the defaults without a card */
        f_unmount("");
        sd_card_ok = frank_sd_mount() == FR_OK;
    }
    if (sd_card_ok) {
        f_mkdir("/c64");
        f_mkdir(C64_ROMS_DIR);
    }
    const bool roms_ok = sd_card_ok && c64_roms_load();

    /* the picture (core 1), the sound, the inputs */
    video_init();
    video_set_crt(ui_cfg.crt, ui_cfg.crt_strength);
    audio_init(ui_cfg.audio, ui_cfg.volume);
    input_init();
    input_set_joy_port(ui_cfg.joy_port);
    input_set_arrows_joystick(ui_cfg.arrows_joystick != 0);
    printf("video: %s, sound: %s, PSRAM %u KB\n", video_output_name(), audio_name(),
           (unsigned)(frank_psram_size() / 1024));

    /* the SID renderer, before the emulator: the renderer created inside
     * c64_init() finds it already probed */
    sid_offload_init();

    /* the menus (their screen is the emulator's SRAM: c64_mem.c), the
     * welcome screen: a button on it gives BASIC instead of the autostart */
    c64_ui_init();
    if (!roms_ok) c64_ui_need_roms();
    const bool autostart = c64_ui_welcome(ui_clocks_reverted ? "CLOCKS" : NULL) && ui_cfg.autostart[0] && sd_card_ok;

    c64_init();
    c64_set_sid_type(ui_cfg.sid_8580 != 0);
    c64_set_palette(ui_cfg.palette);
    prof_init();
    audio_resume();

    frank_watchdog_start(4000);
    ui_cfg_boot_ok();
    printf("C64 running\n");

    fps_t0 = to_ms_since_boot(get_absolute_time());
    for (;;) {
        frank_crumb(1, total_frames);
        frank_crumb_tick();
        frank_watchdog_feed();
        frank_console_poll(NULL, on_cmd);
        frank_prof_dump_if_done();

        /* Console commands also run inside audio_pace(): do slow transfers
         * here, outside its deadline and the measured emulation frame. */
        if (console_upload_poll()) audio_resume();

        if (input_take_files_request()) c64_ui_menu(true);
        if (input_take_settings_request()) c64_ui_menu(false);
        c64_ui_frame();

#ifdef AUTOSTART_PATH
        /* the unattended benchmark hook (docs/PERFORMANCE.md) */
        if (total_frames == AUTOSTART_DELAY_FRAMES) c64_load_file(AUTOSTART_PATH);
#ifdef AUTOSTART_RUN_FRAMES
        if (total_frames == AUTOSTART_RUN_FRAMES) c64_type_string("RUN\r");
#endif
#else
        /* the ini's autostart, once BASIC is up to take the keystrokes */
        if (autostart && total_frames == 150) c64_load_file(ui_cfg.autostart);
#endif

        prof_frame_begin();
        c64_run_frame();
        audio_frame();
        PROF_TICK(PROF_AUDIO);
        prof_overlay();
        prof_frame_end();
        prof_report();
        audio_pace();

        total_frames++;
        fps_frames++;
        const uint32_t now = to_ms_since_boot(get_absolute_time());
        if (now - fps_t0 >= 1000) {
            fps_last = fps_frames * 1000 / (now - fps_t0);
            fps_frames = 0;
            fps_t0 = now;
        }
    }
}
