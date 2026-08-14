/*
 * Exhaustive equivalence check: the old per-pixel conditional-select
 * text colour computation against the new 2 KB mask-table version in
 * src/VIC.cpp.
 *
 * Covers every (fg, bg, data, half) the renderer can produce:
 * 16 * 16 * 256 * 2 = 131072 cases. Both implementations are copied
 * verbatim from before/after the change.
 *
 *   cc -O2 -o text_color_equiv text_color_equiv.c && ./text_color_equiv
 */
#include <stdio.h>
#include <stdint.h>

typedef union {
    struct { uint8_t a, b, c, d; } a;
    uint32_t b;
} TextColorEntry;

static uint8_t  text_colors[16];
static uint32_t PixelMaskTable[256][2];

/* ---- old ---- */
static uint32_t old_compute(uint8_t fg, uint8_t bg, uint8_t data, int half)
{
    uint8_t fg_col = text_colors[fg];
    uint8_t bg_col = text_colors[bg];
    TextColorEntry entry;
    if (half == 0) {
        entry.a.a = (data & 0x80) ? fg_col : bg_col;
        entry.a.b = (data & 0x40) ? fg_col : bg_col;
        entry.a.c = (data & 0x20) ? fg_col : bg_col;
        entry.a.d = (data & 0x10) ? fg_col : bg_col;
    } else {
        entry.a.a = (data & 0x08) ? fg_col : bg_col;
        entry.a.b = (data & 0x04) ? fg_col : bg_col;
        entry.a.c = (data & 0x02) ? fg_col : bg_col;
        entry.a.d = (data & 0x01) ? fg_col : bg_col;
    }
    return entry.b;
}

/* ---- new ---- */
static void init_pixel_mask_table(void)
{
    for (int d = 0; d < 256; ++d) {
        TextColorEntry e;

        e.a.a = (d & 0x80) ? 0xff : 0x00;
        e.a.b = (d & 0x40) ? 0xff : 0x00;
        e.a.c = (d & 0x20) ? 0xff : 0x00;
        e.a.d = (d & 0x10) ? 0xff : 0x00;
        PixelMaskTable[d][0] = e.b;

        e.a.a = (d & 0x08) ? 0xff : 0x00;
        e.a.b = (d & 0x04) ? 0xff : 0x00;
        e.a.c = (d & 0x02) ? 0xff : 0x00;
        e.a.d = (d & 0x01) ? 0xff : 0x00;
        PixelMaskTable[d][1] = e.b;
    }
}

static uint32_t new_compute(uint8_t fg, uint8_t bg, uint8_t data, int half)
{
    uint32_t fg32 = text_colors[fg] * 0x01010101u;
    uint32_t bg32 = text_colors[bg] * 0x01010101u;
    return bg32 ^ ((fg32 ^ bg32) & PixelMaskTable[data][half]);
}

int main(void)
{
    /*
     * The renderer's palette indices are 0..15 today, but nothing in
     * compute_text_color() depends on that, and Display::init_colors()
     * could hand it any byte. Run the sweep twice: once with the real
     * identity palette, once with a palette whose entries share no bits,
     * which would catch a mask built with the wrong byte order.
     */
    const char *names[2] = { "identity palette", "scrambled palette" };
    long long checked = 0, bad = 0;

    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < 16; ++i) {
            text_colors[i] = (pass == 0) ? (uint8_t)i
                                         : (uint8_t)(0x11 * i + 0x0f);
        }
        init_pixel_mask_table();

        for (int fg = 0; fg < 16; ++fg) {
            for (int bg = 0; bg < 16; ++bg) {
                for (int d = 0; d < 256; ++d) {
                    for (int h = 0; h < 2; ++h) {
                        uint32_t o = old_compute(fg, bg, d, h);
                        uint32_t n = new_compute(fg, bg, d, h);
                        ++checked;
                        if (o != n) {
                            if (bad < 5) {
                                printf("MISMATCH %s fg=%d bg=%d data=0x%02x "
                                       "half=%d old=%08x new=%08x\n",
                                       names[pass], fg, bg, d, h, o, n);
                            }
                            ++bad;
                        }
                    }
                }
            }
        }
        printf("%-18s: swept\n", names[pass]);
    }

    printf("%lld cases checked, %lld mismatches\n", checked, bad);
    return bad ? 1 : 0;
}
