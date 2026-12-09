/*
 *  vic_pixel_equiv.c - the VIC's word-wise pixel path against the loops it replaced
 *
 *  FRANK C64 - Commodore 64 emulator for RP2350
 *  Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  src/VIC_SC.cpp (accurate mode) loads the pixel shifter through two
 *  expansion tables (bit_nibbles, mc_nibbles) and draws a cycle's eight
 *  pixels as one word of nibbles written through nibble_pair, with
 *  XSCROLL folded into shifts. Frodo built the shifter one nibble at a
 *  time from a colour array and wrote the pixels in loops. The two must
 *  agree bit for bit: a wrong nibble order or a carry between nibbles
 *  shows only as subtly wrong pixels, which nothing reports.
 *
 *  Every standard-mode load (256 graphics bytes x 16 x 16 colours),
 *  a wide sample of multicolour loads, and two million random draws at
 *  every XSCROLL - the shifter and background before, the loaded word -
 *  compared: the eight output bytes, the foreground mask, what is left
 *  in the shifter.
 *
 *  cc -O2 -Wall -o /tmp/vic_pixel_equiv tests/vic_pixel_equiv.c && /tmp/vic_pixel_equiv
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#define BN(g) ((uint32_t)( \
	(((g) >> 7) & 1) | ((((g) >> 6) & 1) << 4) | ((((g) >> 5) & 1) << 8) | ((((g) >> 4) & 1) << 12) | \
	((((g) >> 3) & 1) << 16) | ((((g) >> 2) & 1) << 20) | ((((g) >> 1) & 1) << 24) | (((g) & 1) << 28)))
#define MN(g) ((uint32_t)( \
	(((g) >> 6) & 3) * 0x11 | ((((g) >> 4) & 3) * 0x1100) | ((((g) >> 2) & 3) * 0x110000) | (((g) & 3) * 0x11000000u)))
#define T8(F, b) F(b), F(b + 1), F(b + 2), F(b + 3), F(b + 4), F(b + 5), F(b + 6), F(b + 7)
#define T64(F, b) T8(F, b), T8(F, b + 8), T8(F, b + 16), T8(F, b + 24), T8(F, b + 32), T8(F, b + 40), T8(F, b + 48), T8(F, b + 56)
static const uint32_t bit_nibbles[256] = { T64(BN, 0), T64(BN, 64), T64(BN, 128), T64(BN, 192) };
static const uint32_t mc_nibbles[256] = { T64(MN, 0), T64(MN, 64), T64(MN, 128), T64(MN, 192) };
static const uint16_t nibble_pair_tab[256] = {
#define NP(b) ((uint16_t)(((b) & 0x0f) | (((b) >> 4) << 8)))
#define NP8(b) NP(b), NP(b + 1), NP(b + 2), NP(b + 3), NP(b + 4), NP(b + 5), NP(b + 6), NP(b + 7)
#define NP64(b) NP8(b), NP8(b + 8), NP8(b + 16), NP8(b + 24), NP8(b + 32), NP8(b + 40), NP8(b + 48), NP8(b + 56)
	NP64(0), NP64(64), NP64(128), NP64(192)
};
typedef struct { uint32_t pixel_shifter, back_pixel; uint8_t fore_mask_shifter; } S;
// old shifter load for std (c0,c1) and multi (c0..c3)
static void old_std(S *s, uint8_t g, unsigned c0, unsigned c1) {
	unsigned c[2] = {c0, c1}; uint32_t v; s->fore_mask_shifter = g;
	v = c[g&1]; g>>=1; for (int i = 0; i < 7; i++){ v=(v<<4)|c[g&1]; g>>=1; }
	s->pixel_shifter = v; s->back_pixel = c0 << 28;
}
static void old_multi(S *s, uint8_t g, unsigned c0, unsigned c1, unsigned c2, unsigned c3) {
	unsigned c[4]={c0,c1,c2,c3}; uint32_t v; s->fore_mask_shifter = (g & 0xaa) | ((g & 0xaa) >> 1);
	v = c[g&3]; v=(v<<4)|c[g&3]; g>>=2; v=(v<<4)|c[g&3]; v=(v<<4)|c[g&3]; g>>=2; v=(v<<4)|c[g&3]; v=(v<<4)|c[g&3]; g>>=2; v=(v<<4)|c[g&3]; v=(v<<4)|c[g&3];
	s->pixel_shifter = v; s->back_pixel = c0 << 28;
}
static void new_std(S *s, uint8_t g, unsigned c0, unsigned c1) {
	s->fore_mask_shifter = g; s->pixel_shifter = c0 * 0x11111111u ^ ((c0 ^ c1) * bit_nibbles[g]); s->back_pixel = c0 << 28;
}
static void new_multi(S *s, uint8_t g, unsigned c0, unsigned c1, unsigned c2, unsigned c3) {
	s->fore_mask_shifter = (g & 0xaa) | ((g & 0xaa) >> 1);
	const uint32_t t = mc_nibbles[g], lo = t & 0x11111111u, hi = (t >> 1) & 0x11111111u, m3 = lo & hi, m1 = lo ^ m3, m2 = hi ^ m3, m0 = 0x11111111u ^ (lo | hi);
	s->pixel_shifter = c0 * m0 | c1 * m1 | c2 * m2 | c3 * m3; s->back_pixel = c0 << 28;
}
// old draw with a given loaded shifter (load is a function of (g, colours), already compared), x_scroll
static void old_draw(S *s, unsigned xs, const S *loaded, uint8_t out[8], uint8_t *fm) {
	// s: state before (pixel_shifter, back_pixel, fore_mask_shifter); loaded: state after load
	uint8_t *p = out;
	if (xs == 0) {
		uint32_t v = loaded->pixel_shifter;
		for (int i = 0; i < 8; i++){ *p++ = v & 0xf; v = (v >> 4) | loaded->back_pixel; }
		s->pixel_shifter = v; s->back_pixel = loaded->back_pixel; *fm = loaded->fore_mask_shifter;
	} else {
		uint32_t v = s->pixel_shifter;
		for (unsigned i = 0; i < xs; i++){ *p++ = v & 0xf; v = (v >> 4) | s->back_pixel; }
		uint8_t m0 = s->fore_mask_shifter << (8 - xs);
		v = loaded->pixel_shifter;
		for (unsigned i = 0; i < 8 - xs; i++){ *p++ = v & 0xf; v = (v >> 4) | loaded->back_pixel; }
		s->pixel_shifter = v; s->back_pixel = loaded->back_pixel;
		uint8_t m1 = loaded->fore_mask_shifter >> xs; *fm = m0 | m1;
	}
}
static void new_draw(S *s, unsigned xs, const S *loaded, uint8_t out[8], uint8_t *fm) {
	uint32_t o, left;
	if (xs == 0) { o = loaded->pixel_shifter; left = (loaded->back_pixel >> 28) * 0x11111111u; *fm = loaded->fore_mask_shifter; }
	else {
		const unsigned sh = 4 * xs; const uint32_t old = s->pixel_shifter; uint8_t m0 = s->fore_mask_shifter << (8 - xs);
		const uint32_t nw = loaded->pixel_shifter;
		o = (old & ((1u << sh) - 1)) | (nw << sh);
		left = (nw >> (32 - sh)) | (((loaded->back_pixel >> 28) * 0x11111111u) << sh);
		uint8_t m1 = loaded->fore_mask_shifter >> xs; *fm = m0 | m1;
	}
	uint32_t pw[2];
	pw[0] = nibble_pair_tab[o & 0xff] | ((uint32_t)nibble_pair_tab[(o >> 8) & 0xff] << 16);
	pw[1] = nibble_pair_tab[(o >> 16) & 0xff] | ((uint32_t)nibble_pair_tab[o >> 24] << 16);
	memcpy(out, pw, 8);
	s->pixel_shifter = left; s->back_pixel = loaded->back_pixel;
}
int main(void) {
	long n = 0;
	// loads
	for (unsigned g = 0; g < 256; g++) for (unsigned c0 = 0; c0 < 16; c0++) for (unsigned c1 = 0; c1 < 16; c1++) {
		S a, b; memset(&a, 0, sizeof a); memset(&b, 0, sizeof b); old_std(&a, g, c0, c1); new_std(&b, g, c0, c1);
		if (memcmp(&a, &b, sizeof a)) { printf("std mismatch g=%02x c0=%u c1=%u %08x %08x\n", g, c0, c1, a.pixel_shifter, b.pixel_shifter); return 1; }
		n++;
	}
	for (unsigned g = 0; g < 256; g++) for (unsigned c0 = 0; c0 < 16; c0++) for (unsigned c1 = 0; c1 < 16; c1 += 3) for (unsigned c2 = 0; c2 < 16; c2 += 5) for (unsigned c3 = 0; c3 < 16; c3++) {
		S a, b; memset(&a, 0, sizeof a); memset(&b, 0, sizeof b); old_multi(&a, g, c0, c1, c2, c3); new_multi(&b, g, c0, c1, c2, c3);
		if (memcmp(&a, &b, sizeof a)) { printf("multi mismatch g=%02x\n", g); return 1; }
		n++;
	}
	// draws: random previous states and loads
	srand(1);
	for (long i = 0; i < 2000000; i++) {
		S prev; prev.pixel_shifter = (uint32_t)rand() ^ ((uint32_t)rand() << 16); prev.back_pixel = (rand() & 0xf) << 28; prev.fore_mask_shifter = rand();
		S loaded; loaded.pixel_shifter = (uint32_t)rand() ^ ((uint32_t)rand() << 16); loaded.back_pixel = (rand() & 0xf) << 28; loaded.fore_mask_shifter = rand();
		unsigned xs = rand() & 7;
		S a = prev, b = prev; uint8_t oa[8], ob[8], fa, fb;
		old_draw(&a, xs, &loaded, oa, &fa); new_draw(&b, xs, &loaded, ob, &fb);
		if (memcmp(oa, ob, 8) || fa != fb || a.pixel_shifter != b.pixel_shifter || a.back_pixel != b.back_pixel) {
			printf("draw mismatch xs=%u old=%08x new=%08x -> %08x/%08x\n", xs, prev.pixel_shifter, loaded.pixel_shifter, a.pixel_shifter, b.pixel_shifter); return 1; }
		n++;
	}
	printf("all %ld cases identical\n", n); return 0;
}
