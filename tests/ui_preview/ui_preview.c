/*
 * ui_preview.c - the firmware UI drawn on the desktop, to PNG files
 *
 * The welcome screen, the file browser and the settings window exactly as
 * the board draws them (the same ui_*.c sources, the same character ROM),
 * into a 320x240 buffer with the same palette, each frame a PNG. The board
 * services (input, config, the emulator) are stubbed: ui_key() plays a
 * scripted key list and snapshots the picture before each key.
 *
 *   cc -O1 -I tests/ui_preview/stubs -I src -I src/rp2350 -DC64_BOARD_ID='"M2"' \
 *      -DC64_VERSION='"1.06"' -DSRAM_HOT_PATH=0 tests/ui_preview/ui_preview.c \
 *      src/rp2350/ui_gfx.c src/rp2350/ui_shell.c src/rp2350/ui_files.c \
 *      src/rp2350/ui_menu.c src/rp2350/font6x8.c -x c++ src/rp2350/ROM_data.cpp \
 *      -o /tmp/ui_preview && /tmp/ui_preview OUTDIR
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <stdio.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "board_config.h"
#include "c64_api.h"
#include "disk_loader.h"
#include "font6x8.h"
#include "ui.h"
#include "video.h"
#include "hardware/structs/qmi.h"
#include "pico/stdlib.h"

/* ---- the picture ---- */
static uint8_t fb[UI_H][UI_W];
static uint8_t pal[256][3];
static const char *outdir = ".";
static int shot;

uint8_t *video_row(int y) { return fb[y]; }
void video_set_palette(uint8_t i, uint32_t rgb) { pal[i][0] = rgb >> 16; pal[i][1] = rgb >> 8; pal[i][2] = rgb; }
void video_palette_commit(void) {}
void video_set_c64_palette(int which) {
    static const uint32_t pepto[16] = {0x000000, 0xFFFFFF, 0x68372B, 0x70A4B2, 0x6F3D86, 0x588D43, 0x352879, 0xB8C76F,
                                       0x6F4F25, 0x433900, 0x9A6759, 0x444444, 0x6C6C6C, 0x9AD284, 0x6C5EB5, 0x959595};
    (void)which;
    for (int i = 0; i < 16; i++) video_set_palette(i, pepto[i]);
}
uint32_t video_frame_count(void) { return 0; }
const char *video_output_name(void) { return "HDMI"; }

static void put32(FILE *f, uint32_t v) { fputc(v >> 24, f); fputc(v >> 16, f); fputc(v >> 8, f); fputc(v, f); }
static void chunk(FILE *f, const char *type, const uint8_t *data, uint32_t len) {
    put32(f, len);
    fwrite(type, 1, 4, f);
    if (len) fwrite(data, 1, len, f);
    uint32_t crc = crc32(0, (const uint8_t *)type, 4);
    if (len) crc = crc32(crc, data, len);
    put32(f, crc);
}
static void snapshot(const char *name) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%02d_%s.png", outdir, shot++, name);
    /* 2x2, as the board shows it at 640x480 */
    const int W = UI_W * 2, H = UI_H * 2;
    uint8_t *raw = malloc((size_t)H * (1 + W * 3));
    for (int y = 0; y < H; y++) {
        uint8_t *row = raw + (size_t)y * (1 + W * 3);
        row[0] = 0;
        for (int x = 0; x < W; x++) memcpy(row + 1 + x * 3, pal[fb[y / 2][x / 2]], 3);
    }
    uLongf zlen = compressBound((uLong)H * (1 + W * 3));
    uint8_t *z = malloc(zlen);
    compress2(z, &zlen, raw, (uLong)H * (1 + W * 3), 9);
    FILE *f = fopen(path, "wb");
    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    fwrite(sig, 1, 8, f);
    uint8_t ihdr[13] = {(uint8_t)(W >> 24), (uint8_t)(W >> 16), (uint8_t)(W >> 8), (uint8_t)W,
                        (uint8_t)(H >> 24), (uint8_t)(H >> 16), (uint8_t)(H >> 8), (uint8_t)H, 8, 2, 0, 0, 0};
    chunk(f, "IHDR", ihdr, 13);
    chunk(f, "IDAT", z, (uint32_t)zlen);
    chunk(f, "IEND", NULL, 0);
    fclose(f);
    free(raw);
    free(z);
    printf("%s\n", path);
}

