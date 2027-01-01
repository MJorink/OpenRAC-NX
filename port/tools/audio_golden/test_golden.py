# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Tests of golden.py, on dumps made here: python3 -m unittest discover -s port/tools/audio_golden"""
import array
import contextlib
import io
import sys
import tempfile
import unittest
import wave
from pathlib import Path

import golden


def write_dump(path: Path, samples: list[int]) -> None:
    """A stereo 48 kHz WAV of SAMPLES, as OPENRAC_AUDIO_DUMP writes one."""
    path.parent.mkdir(parents=True, exist_ok=True)
    data = array.array("h", samples)
    if sys.byteorder == "big":
        data.byteswap()
    with wave.open(str(path), "wb") as dump:
        dump.setnchannels(2)
        dump.setsampwidth(2)
        dump.setframerate(48000)
        dump.writeframes(data.tobytes())


def run_quiet(*argv: str) -> int:
    """golden.py's exit code for ARGV, its output dropped."""
    with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
        return golden.main(list(argv))


class Golden(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.run = self.root / "run"
        self.file = self.root / "golden.tsv"
        write_dump(self.run / "01" / "mix.wav", [16384, -16384] * 24000)
        write_dump(self.run / "02" / "mix.wav", [0, 0] * 48000)

    def test_a_dump_is_measured(self):
        _, seconds, peak, rms = golden.measure(self.run / "01" / "mix.wav")
        # A square wave of half of full scale: peak and RMS are 20 * log10(1/2).
        self.assertAlmostEqual(seconds, 0.5)
        self.assertAlmostEqual(peak, -6.02, places=2)
        self.assertAlmostEqual(rms, -6.02, places=2)
        self.assertEqual(golden.measure(self.run / "02" / "mix.wav")[2], -144.0)

    def test_the_same_run_passes(self):
        self.assertEqual(run_quiet("save", str(self.run), str(self.file)), 0)
        self.assertEqual(run_quiet("check", str(self.run), str(self.file)), 0)

    def test_one_sample_changed_fails(self):
        run_quiet("save", str(self.run), str(self.file))
        write_dump(self.run / "01" / "mix.wav", [16384, -16384] * 23999 + [16384, -16383])
        self.assertEqual(run_quiet("check", str(self.run), str(self.file)), 1)

    def test_a_missing_level_fails(self):
        run_quiet("save", str(self.run), str(self.file))
        (self.run / "02" / "mix.wav").unlink()
        self.assertEqual(run_quiet("check", str(self.run), str(self.file)), 1)

    def test_a_run_without_dumps_is_said(self):
        self.assertEqual(run_quiet("save", str(self.root / "none"), str(self.file)), 2)


if __name__ == "__main__":
    unittest.main()
