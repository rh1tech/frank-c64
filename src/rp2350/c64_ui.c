/*
 *  c64_ui.c - the menus in the emulator's flow (ui.h), and the settings
 *             they show: the old F12 window's, item for item, with the CRT
 *             look and the welcome screen besides
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  While the menus are shown their screen is the emulator's SRAM, its code
 *  among it (c64_mem.c): nothing of the emulator may run. So the settings
 *  are ui_cfg's fields, changed there, and put to work (the palette, the
 *  SID, the sound, the joysticks, the CRT look) after the emulator is back,
 *  as are the file chosen, the disk taken out and the reset. Saved then
 *  when anything changed; new clocks restart the board.
 */
#include <stdio.h>
#include <string.h>

#include "audio.h"
#include "board_config.h"
#include "c64_api.h"
#include "c64_mem.h"
#include "c64_roms.h"
#include "console_upload.h"
#include "ff.h"
#include "frank/platform.h"
#include "frank/storage.h"
#include "frank/video.h"
#include "hardware/clocks.h"
#include "hardware/structs/qmi.h"
#include "input.h"
#include "pico/time.h"
#include "sid_offload.h"
#include "ui.h"
#include "ui/browser.h"
#include "ui/c64info.h"
#include "ui/ingame.h"
#include "ui/need_roms.h"
#include "ui/settings_ui.h"
#include "ui/ui_core.h"
#include "ui/welcome.h"
#include "video.h"

#ifndef C64_VERSION
#define C64_VERSION "?"
#endif
#define BOARD C64_BOARD_ID
#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

/* ---- texts ---- */

static const char *clocks_text(void) {
    static char buf[48];
    const unsigned sys = (unsigned)(clock_get_hz(clk_sys) / 1000000);
    const unsigned m1 = (qmi_hw->m[1].timing & QMI_M1_TIMING_CLKDIV_BITS) >> QMI_M1_TIMING_CLKDIV_LSB;
    const unsigned m0 = (qmi_hw->m[0].timing & QMI_M0_TIMING_CLKDIV_BITS) >> QMI_M0_TIMING_CLKDIV_LSB;
    snprintf(buf, sizeof buf, "%u / %u / %u MHz", sys, m1 && frank_psram_size() ? sys / m1 : 0, m0 ? sys / m0 : 0);
    return buf;
}

static const char *version_text(void) {
    static char buf[48];
    snprintf(buf, sizeof buf, "v%s  \xC2\xB7  %s", C64_VERSION, BOARD);
    return buf;
}

static char sid_name[16];   /* sid_offload_name(): its code is lent too, read before */

static const char *engine_text(void) {
    static char buf[64];
    snprintf(buf, sizeof buf, "%s, SID on %s",
#ifdef FRODO_SC
             "cycle-exact",
#else
             "line-based",
#endif
             sid_name);
    return buf;
}

static const char *drive_text(void) {
#if EMUL_1541_PROC
    return "1541 CPU";
#else
    return "DOS level";
#endif
}

static const char *disk_text(void) {
    const char *s = strrchr(c64_mounted_disk, '/');
    return c64_mounted_disk[0] ? (s ? s + 1 : c64_mounted_disk) : "empty";
}

/* ---- the settings ---- */

static const char *const palette_opts[] = {"Pepto", "Colodore"};
static const char *const crt_opts[] = {"Off", "Scanlines", "Aperture grille"};
static const char *const audio_opts[] = {"Board", "HDMI", "Speaker", "Headphones", "HAT"};
static const char *const sid_opts[] = {"6581", "8580"};
static const char *const port_opts[] = {"Port 1", "Port 2"};
static const char *const cpu_opts[] = {"Build's", "252 MHz", "378 MHz", "504 MHz"};
static const char *const psram_opts[] = {"Build's", "84 MHz", "100 MHz", "133 MHz", "166 MHz"};
static const int cpu_mhz[] = {0, 252, 378, 504};
static const int psram_mhz[] = {0, 84, 100, 133, 166};

static int index_of(const int *a, int n, int v) {
    for (int i = 0; i < n; i++)
        if (a[i] == v) return i;
    return 0;
}

