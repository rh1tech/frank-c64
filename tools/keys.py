#!/usr/bin/env python3
"""
keys.py - drive the board from the bench: keystrokes, console commands, frames

FRANK C64 - Commodore 64 emulator for RP2350
Copyright (c) 2024-2026 Mikhail Matveev <xtreme@rh1.tech>
SPDX-License-Identifier: GPL-2.0-or-later

The bench build's USB console takes "~C key TOKEN...~" (src/rp2350/main.c
cmd_key): a token is a key's name, tapped; +name holds it, -name releases
it, name*N taps it N times. This script sends such lines, runs other console
commands, waits, and grabs frames of the HDMI output through the capture
stick (ffmpeg, avfoundation, the "USB Video" device of frank-sdk's bench).

  tools/keys.py [--port /dev/cu.usbmodemXXXX] [--out DIR] ACTION...

  ACTION     a key token list in one argument: "f10" "down*3 enter"
  :CMD       a console command: ":stat" ":load /c64/pop.crt"
  wait:MS    a pause
  shot:NAME  a frame to DIR/NAME.png (the picture takes a moment to settle:
             a wait before it)

  tools/keys.py f10 wait:800 shot:files "down*4" wait:300 shot:files_down esc

With no --port, the first /dev/cu.usbmodem* that is not the debug probe.
"""
import argparse
import glob
import subprocess
import sys
import time

sys.path.insert(0, "/Volumes/1TB/Repositories/frank-sdk/mcp/.venv/lib/python3.14/site-packages")
import serial  # noqa: E402

PROBE = "/dev/cu.usbmodem2134102"


def find_port():
    ports = [p for p in glob.glob("/dev/cu.usbmodem*") if p != PROBE]
    if not ports:
        sys.exit("no console: is the bench build running?")
    return ports[0]


def shot(out, name):
    path = f"{out}/{name}.png"
    subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-f", "avfoundation", "-framerate", "30",
                    "-video_size", "640x480", "-i", "USB Video", "-frames:v", "1", "-update", "1", "-y", path],
                   check=False)
    print(path)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port")
    ap.add_argument("--out", default=".")
    ap.add_argument("actions", nargs="+")
    a = ap.parse_args()
    s = serial.Serial(a.port or find_port(), 115200, timeout=0.2)
    time.sleep(0.2)
    s.read(65536)
    for act in a.actions:
        if act.startswith("wait:"):
            time.sleep(int(act[5:]) / 1000.0)
        elif act.startswith("shot:"):
            shot(a.out, act[5:])
        elif act.startswith(":"):
            s.write(f"~C {act[1:]}~".encode())
            time.sleep(0.6)
            print(s.read(65536).decode(errors="replace"), end="")
        else:
            s.write(f"~C key {act}~".encode())
            time.sleep(0.3)
            r = s.read(65536).decode(errors="replace")
            if "queued" not in r:
                print(r, end="")
    s.close()


if __name__ == "__main__":
    main()
