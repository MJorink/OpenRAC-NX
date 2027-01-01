# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Small invented programs for the Deadlocked copy audit. No game files."""

import io
import sys
import unittest
from contextlib import redirect_stdout
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import copies  # noqa: E402


class Memory(dict):
    def words(self, at, size):
        return self.get(at, ())[:size // 4]


def jal(addr):
    return (3 << 26) | (addr >> 2)


def form(addr):
    return (0x3C020000 | ((addr + 32768) >> 16), 0x24420000 | (addr & 65535))


class Copies(unittest.TestCase):
    def setup_program(self, first, second):
        self.home = (1, 0x400000)
        self.key = (2, 0x500000)
        self.caller = "func_L01_00400000"
        images = {1: Memory({self.home[1]: first}), 2: Memory({self.key[1]: second})}
        names = {self.home: self.caller, self.key: self.caller}
        places = {self.caller: {1: [self.home[1]], 2: [self.key[1]]}}
        sizes = {p: 4 * len(first) for p in names}
        facts = copies.scan(images, sizes, names)
        self.audit = copies.Audit(images, sizes, facts, names, places, dict(names))

    def check(self, body, labels=None):
        out = io.StringIO()
        with redirect_stdout(out):
            self.audit.check(self.caller, self.home, self.key, body, labels or {}, set())
        return out.getvalue()

    def test_count_and_frame_change_families(self):
        # B018 shape. The named count getter belongs to the other word in
        # the second program. Both calls still exist, so a set check fails.
        a, b = 0x411110, 0x422220
        frame, count = 0x533330, 0x544440
        self.setup_program((jal(a), 0, jal(b), 0), (jal(frame), 0, jal(count), 0))
        getter = "func_L00_00600000"
        self.audit.shared[1, b] = getter
        wrong = (2, 0x500000, 16, frame)
        right = (1, 0x400000, 16, b)
        for expr in [wrong, right]:
            text = self.check([("call_in_copy", expr), ("raw", frame), ("raw", count)], {expr: [getter]})
            if expr == wrong:
                self.assertIn("slot\t", text)
                self.assertIn("\t2\t00544440\t00533330\t", text)
            else:
                self.assertEqual(text, "")

    def test_split_callback_can_match_another_argument(self):
        self.setup_program(form(0x412000) + form(0x412020), form(0x51F000) + form(0x51F020))
        text = ("openrac_folded_address((const uint32_t[]){0x02412020u, 0x0351F000u}, 2, "
                "OPENRAC_LCODE(1, 0x00400000u), 16u, 0, "
                "openrac_code_in_copy(1, 0x00400000u, 16u, openrac_self_, 0x00412020u))")
        body = list(copies.expressions(text))
        self.assertEqual(len(body), 1)
        self.assertIn("callback\t", self.check(body))
        self.assertEqual(self.check([body[0][1][-1]]), "")

    def test_a_global_moving_two_ways(self):
        self.setup_program(form(0x230000) * 2, form(0x24F000) + form(0x260000))
        body = list(copies.expressions("OPENRAC_LDATA(1, 0x00230000u)"))
        self.assertIn("\t3\t00260000\t0024F000\t", self.check(body))

    def test_helper_still_calls_the_original_function(self):
        self.setup_program((jal(0x401000), 0), (jal(0x503000), 0))
        first = "func_L01_00401000"
        self.audit.places[first] = {1: [0x401000], 2: [0x501000]}
        self.assertIn("direct\t", self.check([("direct", first)]))
        self.assertEqual(self.check([("call_in_copy", (1, 0x400000, 8, 0x401000))]), "")

    def test_a_data_reference_can_be_a_callback(self):
        self.setup_program(form(0x401000), form(0x503000))
        self.audit.names[2, 0x503000] = "func_L02_00503000"
        self.assertEqual(self.check([("data", (1, 0x401000))]), "")

    def test_derived_field_does_not_mask_a_direct_pair(self):
        field = 0x8C430010  # lw v1,16(v0)
        self.setup_program(form(0x230000) + (field,) + form(0x230010),
                           form(0x240000) + (field,) + form(0x250010))
        self.assertEqual(self.audit.resolve("data", (1, 0x230010), *self.key), 0x250010)
        self.assertEqual(self.audit.resolve("data_in_copy", (1, 0x400000, 20, 0x230014), *self.key), 0x250014)

    def test_switch_is_relative_to_its_own_copy(self):
        self.setup_program(form(0x230000) + (0x00400008, 0), form(0x240000) + (0x00400008, 0))
        self.audit.images[1][0x230000] = (0x400000,)
        self.audit.images[1][0x230004] = (0x400004,)
        self.audit.images[2][0x240000] = (0x500000,)
        self.audit.images[2][0x240004] = (0x500004,)
        self.assertEqual(self.check([]), "")
        self.audit.images[2][0x240004] = (0x500000,)
        self.assertIn("switch\t", self.check([]))

    def test_jal_and_tail_jump_have_different_roles(self):
        target = 0x400008
        code = (jal(target) - (1 << 26), 0, jal(target), 0)
        self.assertEqual(copies.decode(0x500000, code)[0], {0: target, 2: target})
        self.assertEqual(copies.first_jal(code, target), 2)

    def test_zero_size_falls_back_to_nearest_in_loaded_program(self):
        self.assertEqual(copies.nearest(2, 0x500000, [0x2500000, 0x3510000, 0x3502000]), 0x502000)


if __name__ == "__main__":
    unittest.main()
