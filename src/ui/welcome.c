/*
 * frank-c64 — the welcome screen (see welcome.h)
 *
 * The model: the breadbin C64 (its case sloping up to the back, the keys in
 * rows, the function keys down the right, the power LED's badge) and the
 * 1541 drive beside it (its slot, its door lever, the busy light); a few
 * hundred edges, turned about the vertical and seen from a little above,
 * in perspective. frank-cpc's wireframe renderer.
 *
 * The page round it is composed in ui_back and put on screen once: the
 * C64's blue screen in its light blue border. The edges are then drawn
 * there too, anti-aliased (Wu's lines through two 16-step ramps from the
 * screen's blue: the cases the C64's light blue brightened, the keys its
 * cyan, the far edges dimmer), each frame's first erased by drawing them
 * again as paper. The box that changed is then copied to the screen in the
 * vertical blank: lines drawn straight on the screen's rows flicker.
 *
 * Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "welcome.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ui_core.h"

#define FRAMES 450
#define SX0 32          /* the C64's screen in its border */
#define SY0 24
#define SX1 608
#define SY1 420
#define AX0 40          /* the model's area: nothing else is drawn there */
#define AY0 108
#define AX1 600
#define AY1 380
#define CX 320          /* the model's centre on screen */
#define CY 226
#define FOCAL 1130.0f
#define DIST 190.0f

#define R_CASE ART_BASE           /* the screen's blue -> light blue */
#define R_KEYS (ART_BASE + 16)    /* the screen's blue -> cyan */
#define C_PAPER R_CASE            /* the C64's blue */

/* ---- the model ---- */

#define MAX_V 900
#define MAX_E 520
/* the model and its projections: the menus' own, in PSRAM (ui_hal.h) */
static float vx[MAX_V] UI_PSRAM_BSS, vy[MAX_V] UI_PSRAM_BSS, vz[MAX_V] UI_PSRAM_BSS;
static uint16_t ea[MAX_E] UI_PSRAM_BSS, eb[MAX_E] UI_PSRAM_BSS;
static uint8_t eramp[MAX_E] UI_PSRAM_BSS;
static int nv, ne;

