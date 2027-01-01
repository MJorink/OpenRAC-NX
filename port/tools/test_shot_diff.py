# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Checks the shot measurements with python -m unittest port.tools.test_shot_diff."""

import tempfile
import unittest
from pathlib import Path

from PIL import Image

from port.tools import shot_diff


class ShotBrightness(unittest.TestCase):
    def test_tick_then_between_in_numeric_order(self):
        paths = [Path(name) for name in (
            "f9_enhanced.png", "f9_b2_enhanced.png", "f9_b10_enhanced.png", "f10.png", "f10_b1.png"
        )]
        self.assertEqual(sorted(reversed(paths), key=shot_diff.shot_order), paths)

    def test_mean_excludes_alpha_and_pixels_outside_the_box(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "f1.png"
            image = Image.new("RGBA", (4, 3), "white")
            image.putpixel((1, 1), (90, 0, 0, 0))
            image.putpixel((2, 1), (0, 60, 30, 255))
            image.save(path)
            self.assertEqual(shot_diff.brightness(path, (1, 1, 3, 2)), (90 + 60 + 30) / 6)

    def test_empty_or_clipped_rectangle_is_rejected(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "f1.png"
            Image.new("RGB", (2, 2)).save(path)
            for box in ((0, 0, 0, 1), (-1, 0, 1, 1), (0, 0, 3, 2)):
                with self.assertRaises(ValueError):
                    shot_diff.brightness(path, box)
