#!/bin/bash
# Flash the FRANK Core 2 halves over SWD.
# Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
#
# SWD, not USB BOOTSEL, is the default here on purpose. BOOTSEL needs a
# button press whenever the firmware wedges — exactly when you are
# iterating fastest — and `picotool reboot -u` will not recover a target
# that has faulted into lockup. SWD does not care what the target is
# doing, and it gives you `pc` when something stops.
#
# The two probes are told apart by the chip they are attached to, not by
# a hardcoded serial: SYSINFO_PACKAGE_SEL reads 0 on the RP2350B master
# (QFN-80) and 1 on the RP2350A slave (QFN-60). That works with no
# firmware on the target and survives probes being swapped or replugged.
#
# Usage:
#   ./flash_c2.sh --both
#   ./flash_c2.sh master | slave
#   ./flash_c2.sh --probes            # just identify what is connected
#   ./flash_c2.sh master --reset-only

set -e

OPENOCD_DIR="${OPENOCD_DIR:-$HOME/.pico-sdk/openocd/0.12.0+dev}"
OPENOCD="$OPENOCD_DIR/openocd"
SCRIPTS="$OPENOCD_DIR/scripts"

MASTER_ELF="${MASTER_ELF:-$(ls -t build-c2-master/*frank-c64*.elf 2>/dev/null | head -1)}"
SLAVE_ELF="${SLAVE_ELF:-$(ls -t build-c2-slave/*frank-c64-slave*.elf 2>/dev/null | head -1)}"

if [ ! -x "$OPENOCD" ]; then
    echo "Error: openocd not found at $OPENOCD" >&2
    echo "       Set OPENOCD_DIR to a checkout containing openocd and scripts/." >&2
    exit 1
fi

# A stale openocd holding a dead USB handle makes *both* probes fail with
# "cannot read IDR", which looks exactly like a wiring fault. Say so
# rather than letting it be rediscovered.
if pgrep -x openocd >/dev/null 2>&1; then
    echo "Warning: an openocd is already running. It holds the probe and its" >&2
    echo "         gdb/telnet ports; if flashing fails with 'cannot read IDR'," >&2
    echo "         stop it first (pgrep -fl openocd)." >&2
fi

ocd() {
    local serial="$1"; shift
    "$OPENOCD" -s "$SCRIPTS" \
        -f interface/cmsis-dap.cfg \
        -c "adapter serial $serial" \
        -c "adapter speed 5000" \
        -f target/rp2350.cfg \
        -c "gdb_port disabled" -c "telnet_port disabled" -c "tcl_port disabled" \
        "$@" 2>&1
}

# Read PACKAGE_SEL (SYSINFO + 0x04) through each probe and map serial ->
# half. Reads with the core running: halt on this target is unreliable.
identify_probes() {
    MASTER_SERIAL=""
    SLAVE_SERIAL=""

    local serials
    serials=$(ioreg -p IOUSB -w0 -l 2>/dev/null \
              | awk '/USB Product Name/{p=$0} /USB Serial Number/{if (p ~ /CMSIS|Debug/) {gsub(/.*= "/,"",$0); gsub(/"/,"",$0); print}}')

    if [ -z "$serials" ]; then
        echo "Error: no CMSIS-DAP probes found." >&2
        exit 1
    fi

    for sn in $serials; do
        local out pkg
        out=$(ocd "$sn" -c "init" -c "mdw 0x40000004 1" -c "exit" || true)
        pkg=$(echo "$out" | grep -oE "0x40000004: [0-9a-f]+" | awk '{print $2}')
        case "$pkg" in
            00000000) MASTER_SERIAL="$sn"; echo "  $sn -> master (RP2350B, QFN-80)" ;;
            00000001) SLAVE_SERIAL="$sn";  echo "  $sn -> slave  (RP2350A, QFN-60)" ;;
            *)        echo "  $sn -> no target responding" ;;
        esac
    done
}

flash_half() {
    local what="$1" serial="$2" elf="$3"

    if [ -z "$serial" ]; then
        echo "Error: no probe is attached to the $what." >&2
        exit 1
    fi
    if [ "$RESET_ONLY" = "1" ]; then
        echo "Resetting $what..."
        ocd "$serial" -c "init" -c "reset run" -c "exit" >/dev/null
        echo "  done"
        return
    fi
    if [ -z "$elf" ] || [ ! -f "$elf" ]; then
        echo "Error: no $what ELF found. Run ./build_c2.sh first." >&2
        exit 1
    fi

    echo "Flashing $what: $elf"
    ocd "$serial" -c "init" -c "reset init" \
        -c "program \"$elf\" verify reset" -c "exit" \
        | grep -iE "Programming Finished|Verified OK|error|\*\*" || true
}

TARGET="${1:---both}"
RESET_ONLY=0
[ "${2:-}" = "--reset-only" ] && RESET_ONLY=1

echo "Identifying probes..."
identify_probes

case "$TARGET" in
    --probes)
        ;;
    --both)
        # Slave first: the master probes for it every five seconds and
        # re-runs its bring-up unprompted the moment it answers, so
        # flashing in this order means the pair is live as soon as the
        # master comes up. The reverse order works too — nothing depends
        # on the two agreeing about absolute time — it just costs one
        # reconnect cycle.
        flash_half "slave"  "$SLAVE_SERIAL"  "$SLAVE_ELF"
        flash_half "master" "$MASTER_SERIAL" "$MASTER_ELF"
        ;;
    master)
        flash_half "master" "$MASTER_SERIAL" "$MASTER_ELF"
        ;;
    slave)
        flash_half "slave" "$SLAVE_SERIAL" "$SLAVE_ELF"
        ;;
    *)
        echo "Usage: $0 [--both|master|slave|--probes] [--reset-only]" >&2
        exit 1
        ;;
esac
