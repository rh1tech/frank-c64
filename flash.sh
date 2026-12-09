#!/bin/bash
# frank-c64 — flash a board with nobody at it: ./flash.sh [BOARD] [image.uf2]
# ~BOOT~ over the board's USB CDC console, picotool load -v -x by serial, verify;
# SWD only when the console never answers. Boards and serials: ~/.config/frank/bench.yaml
# (frank-sdk/docs/bench.md). Without an entry there, picotool with the board in BOOTSEL.
#
# Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
# SPDX-License-Identifier: GPL-2.0-or-later
set -e
cd "$(dirname "$0")"
BOARD=$(echo "${1:-M2}" | tr a-z A-Z)
b=$(echo "$BOARD" | tr A-Z a-z)
IMG=${2:-$(ls -t build/$b*/${b}_frank-c64*.uf2 2>/dev/null | head -1)}
[ -f "$IMG" ] || { echo "no image: ./build.sh $BOARD" >&2; exit 1; }
SDK=${FRANK_SDK:-frank-sdk}
FRANK="$SDK/mcp/.venv/bin/frank"
if [ -x "$FRANK" ] && "$FRANK" status 2>/dev/null | grep -q "\"$BOARD\""; then
    exec "$FRANK" flash "$BOARD" "$IMG"
fi
echo "Flashing: $IMG"
picotool load -v -x -f "$IMG"