static int vert(float x, float y, float z) {
    vx[nv] = x, vy[nv] = y, vz[nv] = z;
    return nv++;
}
static void edge(int a, int b, uint8_t ramp) {
    if (ne >= MAX_E) return;
    ea[ne] = (uint16_t)a, eb[ne] = (uint16_t)b, eramp[ne] = ramp;
    ne++;
}
/* a box: x0..x1, y0..y1, z0..z1 */
static void box(float x0, float x1, float y0, float y1, float z0, float z1, uint8_t r) {
    const int b = nv;
    for (int i = 0; i < 8; i++) vert(i & 1 ? x1 : x0, i & 2 ? y1 : y0, i & 4 ? z1 : z0);
    static const uint8_t e[12][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (int i = 0; i < 12; i++) edge(b + e[i][0], b + e[i][1], r);
}
/* a quad from four points */
static void quad(int a, int b, int c, int d, uint8_t r) {
    edge(a, b, r), edge(b, c, r), edge(c, d, r), edge(d, a, r);
}

/* the breadbin's top: y and z at v (0 the front, 1 the back) */
#define KW 20.2f    /* half its width */
#define KD 10.8f    /* half its depth */
#define KF 3.2f     /* its height at the front */
#define KB 6.6f     /* at the back */
static float top_y(float v) { return KF + (KB - KF) * v + 0.3f; }
static float top_z(float v) { return KD - 2.0f * KD * v; }

/* a key on the top: x0..x1, v0..v1 */
static void key(float x0, float x1, float v0, float v1) {
    const int a = vert(x0, top_y(v0), top_z(v0)), b = vert(x1, top_y(v0), top_z(v0));
    const int c = vert(x1, top_y(v1), top_z(v1)), d = vert(x0, top_y(v1), top_z(v1));
    quad(a, b, c, d, R_KEYS);
}

static void build(void) {
    nv = ne = 0;
    /* the breadbin: its top rising to the back, the back's edge rounded
     * (a chamfer) down to the base */
    const float xs[2] = {-KW, KW};
    int p[2][6];
    for (int s = 0; s < 2; s++) {
        p[s][0] = vert(xs[s], 0, KD);
        p[s][1] = vert(xs[s], KF, KD);
        p[s][2] = vert(xs[s], KB, -KD + 2.0f);
        p[s][3] = vert(xs[s], KB - 1.2f, -KD + 0.4f);
        p[s][4] = vert(xs[s], KB - 2.8f, -KD);
        p[s][5] = vert(xs[s], 0, -KD);
        for (int i = 0; i < 6; i++) edge(p[s][i], p[s][(i + 1) % 6], R_CASE);
    }
    for (int i = 0; i < 6; i++) edge(p[0][i], p[1][i], R_CASE);
    /* the keys: four rows of seventeen, the space bar, the function keys */
    const float x0 = -17.6f, kw = 1.55f, gap = 0.32f;
    for (int r = 0; r < 4; r++) {
        const float v0 = 0.30f + r * 0.14f, v1 = v0 + 0.11f;
        const float off = r == 1 ? 0.5f : r == 2 ? 0.9f : r == 3 ? 1.3f : 0.0f;
        for (int k = 0; k < 17; k++) {
            const float kx = x0 + off + k * (kw + gap);
            if (kx + kw > 14.3f) break;
            key(kx, kx + kw, v0, v1);
        }
    }
    key(-9.0f, 5.0f, 0.15f, 0.26f);   /* the space bar */
    for (int r = 0; r < 4; r++) {       /* f1, f3, f5, f7: down the right */
        const float v0 = 0.30f + r * 0.14f;
        key(15.6f, 18.4f, v0, v0 + 0.11f);
    }
    /* the badge and its power light, front left of the keys' top */
    key(-17.6f, -13.0f, 0.86f, 0.94f);
    /* the 1541 beside it: a box, its front's slot and door lever, the busy light */
    const float dx0 = KW + 4.0f, dx1 = dx0 + 20.0f, dz0 = KD, dz1 = dz0 - 32.0f, dh = 9.7f;
    box(dx0, dx1, 0.0f, dh, dz1, dz0, R_CASE);
    {
        const float z = dz0 + 0.02f;
        const int a = vert(dx0 + 2.0f, 4.2f, z), b = vert(dx1 - 2.0f, 4.2f, z), c = vert(dx1 - 2.0f, 7.2f, z),
                  d = vert(dx0 + 2.0f, 7.2f, z);
        quad(a, b, c, d, R_CASE);
        edge(vert(dx0 + 4.0f, 5.7f, z), vert(dx1 - 4.0f, 5.7f, z), R_KEYS);   /* the slot */
        const int l0 = vert(dx0 + 9.0f, 5.1f, z + 0.6f), l1 = vert(dx0 + 11.0f, 5.1f, z + 0.6f),
                  l2 = vert(dx0 + 11.0f, 6.3f, z + 0.6f), l3 = vert(dx0 + 9.0f, 6.3f, z + 0.6f);
        quad(l0, l1, l2, l3, R_KEYS);                                          /* the lever */
        const int e0 = vert(dx0 + 2.5f, 1.4f, z), e1 = vert(dx0 + 4.0f, 1.4f, z), e2 = vert(dx0 + 4.0f, 2.2f, z),
                  e3 = vert(dx0 + 2.5f, 2.2f, z);
        quad(e0, e1, e2, e3, R_KEYS);                                          /* the lights */
        const int f0 = vert(dx0 + 5.0f, 1.4f, z), f1 = vert(dx0 + 6.5f, 1.4f, z), f2 = vert(dx0 + 6.5f, 2.2f, z),
                  f3 = vert(dx0 + 5.0f, 2.2f, z);
        quad(f0, f1, f2, f3, R_KEYS);
    }
    /* the whole thing about its middle */
    float minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f, minz = 1e9f, maxz = -1e9f;
    for (int i = 0; i < nv; i++) {
        minx = fminf(minx, vx[i]), maxx = fmaxf(maxx, vx[i]);
        miny = fminf(miny, vy[i]), maxy = fmaxf(maxy, vy[i]);
        minz = fminf(minz, vz[i]), maxz = fmaxf(maxz, vz[i]);
    }
    for (int i = 0; i < nv; i++) {
        vx[i] -= (minx + maxx) / 2;
        vy[i] -= (miny + maxy) / 2;
        vz[i] -= (minz + maxz) / 2;
    }
}

/* ---- drawing in ui_back ---- */

static float px[MAX_V] UI_PSRAM_BSS, py[MAX_V] UI_PSRAM_BSS, pz[MAX_V] UI_PSRAM_BSS;   /* this frame's projection */
static float ox0[MAX_E] UI_PSRAM_BSS, oy0[MAX_E] UI_PSRAM_BSS, ox1[MAX_E] UI_PSRAM_BSS,
    oy1[MAX_E] UI_PSRAM_BSS;   /* the last frame's edges */
static bool drawn;

static void project(float yaw, float pitch) {
    const float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch);
    for (int i = 0; i < nv; i++) {
        const float x = vx[i] * cy + vz[i] * sy, z = -vx[i] * sy + vz[i] * cy;
        const float y = vy[i] * cp - z * sp, d = vy[i] * sp + z * cp;   /* d: towards the viewer */
        const float k = FOCAL / (DIST - d);
        px[i] = CX + x * k;
        py[i] = CY - y * k;
        pz[i] = d;
    }
}

