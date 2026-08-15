#!/bin/bash
#
# vice_ref.sh - render reference screenshots with VICE
#
# FRANK C64 - Commodore 64 Emulator for RP2350
# Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Accurate mode is only worth what it can be checked against. VICE's
# x64sc is cycle-exact and uses reSID, so it is the reference this
# emulator's output gets compared to - "looks about right" is not a test.
#
# Deterministic by construction: -limitcycles makes the run a fixed
# number of emulated cycles rather than a wall-clock duration, so the
# same command always produces the same frame. -warp makes that take
# seconds instead of minutes.
#
# Usage:
#   tools/vice_ref.sh <image.d64|.crt> [cycles] [out.png]
#
# Cycles are C64 cycles at 985248 Hz, so 200000000 is about 200 emulated
# seconds - normally enough to get through a loader and into a crack
# intro. Raise it to get further in.
#
# Note VICE cannot be driven past a menu headlessly: it has no way to
# inject keys from the command line. Anything behind a "press fire" or a
# trainer screen has to be reached by hand.

set -euo pipefail

IMAGE="${1:?usage: vice_ref.sh <image> [cycles] [out.png]}"
CYCLES="${2:-200000000}"
OUT="${3:-$(basename "${IMAGE%.*}").png}"

command -v x64sc >/dev/null || {
    echo "x64sc not found. brew install vice" >&2
    exit 1
}

# VICE on Homebrew has been shipping with unresolved dylib references
# (flac, glew, at-spi2-core have all been missing at different times).
# It fails at dyld with a message that says nothing about VICE, so check
# it can start before blaming the image.
if ! x64sc -help >/dev/null 2>&1; then
    MISSING=$(x64sc -help 2>&1 | sed -n 's|.*/opt/\([^/]*\)/lib.*|\1|p' | head -1)
    echo "x64sc will not start; missing dependency: ${MISSING:-unknown}" >&2
    echo "try: brew install ${MISSING:-...}" >&2
    exit 1
fi

OUT_ABS="$(cd "$(dirname "$OUT")" && pwd)/$(basename "$OUT")"

# -VICIIfilter 0 turns off VICE's CRT emulation. Leaving it on would
# compare this emulator's raw pixels against a blurred, scanlined
# version of the right answer.
x64sc -warp \
      -VICIIfilter 0 \
      -limitcycles "$CYCLES" \
      -autostart "$IMAGE" \
      -exitscreenshot "$OUT_ABS" \
      >/dev/null 2>&1 || true

if [ -s "$OUT_ABS" ]; then
    echo "$OUT_ABS"
else
    echo "no screenshot produced - check the image path" >&2
    exit 1
fi