static bool crt_offered(void) { return video_crt_available(); }
static bool crt_on(void) { return crt_offered() && ui_cfg.crt != C64_CRT_OFF; }
static bool audio_ok(int v) { return audio_available(v); }
/* an output this image has not (HDMI on a VGA image) shows as Board, what plays */
static int get_audio(void) { return audio_available(ui_cfg.audio) ? ui_cfg.audio : C64_AUDIO_ANALOG; }
static void set_audio(int v) { ui_cfg.audio = v; }
static int get_port(void) { return ui_cfg.joy_port == 1 ? 0 : 1; }
static void set_port(int v) { ui_cfg.joy_port = v ? 2 : 1; }
static int get_cpu(void) { return index_of(cpu_mhz, COUNT(cpu_mhz), ui_cfg.cpu_mhz); }
static void set_cpu(int v) { ui_cfg.cpu_mhz = cpu_mhz[v]; }
static int get_psram(void) { return index_of(psram_mhz, COUNT(psram_mhz), ui_cfg.psram_mhz); }
static void set_psram(int v) { ui_cfg.psram_mhz = psram_mhz[v]; }
/* 640x480 wants a multiple of 126 MHz; PIO HDMI and DVI a multiple of 252 */
static bool cpu_ok(int v) {
#if (FRANK_VIDEO_HDMI_BACKEND_PIO || FRANK_VIDEO_USE_PIO || FRANK_VIDEO_HDMI_MURM) && !FRANK_VIDEO_OUT_VGA && \
    !FRANK_VIDEO_OUT_COMPOSITE
    return cpu_mhz[v] != 378;
#else
    (void)v;
    return true;
#endif
}
static bool cpu_settable(void) {
#ifdef FRANK_HAS_LINK
    return false;   /* the two halves of the Next run the build's clock */
#else
    return true;
#endif
}
static bool psram_present(void) { return frank_psram_size() != 0; }
static bool has_loaded(void) { return c64_last_loaded[0] != 0; }
static int get_autostart(void) { return c64_last_loaded[0] && !strcmp(ui_cfg.autostart, c64_last_loaded); }
static void set_autostart(int v) { snprintf(ui_cfg.autostart, sizeof ui_cfg.autostart, "%s", v ? c64_last_loaded : ""); }
static void do_restart(void) {
    ui_cfg_save();
    frank_reboot_clean(false);
}

#define CLOCK_HELP " From the next start (the board restarts on leaving the menu). A start that fails comes back at the build's."

static const si_item_t picture[] = {
    {"Palette", SI_RADIO, 0, 1, palette_opts, .var = &ui_cfg.palette,
     .help = "Pepto: the colours as measured on a real C64. Colodore: brighter, as a CRT showed them."},
    {"CRT effect", SI_RADIO, 0, 2, crt_opts, crt_offered, .var = &ui_cfg.crt,
     .help = "A tube TV's look on the C64's picture: dark lines between its lines, and with the grille its red, "
             "green and blue stripes. HDMI on the HSTX boards."},
    {"Scanlines", SI_INT, 0, 10, .visible = crt_on, .var = &ui_cfg.crt_strength,
     .help = "How dark the lines between the picture's lines are."},
};

static const si_item_t sound[] = {
    {"Output", SI_RADIO, 0, 4, audio_opts, NULL, audio_ok, .get = get_audio, .set = set_audio,
     .help = "Board: its DAC, a HAT or PWM (the picture plain DVI). HDMI: in the cable. Speaker, Headphones: "
             "the codec. DEL at power-on: Board."},
    {"Volume", SI_INT, 0, 16, .var = &ui_cfg.volume, .help = "Everything the board plays. 16 is full."},
    {"SID model", SI_RADIO, 0, 1, sid_opts, .var = &ui_cfg.sid_8580,
     .help = "6581: the original chip, its filter and its sound. 8580: the later C64C's."},
};

static const si_item_t controls[] = {
    {"Joystick port", SI_RADIO, 0, 1, port_opts, .get = get_port, .set = set_port,
     .help = "The port the first pad and the cursor keys drive; most games use port 2. F9 swaps it too."},
    {"Cursor keys", SI_BOOL, .var = &ui_cfg.arrows_joystick,
     .help = "On: the arrow keys are a joystick, Right Ctrl and Right Alt its fire. Off: the C64's CRSR keys."},
};

static const si_item_t drive[] = {
    {"Drive 8", SI_INFO, .text = disk_text, .help = "The disk in the drive. The menu takes it out."},
    {"Drive mode", SI_INFO, .text = drive_text,
     .help = "DOS level: the KERNAL is trapped, loads are quick. 1541 CPU: the drive's own 6502, for fastloaders "
             "(a build option)."},
};