/* coverage a (0..15) of ramp at x, y: a pixel keeps the most it has of
 * either ramp; erasing (a < 0) puts the paper back */
static void plot(int x, int y, uint8_t ramp, int a) {
    if (x < AX0 || x >= AX1 || y < AY0 || y >= AY1) return;
    uint8_t *p = ui_back + y * GFX_W + x;
    if (a < 0) {
        *p = C_PAPER;
        return;
    }
    const int cur = *p >= R_CASE && *p < R_CASE + 32 ? (*p - R_CASE) & 15 : 0;
    if (a > cur) *p = (uint8_t)(ramp + a);
}

/* Wu's line, at most `level` (1..15); level < 0 erases */
static void line(float x0, float y0, float x1, float y1, uint8_t ramp, int level) {
    const bool steep = fabsf(y1 - y0) > fabsf(x1 - x0);
    if (steep) {
        float t = x0; x0 = y0; y0 = t;
        t = x1; x1 = y1; y1 = t;
    }
    if (x0 > x1) {
        float t = x0; x0 = x1; x1 = t;
        t = y0; y0 = y1; y1 = t;
    }
    const float dx = x1 - x0, g = dx > 0.001f ? (y1 - y0) / dx : 0;
    const int xs = (int)floorf(x0 + 0.5f), xe = (int)floorf(x1 + 0.5f);
    float y = y0 + g * ((float)xs - x0);
    for (int x = xs; x <= xe; x++, y += g) {
        const int iy = (int)floorf(y);
        const float f = y - (float)iy;
        const int a1 = level < 0 ? -1 : (int)((1.0f - f) * (float)level + 0.5f), a2 = level < 0 ? -1 : (int)(f * (float)level + 0.5f);
        if (steep) {
            plot(iy, x, ramp, a1);
            plot(iy + 1, x, ramp, a2);
        } else {
            plot(x, iy, ramp, a1);
            plot(x, iy + 1, ramp, a2);
        }
    }
}

/* the box round the model as projected */
typedef struct {
    int x0, y0, x1, y1;
} box_t;

static box_t bounds(void) {
    float x0 = AX1, y0 = AY1, x1 = AX0, y1 = AY0;
    for (int i = 0; i < nv; i++) {
        x0 = fminf(x0, px[i]), x1 = fmaxf(x1, px[i]);
        y0 = fminf(y0, py[i]), y1 = fmaxf(y1, py[i]);
    }
    const box_t b = {(int)fmaxf(x0 - 2, AX0), (int)fmaxf(y0 - 2, AY0), (int)fminf(x1 + 3, AX1), (int)fminf(y1 + 3, AY1)};
    return b;
}

