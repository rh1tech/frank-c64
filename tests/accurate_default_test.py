#!/usr/bin/env python3
"""Check core selection using fresh firmware CMake configurations."""

import os
from pathlib import Path
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]


class AccurateDefaultTest(unittest.TestCase):
    def test_core_selection(self):
        cases = (
            ("M2", ("-DFRANK_VIDEO_OUT=vga",), "ON"),
            ("M2", ("-DFRANK_VIDEO_OUT=composite",), "ON"),
            ("M1", (), "ON"),
            ("Z0", ("-DFRANK_HDMI_BACKEND=murm",), "ON"),
            ("M2", ("-DC64_OVERCLOCK=OFF",), "OFF"),
            ("NA", ("-DFRANK_HDMI_BACKEND=murm", "-DC64_OVERCLOCK=OFF"), "ON"),
            ("M2", ("-DFRANK_VIDEO_OUT=vga", "-DC64_ACCURATE=OFF"), "OFF"),
        )
        env = os.environ.copy()
        env.setdefault("PICO_SDK_PATH", str(Path.home() / "pico" / "pico-sdk"))
        with tempfile.TemporaryDirectory(prefix="c64-accurate-test-") as tmp:
            for index, (board, options, expected) in enumerate(cases):
                with self.subTest(board=board, options=options):
                    build = Path(tmp) / str(index)
                    result = subprocess.run(
                        ["cmake", "-S", str(ROOT), "-B", str(build), "-G", "Ninja",
                         f"-DFRANK_BOARD={board}", *options],
                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                        text=True, env=env,
                    )
                    self.assertEqual(result.returncode, 0, result.stdout)
                    lines = (build / "CMakeCache.txt").read_text().splitlines()
                    actual = [line.partition("=")[2] for line in lines
                              if line.startswith("C64_ACCURATE:BOOL=")]
                    self.assertEqual(actual, [expected])


if __name__ == "__main__":
    unittest.main()
