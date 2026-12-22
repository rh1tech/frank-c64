#!/bin/bash
# frank-c64 — build for one board: ./build.sh [BOARD] [hid] [cmake options...]
#   BOARD: M1 M2 PB NA NB FZ FN Z0 OP TW AF OL (the emulator), SL SB (the Next's SID slave);
#          default M2
#   default: the bench build, the USB CDC console on the native USB (~BOOT~,
#            ~C help~; no USB input where the native port is the only host)
#   hid:     the release build, USB is the keyboard/gamepad host
#   e.g. ./build.sh M2 hid -DFRANK_VIDEO_OUT=vga
#        ./build.sh M2 -DC64_ACCURATE=ON
#        ./build.sh NA hid && ./build.sh SL           (both halves of the Next, one clock)
#        ./build.sh M2 -DC64_OVERCLOCK=OFF            (378 MHz)
# Output: build/<board>[-hid][-<option=value>...]/<board>_frank-c64_<output>_<MHz>.uf2
# FRANK_SDK=<dir> builds against another frank-sdk checkout than ./frank-sdk.
# CLEAN=1 starts the build directory over.
#
# Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail
cd "$(dirname "$0")"
# The shell may export a stale PICO_SDK_PATH; use it only if it exists.
[ -d "${PICO_SDK_PATH:-}" ] || PICO_SDK_PATH="$HOME/pico/pico-sdk"
export PICO_SDK_PATH
BOARD=M2
case "${1:-}" in [A-Za-z][A-Za-z0-9]) BOARD=$(echo "$1" | tr a-z A-Z); shift ;; esac
[ "$BOARD" = PC ] && BOARD=OP   # Olimex PICO-PC: frank-sdk's OP
HID=0
if [ "${1:-}" = hid ]; then HID=1; shift; fi
b=$(echo "$BOARD" | tr A-Z a-z)
# a directory per variant: the board, hid, and the values of the options given
DIR=build/$b
[ $HID = 1 ] && DIR=$DIR-hid
for a in "$@"; do
    case "$a" in -D*=*) n=${a#-D}; n=${n%%=*}; n=${n#C64_}; n=${n#FRANK_}; v=${a#*=}
        DIR=$DIR-$(echo "$n=$v" | tr A-Z a-z | tr -c 'a-z0-9=\n' _) ;; esac
done
CONSOLE=()
# the slave has no USB input to lose: its console stays the board's default
case "$BOARD" in SL|SB) ;; *) [ $HID = 0 ] && CONSOLE=(-DFRANK_CONSOLE=usb) ;; esac
mkdir -p build
[ -n "${CLEAN:-}" ] && rm -rf "$DIR"
[ -f $DIR/build.ninja ] || \
    cmake -S . -B $DIR -G Ninja -DCMAKE_BUILD_TYPE=Release -DFRANK_BOARD=$BOARD \
        ${FRANK_SDK:+-DFRANK_SDK=$FRANK_SDK} ${CONSOLE[@]+"${CONSOLE[@]}"} "$@" > $DIR.cmake.log 2>&1 || \
    { cat $DIR.cmake.log; exit 1; }
if ! cmake --build $DIR > $DIR/build.log 2>&1; then
    grep -E "error|FAILED|overflow|undefined" $DIR/build.log | grep -v "^/opt\|^/Applications" | head -30
    echo "build failed: $DIR/build.log" >&2; exit 1
fi
grep -E "RAM:|SCRATCH|FLASH:" $DIR/build.log | tail -4 || true
# the image this configuration links (build.ninja names it; an older
# configuration's image may still be in the directory)
elf=$DIR/$(grep -o "${b}_frank-c64[a-z0-9_-]*\.elf" $DIR/build.ninja | head -1)
test -f "$elf"
arm-none-eabi-size "$elf" | tail -1 | \
    awk -v e="${elf%.elf}.uf2" '{printf "%s: text %d  data %d  bss %d\n", e, $1, $2, $3}'