/* the model turned, in ui_back; the box that changed there */
static box_t frame_draw(float yaw, float pitch) {
    static box_t last;
    if (drawn)
        for (int e = 0; e < ne; e++) line(ox0[e], oy0[e], ox1[e], oy1[e], 0, -1);
    project(yaw, pitch);
    for (int e = 0; e < ne; e++) {
        const int a = ea[e], b = eb[e];
        /* nearer edges brighter: 15 at the front, 7 at the back */
        const float d = (pz[a] + pz[b]) * 0.5f;
        int lv = 12 + (int)(d * 0.12f);
        lv = lv < 7 ? 7 : lv > 15 ? 15 : lv;
        line(px[a], py[a], px[b], py[b], eramp[e], lv);
        ox0[e] = px[a], oy0[e] = py[a], ox1[e] = px[b], oy1[e] = py[b];
    }
    const box_t now = bounds(), was = drawn ? last : now;
    last = now;
    drawn = true;
    const box_t b = {now.x0 < was.x0 ? now.x0 : was.x0, now.y0 < was.y0 ? now.y0 : was.y0,
                     now.x1 > was.x1 ? now.x1 : was.x1, now.y1 > was.y1 ? now.y1 : was.y1};
    return b;
}

/* ---- the page ---- */

static void page(const welcome_ctx_t *c) {
    gfx_target(ui_back);
    gfx_fill(0, 0, GFX_W, GFX_H, C_BAR);                       /* the border */
    gfx_fill(SX0, SY0, SX1 - SX0, SY1 - SY0, C_PAPER);         /* the screen */
    /* FRANK C64 in the C64's letters, the badge's rainbow under it */
    const int w = pix_width("FRANK C64", 4), x = GFX_W / 2 - w / 2;
    pix_draw(x + 4, 46 + 4, "FRANK C64", 4, C_BLACK, NULL, -1);
    const int x2 = pix_draw(x, 46, "FRANK ", 4, R_CASE + 15, NULL, -1);
    pix_draw(x2, 46, "C64", 4, R_KEYS + 15, NULL, -1);
    for (int i = 0; i < 5; i++) gfx_fill(x, 84 + i * 3, w, 2, (uint8_t)(C_RAINBOW + i));
    pix_draw_center(GFX_W / 2, 388, "COMMODORE 64 ON THE RP2350", 2, R_KEYS + 15, NULL, -1);
    if (c->notice) pix_draw_center(GFX_W / 2, 404, c->notice, 2, C_RAINBOW, NULL, -1);
    char f[96];
    snprintf(f, sizeof f, "v%s  \xC2\xB7  %s  \xC2\xB7  %s", c->version, c->board, c->clocks);
    text_draw_center(&font_small, GFX_W / 2, 446, f, RAMP_CHROME);
    text_level_max(12);
    text_draw_center(&font_small, GFX_W / 2, 466, "\xC2\xA9 2024-2026 Mikhail Matveev, https://rh1.tech", RAMP_CHROME);
    text_level_max(15);
}

bool welcome_run(const welcome_ctx_t *c) {
    theme_load_palette();
    const uint32_t blue = ui_c64_colour(6);
    pal_set(C_PAPER, blue);
    pal_ramp(R_CASE, blue, pal_mix(ui_c64_colour(14), 0xFFFFFFU, 150));   /* light blue, brightened */
    pal_ramp(R_KEYS, blue, pal_mix(ui_c64_colour(3), 0x40FFF0U, 110));    /* cyan, stronger */
    build();
    page(c);
    ui_show(0);
    ui_present();
    ui_input_flush();
    drawn = false;
    bool done = false;
    uint32_t t = ui_hal_ms();
    for (int f = 0; f < FRAMES && !done;) {
        if (ui_input(NULL)) done = true;
        /* a turn in about six seconds, from the front left; a slow nod */
        const float yaw = -0.5f + (float)f * 0.0175f, pitch = 0.45f + 0.08f * sinf((float)f * 0.02f);
        ui_show(f < 16 ? ui_ease_io(f + 1, 16) : 256);
        const box_t b = frame_draw(yaw, pitch);
        ui_hal_wait_vblank();
        ui_copy_rect(b.x0, b.y0, b.x1 - b.x0, b.y1 - b.y0);
        /* f in 60ths of a second: a slow frame does not slow the turn */
        const uint32_t now = ui_hal_ms(), n = (now - t + 8) * 60 / 1000;
        f += n ? (int)n : 1;
        t = now;
    }
    ui_fade_out(16);
    return done;
}