/* ---- the board's services, stubbed ---- */
static uint32_t fake_ms;
static uint32_t first_boot_ok = UINT32_MAX;
uint32_t to_ms_since_boot(absolute_time_t t) { (void)t; return fake_ms; }
absolute_time_t get_absolute_time(void) { return 0; }
void busy_wait_us_32(uint32_t us) { (void)us; }
uint32_t clock_get_hz(int clk) { (void)clk; return 504000000; }
static qmi_hw_t qmi = {{{0}, {3}}};
qmi_hw_t *qmi_hw = &qmi;
size_t frank_psram_size(void) { return 8 << 20; }
void *frank_psram_malloc(size_t n) { return malloc(n); }
absolute_time_t make_timeout_time_ms(uint32_t ms) { (void)ms; return 0; }
int time_reached(absolute_time_t t) { (void)t; return 1; }
void frank_watchdog_feed(void) {}
int frank_console_poll(void (*a)(int), void (*b)(const char *)) { (void)a; (void)b; return -1; }
void frank_crumb(uint32_t s, uint32_t a) { (void)s; (void)a; }
void frank_reboot_clean(bool b) { (void)b; }

const char *audio_name(void) { return "i2s"; }
bool audio_available(int out) { return out != C64_AUDIO_HAT; }
void audio_switch(int out) { (void)out; }
void audio_set_volume(int v) { (void)v; }
const char *sid_offload_name(void) { return "CORE 1"; }

bool sd_card_ok = true;
ui_cfg_t ui_cfg = {.volume = 16, .joy_port = 2, .arrows_joystick = 1, .dir = "/c64"};
bool ui_clocks_reverted;
const char *const ui_audio_names[C64_AUDIO_COUNT] = {"auto", "hdmi", "speaker", "headphones", "hat"};
bool ui_cfg_save(void) { return true; }
void ui_cfg_boot_ok(void) { if (first_boot_ok == UINT32_MAX) first_boot_ok = fake_ms; }

char c64_last_loaded[128] = "/c64/games/Turrican II.d64";
char c64_mounted_disk[128] = "/c64/games/Turrican II.d64";
bool c64_has_cartridge;
void c64_reset(void) {}
void c64_unmount_disk(void) {}
void c64_eject_cartridge(void) {}
void c64_load_file(const char *f) { (void)f; }
void c64_mount_disk(const uint8_t *d, uint32_t s, const char *f) { (void)d; (void)s; (void)f; }
void c64_set_sid_type(bool b) { (void)b; }
void c64_set_palette(int p) { (void)p; }

static bool ui_mode;
void input_poll(void) {}
bool input_ui_key(uint8_t *u, bool *d) { (void)u; (void)d; return false; }
void input_set_ui_mode(bool ui) { ui_mode = ui; }
void input_set_joy_port(int p) { (void)p; }
void input_set_arrows_joystick(bool b) { (void)b; }

/* a fake card */
static disk_entry_t entries[] = {
    {"demos", 0, DISK_DIR}, {"games", 0, DISK_DIR}, {"tools", 0, DISK_DIR},
    {"Boulder Dash.d64", 174848, DISK_D64}, {"Bubble Bobble.d64", 174848, DISK_D64},
    {"Giana Sisters.d64", 174848, DISK_D64}, {"Impossible Mission.prg", 38912, DISK_PRG},
    {"Last Ninja 2 (side A).d64", 174848, DISK_D64}, {"Mayhem in Monsterland.d64", 174848, DISK_D64},
    {"Prince of Persia (EasyFlash).crt", 1048656, DISK_CRT}, {"Sam's Journey.d81", 819200, DISK_D81},
    {"Turrican II.d64", 174848, DISK_D64}, {"Uridium.prg", 29123, DISK_PRG}, {"Wizball.d64", 174848, DISK_D64},
    {"Zak McKracken (disk 1).g64", 333744, DISK_G64},
};
static char cwd[128] = "/c64/games";
void disk_loader_init(void) {}
int disk_loader_scan_dir(const char *p) { if (p) snprintf(cwd, sizeof(cwd), "%s", p); return (int)(sizeof(entries) / sizeof(entries[0])); }
int disk_loader_get_count(void) { return (int)(sizeof(entries) / sizeof(entries[0])); }
const disk_entry_t *disk_loader_get_entry(int i) { return i >= 0 && i < disk_loader_get_count() ? &entries[i] : NULL; }
const char *disk_loader_get_path(int i) { static char p[200]; snprintf(p, sizeof(p), "%s/%s", cwd, entries[i].name); return p; }
const char *disk_loader_get_cwd(void) { return cwd; }
int disk_loader_delete(int i) { (void)i; return 0; }
const char *disk_loader_type_name(int t) {
    static const char *const n[] = {"D64", "G64", "T64", "TAP", "PRG", "CRT", "D81", "DIR"};
    return n[t];
}