static const si_item_t system_items[] = {
    {"CPU clock", SI_RADIO, 0, 3, cpu_opts, cpu_settable, cpu_ok, .get = get_cpu, .set = set_cpu,
     .help = "The processor's speed." CLOCK_HELP},
    {"PSRAM clock", SI_RADIO, 0, 4, psram_opts, psram_present, .get = get_psram, .set = set_psram,
     .help = "At most: the disks' and cartridges' memory." CLOCK_HELP},
    {"Welcome screen", SI_BOOL, .var = &ui_cfg.welcome, .help = "The C64 starting up, when the board starts."},
    {"Start at boot", SI_BOOL, .visible = has_loaded, .get = get_autostart, .set = set_autostart,
     .help = "What was loaded last starts by itself at boot; a button on the welcome screen gives BASIC."},
    {"Restart board", SI_ACTION, .run = do_restart, .help = "A clean restart of the RP2350, the settings saved."},
    {"Emulation", SI_INFO, .text = engine_text, .help = "The emulation this image has, and where the SID is made."},
    {"Clocks now", SI_INFO, .text = clocks_text, .help = "CPU, PSRAM and flash, as they run."},
    {"Version", SI_INFO, .text = version_text,
     .help = "FRANK C64: the Commodore 64 for the FRANK boards. rh1.tech"},
};

static const si_cat_t cats[] = {
    {"Picture", picture, COUNT(picture), NULL},
    {"Sound", sound, COUNT(sound), NULL},
    {"Controls", controls, COUNT(controls), NULL},
    {"Drive", drive, COUNT(drive), NULL},
    {"System", system_items, COUNT(system_items), NULL},
};

static void run_settings(void) {
    static const settings_ui_ctx_t ctx = {.board = BOARD, .version = C64_VERSION, .cats = cats, .ncats = COUNT(cats)};
    settings_ui_run(&ctx);
}

/* ---- the screen ---- */

void c64_ui_init(void) {
    if (!c64_mem_init()) return;
    ui_init();
    snprintf(sid_name, sizeof sid_name, "%s", sid_offload_name());
}

/* the emulator aside, the menus' screen up; false: not here */
static bool screen_on(void) {
    if (!c64_mem_ok()) return false;
    input_set_ui_mode(true);
    ui_hal_reset_keys();
    if (!c64_mem_out()) {
        input_set_ui_mode(false);
        return false;
    }
    if (!video_set_ui(true)) {
        printf("menus: no 640x480 on this output\n");
        c64_mem_in();
        input_set_ui_mode(false);
        return false;
    }
    return true;
}

static void screen_off(void) {
    video_set_ui(false);
    c64_mem_in();
    input_set_ui_mode(false);
}

bool c64_ui_welcome(const char *notice) {
    if (!ui_cfg.welcome || !screen_on()) {
        ui_cfg_boot_ok();
        return true;
    }
    ui_cfg_boot_ok();   /* the menus are up: the clocks work */
    char system[48], err[48];
    snprintf(system, sizeof system, " %s  %u MHZ  %u MB PSRAM SYSTEM", BOARD,
             (unsigned)(clock_get_hz(clk_sys) / 1000000), (unsigned)(frank_psram_size() >> 20));
    if (notice) snprintf(err, sizeof err, "?%s  ERROR", notice);
    const welcome_ctx_t c = {.board = BOARD, .version = C64_VERSION, .clocks = clocks_text(), .system = system,
                             .notice = notice ? err : NULL};
    const bool cut = welcome_run(&c);
    screen_off();
    return !cut;
}

void c64_ui_need_roms(void) {
    if (screen_on()) need_roms_draw("Commodore 64", C64_ROMS_DIR, c64_roms_files);
    ui_cfg_boot_ok();   /* not the clocks' fault */
    printf("roms: waiting for them in " C64_ROMS_DIR "\n");
    for (uint32_t t = 0;; t++) {
        frank_watchdog_feed();
        frank_console_poll(NULL, NULL);
        console_upload_poll();   /* the bench can send the ROMs: tools/upload.py */
        sleep_ms(20);
        if (t % 100 != 99) continue;
        f_unmount("");
        if (frank_sd_mount() == FR_OK && c64_roms_load()) frank_reboot_clean(false);
    }
}

/* ---- over the C64 ---- */

enum { ACT_NONE, ACT_LOAD, ACT_MOUNT, ACT_EJECT, ACT_RESET };

