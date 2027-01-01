#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Tests texts.py on made-up texts: no game, no disc."""

import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import texts  # noqa: E402


def block(entries: list[tuple[int, bytes]]) -> bytes:
    """A block of texts as a level's file has it."""
    head, strings = b"", b""
    for number, text in entries:
        head += struct.pack("<ihhhhHh", 16 * len(entries) + len(strings), number, -1, -1, -1, 0, 0)
        strings += text + b"\0"
    return struct.pack("<2i", len(entries), len(head + strings)) + head + strings


TEXTS = {1: b"OK", 2: b"\x12 Plant Bomb", 3: b"Use Right \x19 to look Left.", 4: b"Wave %d of %d", 5: b""}
RUBBISH = rb"B0\xC9H\x1Ee\x5CHcj\x87G\x88\x1E\x9FE"


class Texts(unittest.TestCase):
    def test_block(self):
        data = b"pad." + block([*TEXTS.items(), (1, b"second of its number")])
        self.assertEqual(texts.block(data, 4), TEXTS)

    def test_number_without_text(self):
        # Its offset is 0: the game points at the table's own head, which it has relocated.
        data = bytearray(block([(1, b"OK"), (2, b"gone")]))
        struct.pack_into("<i", data, 8 + 16, 0)
        want = texts.block(bytes(data), 0)
        self.assertEqual(want, {1: b"OK", 2: None})
        self.assertEqual(texts.check_found(["2 0 1 4f4b\n", "2 0 2 -\n"], lambda level: [want])[0], [])
        self.assertEqual(len(texts.check_found(["2 0 1 4f4b\n", "2 0 2 41\n"], lambda level: [want])[0]), 1)
        self.assertEqual(len(texts.check_calls({"a.c": "func_0045E038(2);"}, want)[0]), 1)

    def test_block_past_the_file(self):
        with self.assertRaises(ValueError):
            texts.block(block([(1, b"OK")])[:-1], 0)

    def test_found(self):
        lines = [f"2 0 {n} {t.hex()}\n" for n, t in TEXTS.items()]
        faults, counts = texts.check_found(lines, lambda level: [TEXTS])
        self.assertEqual((faults, counts), ([], {(2, 0): 5}))
        # One other, one missing, one too many.
        lines[0], lines[1] = "2 0 1 4b4f\n", "2 0 9 41\n"
        self.assertEqual(len(texts.check_found(lines, lambda level: [TEXTS])[0]), 3)

    def log(self, text: bytes, allowed=()):
        line = b"606\tmode=0\tlevel=2\tprogram=2\tout=0\t193,382|" + text + b"\tglyphs=4\n"
        return texts.check_log([line, line], texts.Known([TEXTS]), set(allowed))

    def test_log_right(self):
        for text in (b"OK", rb"\x12 Plant Bomb", b"look Left.", b"Wave 3 of 10", b"200", b"/", b""):
            self.assertEqual(self.log(text)[0], [], text)

    def test_log_rubbish(self):
        faults, count = self.log(RUBBISH)
        self.assertEqual((len(faults), count), (1, 1))
        self.assertIn("frame 606 level=2 at 193,382", faults[0])
        self.assertEqual(len(self.log(rb"\x03OK")[0]), 1)

    def test_log_letter_of_two_bytes(self):
        known = texts.Known([{1: b"Lookout!\x80\x01 Zombies are everywhere!"}])
        line = b"9\tmode=3\tlevel=5\t1,2|are everywhere!\\x80\\x01\tglyphs=1\n"
        self.assertEqual(texts.check_log([line], known, set())[0], [])

    def test_log_allowed(self):
        self.assertEqual(self.log(b"Zzyx", [b"Zzyx"])[0], [])
        self.assertEqual(len(self.log(b"Zzyx")[0]), 1)

    def test_calls(self):
        source = ("a = func_0045E038(1); func_0047B7F8(i, 0x10, 0x2); func_0047B7F8(0, 5, 0);\n"
                  "func_00496CB0(who, on ? 3 : 0x77); func_0045E038(f(9, 8)); func_0045E038(s32);\n")
        faults, numbers = texts.check_calls({"a.c": source}, TEXTS)
        self.assertEqual(numbers, {1, 2, 3, 0x77})
        self.assertEqual(len(faults), 1)
        self.assertIn("0x77", faults[0])


if __name__ == "__main__":
    unittest.main()
