#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""The rooms past 8 players on NTSC-U (release_wide.py, rac3_wide_pairs.py)."""
from __future__ import annotations

import json
import re
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.match import rac3_wide_pairs as wide_pairs  # noqa: E402
from translator.match import release_wide  # noqa: E402

GAME = Path(__file__).resolve().parents[2] / "game"
PAL, NTSC = GAME / "rac3-pal", GAME / "rac3-ntsc"
OWN_MAPS = {54: 44, 55: 45}


class Carried(unittest.TestCase):
    """The committed tables, which need neither a disc nor the decompilation."""

    @classmethod
    def setUpClass(cls):
        cls.pal = json.loads((PAL / "mp/wide.json").read_text(encoding="utf-8"))
        cls.ntsc = json.loads((NTSC / "mp/wide.json").read_text(encoding="utf-8"))
        cls.pairs = json.loads((NTSC / "release/wide_pairs.json").read_text(encoding="utf-8"))
        cls.own = json.loads((NTSC / "release/release.json").read_text(encoding="utf-8"))["wide"]["sites"]

    def test_every_program_has_pals_edits(self):
        self.assertEqual(self.ntsc["tables"], self.pal["tables"])
        self.assertEqual(set(self.ntsc["sites"]), {"core", *(str(n) for n in range(39, 56))})
        for program, rows in self.ntsc["sites"].items():
            with self.subTest(program=program):
                pal = self.pal["sites"][str(OWN_MAPS[int(program)]) if program in ("54", "55") else program]
                self.assertEqual(sorted(rows.values()), sorted(pal.values()))
                self.assertTrue(all(re.fullmatch(r"[0-9A-F]{7}[048C]", at) for at in rows))

    def test_every_table_is_somewhere_in_every_program(self):
        for program, tables in self.ntsc["programs"].items():
            self.assertEqual([name for name, at in tables.items() if int(at, 16) < 0x00200000], [], program)
        places = [row.split()[1] for row in self.ntsc["storage"].values() if row.startswith("at ")]
        self.assertNotIn("00000000", places)

    def test_the_storage_is_the_host_cs(self):
        header = (NTSC / "host/rac3_addresses.h").read_text(encoding="utf-8")
        storage = release_wide.checker(PAL).storage(release_wide.host_addresses(header), OWN_MAPS)
        self.assertEqual({k: self.ntsc[k] for k in storage}, storage)

    def test_every_function_is_proven(self):
        self.assertEqual(sum(self.pairs["sites"].values()), sum(map(len, self.ntsc["sites"].values())))
        for name, pair in self.pairs["functions"].items():
            self.assertTrue(pair["code"] == "the same" or "sites" in pair or name in self.own, name)


class Runs(unittest.TestCase):
    def test_a_site_is_placed_by_the_code_around_it(self):
        # 20 instructions, of which NTSC-U has two more first; a register differs in the last.
        pal = [0x24420000 + (i << 16) + i for i in range(20)]
        us = [0x03E00008, 0x0000000C, *pal[:19], 0x24630000 + pal[19]]
        self.assertEqual(wide_pairs.runs(pal, pal), [(0, 0, 20)])
        self.assertEqual(wide_pairs.runs(pal, us), [(0, 2, 19)])
        # A short run places nothing.
        self.assertEqual(wide_pairs.runs(pal[:wide_pairs.RUN - 1], us), [])

    def test_the_tables_must_be_the_same_on_both(self):
        class Side:
            def __init__(self, base):
                self.base = base

            def formed(self, code):
                return {0: self.base}
        pal_tables, us_tables = [(0x1000, 0x1020, "A"), (0x2000, 0x2020, "B")], [(0x1180, 0x11A0, "A"), (0x2180, 0x21A0, "B")]
        for formed, wrong in ((0x1184, 0), (0x2184, 1), (0x1188, 1), (0x3000, 1), (0x1004, 0)):
            errors: list[str] = []
            wide_pairs.prove("f", Side(0x1004), Side(formed), [0], [0], [(0, 0, 1)], pal_tables, us_tables, errors)
            self.assertEqual(len(errors), wrong, hex(formed))