/* ---- the scripted keys: a snapshot before each ---- */
static const int *script;
static int script_n, script_i;
static const char *script_name;
static bool welcome_mode, welcome_snapshots;
static uint32_t welcome_start;
static int welcome_keys[2], welcome_key_i, welcome_shot_i;

int ui_key(int timeout_ms) {
    if (welcome_mode) {
        assert(ui_mode);
        const uint32_t elapsed = fake_ms - welcome_start;
        static const uint32_t times[] = {0, 1200, 4000, 7600};
        if (welcome_snapshots && welcome_shot_i < 4 && elapsed >= times[welcome_shot_i]) {
            char name[64];
            snprintf(name, sizeof(name), "%s_%lu", script_name, (unsigned long)elapsed);
            snapshot(name);
            ++welcome_shot_i;
        }
        if (welcome_key_i < 2 && welcome_keys[welcome_key_i] >= 0
            && elapsed >= (uint32_t)welcome_keys[welcome_key_i]) {
            ++welcome_key_i;
            return UIK_SPACE;
        }
        fake_ms += timeout_ms > 0 ? (uint32_t)timeout_ms : 20;
        return -1;
    }
    (void)timeout_ms;
    if (script_i == 0 || script[script_i - 1] != UIK_ESCAPE) {
        char name[64];
        snprintf(name, sizeof(name), "%s_%d", script_name, script_i);
        ui_present();
        if (!strcmp(script_name, "drive_layout") && script_i == 4) {
            const char *label = "Drive mode";
#if EMUL_1541_PROC
            const char *value = "1541 CPU";
#else
            const char *value = "DOS level";
#endif
            const int value_x = 136 - (int)strlen(value) * UI_FONT_W;
#if EMUL_1541_PROC
            const bool value_shown = true;
#else
            const bool value_shown = false;
#endif
            for (int y = 0; y < UI_FONT_H; ++y) {
                for (int x = 19; x < 136; ++x) {
                    bool ink = false;
                    if (x >= 19 && x < 19 + (int)strlen(label) * UI_FONT_W) {
                        const int pos = x - 19;
                        ink = font6x8[(unsigned char)label[pos / UI_FONT_W] - 32][y] & (0x80 >> (pos % UI_FONT_W));
                    } else if (value_shown && x >= value_x) {
                        const int pos = x - value_x;
                        ink = font6x8[(unsigned char)value[pos / UI_FONT_W] - 32][y] & (0x80 >> (pos % UI_FONT_W));
                    }
                    assert(fb[44 + y][x] == (ink ? U_WHITE : U_SEL));
                }
            }
        }
        snapshot(name);
    }
    if (script_i >= script_n) return UIK_ESCAPE;
    return script[script_i++];
}
void ui_key_flush(void) {}
char ui_key_char(int usage) {
    if (usage >= 0x04 && usage <= 0x1D) return (char)('a' + usage - 0x04);
    if (usage >= 0x1E && usage <= 0x26) return (char)('1' + usage - 0x1E);
    return 0;
}

static void run(const char *name, void (*window)(void), const int *keys, int n) {
    script = keys; script_n = n; script_i = 0; script_name = name;
    window();
}

static void welcome(const char *name, const char *notice, int key1, int key2,
                    bool snapshots, bool launches, uint32_t duration) {
    script_name = name;
    welcome_mode = true;
    welcome_snapshots = snapshots;
    welcome_start = fake_ms;
    welcome_keys[0] = key1;
    welcome_keys[1] = key2;
    welcome_key_i = welcome_shot_i = 0;
    first_boot_ok = UINT32_MAX;
    assert(ui_shell_welcome(notice) == launches);
    assert(!ui_mode);
    assert(fake_ms - welcome_start == duration);
    assert(first_boot_ok != UINT32_MAX);
    welcome_mode = false;
}

