#!/usr/bin/env python3
"""Upload a file to SD through the bench console; requires pyserial.

python3 tools/upload.py --port /dev/cu.usbmodemXXXX LOCAL_FILE /c64/FILE.d64
The board refuses existing destinations and verifies CRC32 by reading SD back.
SPDX-License-Identifier: GPL-2.0-or-later
"""
import argparse
import time
import zlib

import serial


def wait_line(port, prefix, timeout=15):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        line = port.readline().decode("utf-8", "replace").strip()
        if line.startswith("UPLOAD ERROR"):
            raise RuntimeError(line)
        if line.startswith(prefix):
            return line
    raise TimeoutError(f"waiting for {prefix}")


def upload(port, source, destination):
    if (not destination.startswith("/") or len(destination) >= 192
            or any(ord(c) < 32 or ord(c) >= 127 or c == "~" for c in destination)):
        raise ValueError("destination must be an absolute ASCII SD path without ~ or control characters")
    with open(source, "rb") as stream:
        size = 0
        crc = 0
        while block := stream.read(65536):
            size += len(block)
            crc = zlib.crc32(block, crc)
        if size > 16 * 1024 * 1024:
            raise ValueError("maximum upload size is 16 MiB")
        stream.seek(0)
        port.reset_input_buffer()
        port.write(f"~C upload {size} {crc:08x} {destination}~".encode("ascii"))
        ready = wait_line(port, "UPLOAD READY ")
        block_size = int(ready.split()[-1])
        if block_size != 512:
            raise ValueError(f"unexpected block size: {block_size}")
        offset = 0
        while offset < size:
            block = stream.read(min(block_size, size - offset))
            if not block:
                raise ValueError("source changed during upload")
            port.write(block)
            offset += len(block)
            ack = wait_line(port, "UPLOAD ACK ")
            if ack != f"UPLOAD ACK {offset}":
                raise ValueError(f"unexpected acknowledgement: {ack}")
        done = wait_line(port, "UPLOAD DONE ")
        if done != f"UPLOAD DONE {size} {crc:08x}":
            raise ValueError(f"unexpected verification: {done}")
        print(f"Uploaded and verified {size} bytes, CRC32 {crc:08x}: {destination}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True, help="board USB CDC console, not the debug probe")
    parser.add_argument("source")
    parser.add_argument("destination")
    args = parser.parse_args()
    try:
        with serial.Serial(args.port, 115200, timeout=0.2, write_timeout=5) as port:
            port.dtr = True
            upload(port, args.source, args.destination)
    except (OSError, RuntimeError, ValueError, TimeoutError, serial.SerialException) as error:
        parser.exit(1, f"Upload failed: {error}\n")


if __name__ == "__main__":
    main()