/* A disk loaded from the browser is run as well (VICE's autostart's way):
 * LOAD"*",8,1 fills the C64's 10-character keyboard buffer, so RUN is typed
 * a second later; a program that started itself takes it as keys, or
 * BASIC, back at READY., runs what was loaded */
static int run_in;

void c64_ui_frame(void) {
    if (run_in && !--run_in) c64_type_string("RUN\r");
}

void c64_ui_menu(bool files) {
    const ui_cfg_t before = ui_cfg;
    /* the paused picture is the VIC's buffer, aside in PSRAM with the rest */
    if (!screen_on()) return;
    const uint8_t *px = c64_mem_pixels() + C64_CROP_TOP * C64_DISPLAY_WIDTH + C64_CROP_LEFT;
    char title[96], disk[96], path[256];
    const char *s = strrchr(c64_last_loaded, '/');
    snprintf(title, sizeof title, "%s", c64_last_loaded[0] ? (s ? s + 1 : c64_last_loaded) : "BASIC");
    char *dot = strrchr(title, '.');
    if (dot && dot != title) *dot = 0;
    s = strrchr(c64_mounted_disk, '/');
    snprintf(disk, sizeof disk, "%s", s ? s + 1 : c64_mounted_disk);
    ui_cfg.joy_port = input_get_joy_port();   /* F9 may have moved it */

    int act = ACT_NONE;
    bool from_menu = false;
    for (;;) {
        if (files) {
            const browser_ctx_t bc = {.board = BOARD, .version = C64_VERSION, .dir = ui_cfg.dir,
                                      .dir_size = sizeof ui_cfg.dir, .in_drive = c64_mounted_disk};
            const browser_result_t r = browser_run(&bc, path, sizeof path);
            if (r == BROWSER_LOAD || r == BROWSER_MOUNT) {
                act = r == BROWSER_LOAD ? ACT_LOAD : ACT_MOUNT;
                break;
            }
            if (r == BROWSER_BACK && !from_menu) break;
            files = false;
            continue;
        }
        const ingame_ctx_t ic = {.shot = px, .shot_stride = C64_DISPLAY_WIDTH, .title = title,
                                 .disk = c64_mounted_disk[0] ? disk : NULL, .cartridge = c64_has_cartridge,
                                 .joy_port = &ui_cfg.joy_port};
        const ig_result_t r = ingame_menu(&ic);
        if (r == IG_FILES) {
            files = from_menu = true;
            continue;
        }
        if (r == IG_SETTINGS) {
            run_settings();
            continue;
        }
        act = r == IG_EJECT ? ACT_EJECT : r == IG_RESET ? ACT_RESET : ACT_NONE;
        break;
    }
    screen_off();

    /* the emulator is back: what changed, to work */
    input_set_joy_port(ui_cfg.joy_port);
    input_set_arrows_joystick(ui_cfg.arrows_joystick != 0);
    if (ui_cfg.palette != before.palette) c64_set_palette(ui_cfg.palette);
    if (ui_cfg.sid_8580 != before.sid_8580) c64_set_sid_type(ui_cfg.sid_8580 != 0);
    if (ui_cfg.audio != before.audio) audio_switch(ui_cfg.audio);
    audio_set_volume(ui_cfg.volume);
    video_set_crt(ui_cfg.crt, ui_cfg.crt_strength);
    switch (act) {
    case ACT_LOAD:
        c64_unmount_disk();
        c64_eject_cartridge();
        c64_load_file(path);
        if (c64info_kind(path) != C64F_PRG && c64info_kind(path) != C64F_CRT) run_in = 50;
        printf("loading %s\n", path);
        break;
    case ACT_MOUNT:
        c64_unmount_disk();
        c64_mount_disk(NULL, 0, path);
        printf("mounted %s\n", path);
        break;
    case ACT_EJECT:
        if (c64_mounted_disk[0]) c64_unmount_disk();
        else c64_eject_cartridge();
        break;
    case ACT_RESET: c64_reset(); break;
    default: break;
    }
    if (memcmp(&ui_cfg, &before, sizeof ui_cfg)) ui_cfg_save();
    if (ui_cfg.cpu_mhz != before.cpu_mhz || ui_cfg.psram_mhz != before.psram_mhz) {
        printf("settings: new clocks, restarting\n");
        frank_reboot_clean(false);
    }
    audio_resume();
}