/* a fake C64 screen under the windows: the READY. screen */
static void c64_screen(void) {
    ui_fill(0, 0, UI_W, UI_H, C64_LIGHT_BLUE);
    ui_fill(C64_SCREEN_X, C64_SCREEN_Y, 320, 200, C64_BLUE);
    ui_c64_text_center(1, "**** COMMODORE 64 BASIC V2 ****", C64_LIGHT_BLUE, C64_BLUE);
    ui_c64_text(1, 3, "64K RAM SYSTEM  38911 BASIC BYTES FREE", C64_LIGHT_BLUE, C64_BLUE, false);
    ui_c64_text(0, 5, "READY.", C64_LIGHT_BLUE, C64_BLUE, false);
    ui_c64_text(0, 6, "LOAD\"*\",8,1", C64_LIGHT_BLUE, C64_BLUE, false);
    ui_c64_text(0, 8, "SEARCHING FOR *", C64_LIGHT_BLUE, C64_BLUE, false);
    ui_c64_text(0, 9, "LOADING", C64_LIGHT_BLUE, C64_BLUE, false);
    ui_c64_text(0, 10, "READY.", C64_LIGHT_BLUE, C64_BLUE, false);
    ui_c64_text(0, 11, " ", C64_LIGHT_BLUE, C64_BLUE, true);
}

int main(int argc, char **argv) {
    if (argc > 1) outdir = argv[1];
    video_set_c64_palette(0);
    ui_gfx_init();

    welcome("welcome", NULL, -1, -1, true, false, 8000);
    assert(first_boot_ok >= 1500 && first_boot_ok <= 1520);
    welcome("welcome_skip", NULL, 1000, -1, false, false, 1000);
    snprintf(ui_cfg.autostart, sizeof(ui_cfg.autostart), "/c64/games/Turrican II.d64");
    welcome("welcome_autostart", NULL, -1, -1, true, true, 8000);
    welcome("welcome_cancel", NULL, 1200, -1, true, false, 8000);
    welcome("welcome_cancel_skip", NULL, 1000, 2000, false, false, 2000);
    sd_card_ok = false;
    welcome("welcome_no_sd", NULL, -1, -1, true, false, 8000);
    sd_card_ok = true;
    ui_cfg.autostart[0] = 0;
    fake_ms = UINT32_MAX - 4000;
    welcome("welcome_clock_reset", "CLOCKS RESET: THE LAST START FAILED",
            -1, -1, true, false, 8000);

    c64_screen();
    {
        static const int keys[] = {UIK_DOWN, UIK_DOWN, UIK_DOWN, UIK_DOWN, UIK_DOWN, UIK_DOWN, UIK_DOWN, UIK_DOWN,
                                   UIK_DOWN, UIK_DOWN, UIK_DELETE, UIK_ESCAPE};
        run("files", ui_files_run, keys, (int)(sizeof(keys) / sizeof(keys[0])));
    }
    {
        static const int keys[] = {UIK_F11, UIK_DOWN};
        run("files_f11", ui_files_run, keys, (int)(sizeof(keys) / sizeof(keys[0])));
        assert(script_i == 1 && !ui_mode);
    }
    c64_mounted_disk[0] = 0;
    c64_has_cartridge = false;
    {
        static const int keys[] = {UIK_DOWN, UIK_DOWN, UIK_DOWN, UIK_ENTER, UIK_ESCAPE, UIK_ESCAPE};
        run("drive_layout", ui_menu_run, keys, (int)(sizeof(keys) / sizeof(keys[0])));
    }
    snprintf(c64_mounted_disk, sizeof(c64_mounted_disk), "/c64/games/Turrican II.d64");
    c64_screen();
    {
        static const int keys[] = {UIK_ENTER, UIK_DOWN, UIK_ESCAPE, UIK_DOWN, UIK_DOWN, UIK_DOWN, UIK_DOWN, UIK_ENTER,
                                   UIK_ESCAPE, UIK_DOWN, UIK_DOWN, UIK_ENTER, UIK_ESCAPE, UIK_ESCAPE};
        run("settings", ui_menu_run, keys, (int)(sizeof(keys) / sizeof(keys[0])));
    }
    return 0;
}
