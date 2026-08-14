#!/bin/bash
# Build both halves of the FRANK Core 2 firmware.
# Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
#
# The two halves MUST be built at the same CPU_SPEED. The receiving PIO
# program has to finish its three-instruction loop inside the
# transmitter's byte period, and each side derives that from its own
# system clock. Mismatched clocks give a link that works in one direction
# and drops bytes in the other — which presents as intermittent audio
# corruption, not as an obvious failure.
#
# This script exists to make the matched build the path of least
# resistance. The master also re-checks the slave's clock over the wire
# at HELLO and refuses to run on a mismatch, so a hand-built odd pair
# fails loudly rather than subtly.
#
# Usage:
#   ./build_c2.sh                 # 378 MHz, SID offloaded to the slave
#   CPU_SPEED=504 ./build_c2.sh
#   C2_LOCAL_SOUND=1 ./build_c2.sh   # control build: SID on the master
#   CLEAN=1 ./build_c2.sh

set -e

CPU_SPEED="${CPU_SPEED:-378}"
PSRAM_SPEED="${PSRAM_SPEED:-133}"
# Defaults to 1 — the SID offload does not work yet (HELLO and CONFIG
# complete, but no LINK_OP_FRAME exchange ever does, and enabling it
# leaves the master with a black screen). Build the offload explicitly
# with C2_LOCAL_SOUND=0 once that is fixed.
C2_LOCAL_SOUND="${C2_LOCAL_SOUND:-1}"
CLEAN="${CLEAN:-0}"

# Locate the Pico SDK. An exported PICO_SDK_PATH wins, but only if it
# actually contains an SDK — a stale export pointing at a moved directory
# is a common way to get a confusing CMake failure.
sdk_is_valid() { [ -n "${1:-}" ] && [ -f "$1/pico_sdk_init.cmake" ]; }
if ! sdk_is_valid "${PICO_SDK_PATH:-}"; then
    for candidate in "$HOME/pico/pico-sdk" "$HOME/pico-sdk" \
                     "$HOME/Documents/pico/pico-sdk" "/opt/pico-sdk"; do
        if sdk_is_valid "$candidate"; then
            export PICO_SDK_PATH="$candidate"
            break
        fi
    done
fi
if ! sdk_is_valid "${PICO_SDK_PATH:-}"; then
    echo "Error: could not find the Pico SDK. Set PICO_SDK_PATH to a checkout" >&2
    echo "       containing pico_sdk_init.cmake." >&2
    exit 1
fi
echo "Pico SDK:  $PICO_SDK_PATH"
echo "CPU speed: ${CPU_SPEED} MHz (both halves)"
if [ "$C2_LOCAL_SOUND" = "1" ]; then
    echo "Sound:     LOCAL — SID stays on the master (control build)"
else
    echo "Sound:     offloaded to the slave"
fi

if [ "$CLEAN" = "1" ]; then
    rm -rf build-c2-master build-c2-slave
fi

echo
echo "=== master (RP2350B, U3) ==="
cmake -S . -B build-c2-master -G Ninja \
      -DBOARD_VARIANT=C2 \
      -DCPU_SPEED="$CPU_SPEED" \
      -DPSRAM_SPEED="$PSRAM_SPEED" \
      -DC2_LOCAL_SOUND="$C2_LOCAL_SOUND"
cmake --build build-c2-master -j"$(sysctl -n hw.ncpu 2>/dev/null || nproc)"

echo
echo "=== slave (RP2350A, U6) ==="
cmake -S slave -B build-c2-slave -G Ninja \
      -DCPU_SPEED="$CPU_SPEED"
cmake --build build-c2-slave -j"$(sysctl -n hw.ncpu 2>/dev/null || nproc)"

echo
echo "Built:"
# The master's UF2 goes to bin/Release — pico_add_extra_outputs derives
# the path from ARCHIVE_OUTPUT_DIRECTORY, which release.sh depends on.
# The slave has its own project and keeps its UF2 in its build tree.
ls -1 bin/Release/c2m-*.uf2 build-c2-master/*.elf build-c2-slave/*.uf2 2>/dev/null || true
echo
echo "Flash both halves with:  ./flash_c2.sh --both"