class Carry(unittest.TestCase):
    """carry() on a small decompilation: an executable's function, and one of map 44 with a split-screen build."""

    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        (self.root / "primary/mp").mkdir(parents=True)
        for path in ("mp/wide.py", "host/mp_wide.c"):
            to = self.root / "primary" / path
            to.parent.mkdir(exist_ok=True)
            to.write_text((PAL / path).read_text(encoding="utf-8"), encoding="utf-8")
        self.wide = {"tables": ["T"], "sites": {"core": {"00100004": "bound"}, "44": {"00300008": "ea T"}}}
        config = self.root / "source/config"
        (config / "levels").mkdir(parents=True)
        (config / "us/levels").mkdir(parents=True)
        row = "{}\tshared\t16\t0\tC\t0\t{}\n"
        (config / "levels/functions.tsv").write_text(row.format("func_L44_00300000", "44:00300000"))
        (config / "us/levels/functions.tsv").write_text(row.format("func_L44_00310000", "44:00310000,54:00320000"))
        (config / "inventory.tsv").write_text("mp_core\t.text\t00100000\t16\tfunction\n")
        (config / "us/inventory.tsv").write_text("mp_core\t.text\t00100100\t16\tfunction\n")
        self.mp = SimpleNamespace(functions={"func_00100000": "func_00100100"}, levels={44: {0x00300000: 0x00310000}},
                                  us_places={(44, 0x00300000): {44: 0x00310000, 54: 0x00320000}},
                                  function={"func_00100000": "func_00100100"}.get)
        self.pairs = {"functions": {"func_00100000": {"code": "the same"}, "func_L44_00300000": {"code": "the same"}}}
        self.c = "func_00100000\tea T\tD_00200000[i]\nfunc_00100000\tbound\tfunc_00100000(8)\n"

    def carry(self, hand=None):
        (self.root / "primary/mp/wide.json").write_text(json.dumps(self.wide))
        (self.root / "primary/mp/wide_c.tsv").write_text(self.c)
        return release_wide.carry(self.root / "source", self.root / "primary", self.mp, OWN_MAPS, hand or {}, self.pairs,
                                  {"D_00200000": "D_00200180"}, (NTSC / "host/rac3_addresses.h").read_text(encoding="utf-8"))

    def test_sites_go_to_every_program_of_ntsc(self):
        wide, text, left = self.carry()
        self.assertEqual(left, [])
        self.assertEqual(wide["sites"], {"core": {"00100104": "bound"}, "44": {"00310008": "ea T"}, "54": {"00320008": "ea T"}})
        self.assertEqual([line for line in text.splitlines() if not line.startswith("#")],
                         ["func_00100100\tea T\tD_00200180[i]", "func_00100100\tbound\tfunc_00100100(8)"])

    def test_code_of_its_own_moves_its_sites(self):
        self.pairs["functions"]["func_00100000"] = {"code": "own", "sites": {"+0x4": "+0xC"}}
        self.assertEqual(self.carry()[0]["sites"]["core"], {"0010010C": "bound"})
        hand = {"sites": {"func_00100000": {"why": "", "sites": {"+0x0": "ea T", "+0x8": "bound"}}},
                "c": {"func_00100000": {"why": "", "rows": [["bound", "n < 8"]]}}}
        wide, text, left = self.carry(hand)
        self.assertEqual((wide["sites"]["core"], left), ({"00100100": "ea T", "00100108": "bound"}, []))
        self.assertTrue(text.endswith("func_00100100\tbound\tn < 8\n"))
        self.assertEqual(text.count("func_00100100"), 1)

    def test_nothing_is_carried_on_a_guess(self):
        self.pairs["functions"]["func_00100000"] = {"code": "own", "sites": {}}
        self.assertEqual(len(self.carry()[2]), 1)
        del self.pairs["functions"]["func_00100000"]
        self.assertTrue(any("not in release/wide_pairs.json" in line for line in self.carry()[2]))
        self.c = "func_00100900\tbound\tn < 8\n"
        self.assertTrue(any("no NTSC-U twin" in line for line in self.carry()[2]))


if __name__ == "__main__":
    unittest.main()
