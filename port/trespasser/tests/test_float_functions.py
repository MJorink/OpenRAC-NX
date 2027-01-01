# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Selection of Deadlocked functions for EE arithmetic, with synthetic instructions."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.disc import float_functions as floats  # noqa: E402


class FloatFunctions(unittest.TestCase):
    def test_signed_conversion_needs_the_original_float_bits(self):
        cvt_w_s = (0x11 << 26) | (16 << 21) | 36
        self.assertTrue(floats.computes((cvt_w_s,)))
        self.assertIn("\tcvt.w.s", floats.float_row("convert", (cvt_w_s,)))
        self.assertFalse(floats.computes(((0x11 << 26) | (20 << 21) | 32,)))  # cvt.s.w

    def test_comparison_without_arithmetic(self):
        c_lt_s = (0x11 << 26) | (16 << 21) | 52
        self.assertTrue(floats.computes((c_lt_s,)))
        self.assertEqual(floats.float_row("less", (c_lt_s,)), "less")
