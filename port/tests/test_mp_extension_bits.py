#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Check that no two extensions of the online protocol share a bit, in any game.

    python3 port/tests/test_mp_extension_bits.py
"""
from __future__ import annotations

from pathlib import Path
import re
import unittest

GAMES = Path(__file__).resolve().parents[1] / "game"
PROTOCOL = GAMES / "rac3-pal/docs/MP_PROTOCOL.md"
ROW = re.compile(r"^\| HELLO u32 \| (\d+) \| (EXT_\w+) \|", re.M)
DEFINE = re.compile(r"^#define (EXT_\w+) (0x[0-9A-Fa-f]+|\d+)u?\b", re.M)


def defines() -> list[tuple[str, int, str]]:
    """Return the name, the bit and the file of every extension the games define."""
    return [(name, int(value, 0), str(source.relative_to(GAMES)))
            for source in sorted(GAMES.rglob("*.[ch]"))
            for name, value in DEFINE.findall(source.read_text(errors="replace"))]


class ExtensionBits(unittest.TestCase):
    def setUp(self):
        self.rows = [(name, int(value)) for value, name in ROW.findall(PROTOCOL.read_text())]

    def test_every_row_has_a_bit_of_its_own(self):
        self.assertTrue(self.rows)
        self.assertEqual([name for name, bit in self.rows if bit.bit_count() != 1], [])
        self.assertEqual(len({name for name, _ in self.rows}), len(self.rows))
        self.assertEqual(len({bit for _, bit in self.rows}), len(self.rows))

    def test_the_games_use_the_bits_of_the_table(self):
        table = dict(self.rows)
        self.assertTrue(defines())
        self.assertEqual([entry for entry in defines() if table.get(entry[0]) != entry[1]], [])


if __name__ == "__main__":
    unittest.main()
