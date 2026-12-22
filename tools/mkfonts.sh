#!/bin/bash
# frank-genesis — regenerates src/ui/fonts/*.h from fonts/*.ttf (Inter 4.1, SIL
# OFL 1.1) with tools/mkfont.py (frank-kickstart's). The headers are
# committed; run this only to change them.
# SPDX-License-Identifier: GPL-3.0-or-later
set -e
cd "$(dirname "$0")/.."
F=fonts
O=src/ui/fonts
# Latin, Latin-1, Cyrillic (Russian), and the symbols the UI uses
R="32-126,0xA0-0xBB,0xD7,0x401,0x410-0x44F,0x451,0x2013,0x2014,0x2018,0x2019,0x201C,0x201D,0x2022,0x2026,0x2116,0x2190-0x2193,0x25B2,0x25B6,0x25BC,0x25C0,0x2713"
python3 tools/mkfont.py $F/Inter-Medium.ttf 12 font_small $O/font_small.h --ranges "$R" --tracking 0.2
python3 tools/mkfont.py $F/Inter-Regular.ttf 15 font_body $O/font_body.h --ranges "$R"
python3 tools/mkfont.py $F/Inter-SemiBold.ttf 15 font_bold $O/font_bold.h --ranges "$R"
python3 tools/mkfont.py $F/InterDisplay-Bold.ttf 24 font_head $O/font_head.h --ranges "$R"
python3 tools/mkfont.py $F/InterDisplay-Bold.ttf 30 font_title $O/font_title.h \
    --ranges "32-126,0x401,0x410-0x44F,0x451,0x2013,0x2014,0x2019,0x2026"
# composite only (gfx.c text_crisp): the 24 px display face at 16 px high, its widths
# kept: strokes and gaps of 2-3 pixels, which a composite line carries
python3 tools/mkfont.py $F/InterDisplay-Bold.ttf 24 font_cvbs $O/font_cvbs.h --ranges "$R" --yscale 0.67
