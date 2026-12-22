#!/bin/bash
#
# release.sh - build the release images of frank-c64: ./release.sh [A.BB]
#
# Every stable frank-sdk board with a picture (M1 M2 PB NA NB FZ FN Z0 OP AF OL),
# each output it has (HDMI, plain DVI on the same image while the sound is
# not on HDMI; VGA on M1/M2/PB/OP, both back-ends on M2/PB/OP; composite on M2 and PB,
# the one-pin composite on PB),
# overclocked and not, USB as the keyboard/gamepad host; and the SID slave
# of the Next (SL, SB) at each clock the master is built at.
#
# Output: release/frank-c64_<board>_<output>_<MHz>[_lite]_A_BB.uf2
#         release/frank-c64-sid_<board>_<MHz>_A_BB.uf2
#   A  = major version, BB = minor version (zero-padded)
#
# Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
# SPDX-License-Identifier: GPL-2.0-or-later

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
CYAN='\033[0;36m'
NC='\033[0m'

VERSION_FILE="version.txt"

# Accept the version on the command line (./release.sh 1.07 or ./release.sh 1 07),
# else suggest the next minor
if [[ $# -ge 1 ]]; then
    INPUT_VERSION="$1"
    if [[ $# -ge 2 && ! "$1" == *"."* ]]; then
        INPUT_VERSION="$1.$2"
    fi
    if [[ "$INPUT_VERSION" == *"."* ]]; then
        MAJOR="${INPUT_VERSION%%.*}"
        MINOR="${INPUT_VERSION##*.}"
    else
        echo -e "${RED}Error: Invalid version format. Use MAJOR.MINOR (e.g., 1.07)${NC}"
        exit 1
    fi
else
    if [[ -f "$VERSION_FILE" ]]; then
        read -r LAST_MAJOR LAST_MINOR < "$VERSION_FILE"
    else
        LAST_MAJOR=1
        LAST_MINOR=0
    fi
    NEXT_MINOR=$((LAST_MINOR + 1))
    NEXT_MAJOR=$LAST_MAJOR
    if [[ $NEXT_MINOR -ge 100 ]]; then
        NEXT_MAJOR=$((NEXT_MAJOR + 1))
        NEXT_MINOR=0
    fi
    echo ""
    echo -e "${CYAN}┌─────────────────────────────────────────────────────────────────┐${NC}"
    echo -e "${CYAN}│                    frank-c64 Release Builder                    │${NC}"
    echo -e "${CYAN}└─────────────────────────────────────────────────────────────────┘${NC}"
    echo ""
    echo -e "Last version: ${YELLOW}${LAST_MAJOR}.$(printf '%02d' $LAST_MINOR)${NC}"
    echo ""
    DEFAULT_VERSION="${NEXT_MAJOR}.$(printf '%02d' $NEXT_MINOR)"
    read -p "Enter version [default: $DEFAULT_VERSION]: " INPUT_VERSION
    INPUT_VERSION=${INPUT_VERSION:-$DEFAULT_VERSION}
    if [[ "$INPUT_VERSION" == *"."* ]]; then
        MAJOR="${INPUT_VERSION%%.*}"
        MINOR="${INPUT_VERSION##*.}"
    else
        read -r MAJOR MINOR <<< "$INPUT_VERSION"
    fi
fi

MINOR=$((10#$MINOR))
MAJOR=$((10#$MAJOR))
if [[ $MAJOR -lt 1 ]]; then
    echo -e "${RED}Error: Major version must be >= 1${NC}"
    exit 1
fi
if [[ $MINOR -lt 0 || $MINOR -ge 100 ]]; then
    echo -e "${RED}Error: Minor version must be 0-99${NC}"
    exit 1
fi

VERSION="${MAJOR}_$(printf '%02d' $MINOR)"
VERSION_DOT="${MAJOR}.$(printf '%02d' $MINOR)"
echo ""
echo -e "${GREEN}Building release version: ${VERSION_DOT}${NC}"
if [[ "$(cat "$VERSION_FILE")" != "$MAJOR $MINOR" ]]; then
    echo "$MAJOR $MINOR" > "$VERSION_FILE"
fi

RELEASE_DIR="$SCRIPT_DIR/release"
mkdir -p "$RELEASE_DIR"

# Build configurations: "BOARD OUTPUT OVERCLOCK [BACKEND]". OVERCLOCK ON:
# 504 MHz; a number: that clock. Every image at 504 and 252 MHz, composite
# at 504 only; no 378 MHz images (378 is a setting in the menu). VGA: hstx
# (DispHSTX, GPIO12-19) and pio (any pins). No DVI images: the HDMI image is
# plain DVI while the sound is not on HDMI. The Next's slave (SL for rev A,
# SB for rev B) at every clock its master comes in.
CONFIGS=()
for oc in ON 252; do
    for b in M1 M2 PB NA NB FZ FN Z0 OP AF OL; do CONFIGS+=("$b hdmi $oc"); done
    CONFIGS+=("M2 vga $oc hstx" "M2 vga $oc pio" "PB vga $oc hstx" "PB vga $oc pio" "OP vga $oc hstx" "OP vga $oc pio" "M1 vga $oc pio")
    CONFIGS+=("SL sid $oc" "SB sid $oc")
done
CONFIGS+=("M2 composite ON" "PB cvbs ON")
# Line-based alternatives to the 504 MHz accurate HDMI images.
for b in M2 PB OP FZ FN OL AF; do CONFIGS+=("$b hdmi ON lite"); done

BUILD_COUNT=0
FAILED=0
TOTAL_BUILDS=${#CONFIGS[@]}

echo ""
echo -e "${YELLOW}Building $TOTAL_BUILDS firmware variants...${NC}"
echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"

for config in "${CONFIGS[@]}"; do
    read -r BOARD OUT OC BACKEND <<< "$config"
    BUILD_COUNT=$((BUILD_COUNT + 1))
    EXTRA=()
    ACC=""
    if [[ "$BACKEND" == lite ]]; then ACC=_lite; EXTRA=(-DC64_ACCURATE=OFF); BACKEND=""; fi
    [[ -n "$BACKEND" ]] && EXTRA=(-DFRANK_VGA_BACKEND="$BACKEND")
    VIDEO_OUT=$OUT
    if [[ "$OUT" == dvi ]]; then
        VIDEO_OUT=hdmi
        EXTRA=(-DFRANK_HDMI_BACKEND=murm)
    fi
    [[ "$OUT" == sid ]] && VIDEO_OUT=hdmi   # the slave has no picture; the option is ignored
    if [[ "$OUT" != sid && "$OC" == ON && -z "$ACC" ]]; then
        EXTRA+=(-DC64_ACCURATE=ON)
    fi
    echo ""
    echo -e "${CYAN}[$BUILD_COUNT/$TOTAL_BUILDS] $BOARD $OUT overclock=$OC $BACKEND${NC}"

    CLK=(-DC64_OVERCLOCK="$OC")
    [[ "$OC" =~ ^[0-9]+$ ]] && CLK=(-DC64_OVERCLOCK=OFF -DC64_MHZ="$OC")
    HID=(hid)
    [[ "$OUT" == sid ]] && HID=()
    if BUILD_OUTPUT=$(./build.sh "$BOARD" "${HID[@]}" -DFRANK_VIDEO_OUT="$VIDEO_OUT" "${CLK[@]}" "${EXTRA[@]}" 2>&1); then
        UF2=$(printf '%s\n' "$BUILD_OUTPUT" | sed -n 's/^\(build\/.*\.uf2\): text .*/\1/p' | tail -1)
        if [[ -z "$UF2" || ! -f "$UF2" ]]; then
            echo -e "  ${RED}✗ Build did not produce an identifiable UF2${NC}"
            printf '%s\n' "$BUILD_OUTPUT"
            FAILED=$((FAILED + 1))
            continue
        fi
        NAME=$(basename "$UF2" .uf2)
        if [[ "$OUT" == sid ]]; then
            OUTPUT_NAME="frank-c64-sid_${NAME/_frank-c64-sid_/_}_${VERSION}.uf2"
        else
            OUTPUT_NAME="frank-c64_${NAME/_frank-c64_/_}${ACC}_${VERSION}.uf2"
        fi
        cp "$UF2" "$RELEASE_DIR/$OUTPUT_NAME"
        echo -e "  ${GREEN}✓ Success${NC} → release/$OUTPUT_NAME"
    else
        echo -e "  ${RED}✗ Build failed${NC}"
        printf '%s\n' "$BUILD_OUTPUT"
        FAILED=$((FAILED + 1))
    fi
done

echo ""
echo "━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━"
if [[ $FAILED -eq 0 ]]; then
    echo -e "${GREEN}Release build complete! All $BUILD_COUNT builds successful.${NC}"
else
    echo -e "${YELLOW}Release build complete. ${GREEN}$((BUILD_COUNT - FAILED))${NC} successful, ${RED}$FAILED${NC} failed.${NC}"
fi
echo ""
echo "Release files in: $RELEASE_DIR/"
ls -la "$RELEASE_DIR"/frank-c64*_${VERSION}.uf2 2>/dev/null | awk '{print "  " $NF " (" $5 " bytes)"}'
echo ""
echo -e "Version: ${CYAN}${VERSION_DOT}${NC}"
[[ $FAILED -eq 0 ]] || exit 1
