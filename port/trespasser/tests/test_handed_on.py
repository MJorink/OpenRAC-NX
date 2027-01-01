# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Tests for handed_on.py: arguments a short call hands on although the code has written their register."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.checks import handed_on  # noqa: E402

BASE = 0x00100000
CALLEE = 0x00200000
JAL = 0x0C000000 | CALLEE >> 2
NOP, RETURN = 0, 0x03E00008
LOAD_A1 = 0x8E050250     # lw $a1, 0x250($s0)
MOVE_A0 = 0x0200202D     # daddu $a0, $s0, $zero
SKIP = 0x10800002        # beqz $a0, +2


def found(words, reads=(2, 0), every=False):
    report = {"arguments_handed_on": {"func_A": ["func_B i1"]}, "c_argument_reads": {"func_B": list(reads)}}
    return handed_on.findings(report, lambda name: (BASE, words), lambda caller, callee: [CALLEE], every)


class HandedOn(unittest.TestCase):
    def test_a_register_written_before_the_call_is_not_the_callers(self):
        # Deadlocked's func_L00_0071BA48: the count is loaded in the call's delay slot, or before it.
        for words in ([LOAD_A1, JAL, MOVE_A0, RETURN, NOP], [MOVE_A0, JAL, LOAD_A1, RETURN, NOP]):
            (d,) = found(words)
            self.assertEqual((d["register"], d["calls"]), ("$a1", 1))
            self.assertTrue(d["by"][0].endswith(":8E050250"))

    def test_a_register_left_alone_on_some_way_is(self):
        self.assertEqual(found([MOVE_A0, JAL, NOP, RETURN, NOP]), [])
        self.assertEqual(found([SKIP, NOP, LOAD_A1, JAL, NOP, RETURN, NOP]), [])
        # One of two calls hands it on, and the C's report does not say which: not listed.
        self.assertEqual(found([JAL, NOP, LOAD_A1, JAL, NOP, RETURN, NOP]), [])

    def test_a_call_may_leave_anything_there(self):
        other = 0x0C000000 | 0x00300000 >> 2
        self.assertEqual(found([other, NOP, JAL, NOP, RETURN, NOP])[0]["by"], ["call"])

    def test_a_register_the_callee_does_not_read_is_left_out(self):
        words = [LOAD_A1, JAL, MOVE_A0, RETURN, NOP]
        self.assertEqual(found(words, reads=(1, 0)), [])
        self.assertEqual(len(found(words, reads=(1, 0), every=True)), 1)


if __name__ == "__main__":
    unittest.main()
