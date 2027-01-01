# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Tests for Size Matters' port of one release written from the other's (release_carry_rac5.py).

    python3 -m unittest port/trespasser/tests/test_release_carry_rac5.py

The maps and names are the tests' own; the last class reads the port's files, and needs neither a disc nor the
decompilation.
"""
from __future__ import annotations

import json
import re
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.match import release_carry_rac5 as carry  # noqa: E402

GAMES = Path(__file__).resolve().parents[2] / "game"


class Maps(unittest.TestCase):
    def setUp(self):
        self.map = carry.Map("a module", [(0x100, 0x180, 0x120), (0x200, 0x280, 0x220), (0x300, 0x300, 0x340)])

    def test_a_place_in_a_stretch(self):
        self.assertEqual([self.map(place) for place in (0x100, 0x180, 0x240, 0x300)], [0x120, 0x1A0, 0x260, 0x340])

    def test_between_two_that_moved_as_far(self):
        self.assertEqual(self.map(0x1F0), 0x210)

    def test_nothing_is_guessed(self):
        for place in (0x80, 0x2F0, 0x308):
            with self.subTest(place=hex(place)), self.assertRaisesRegex(carry.CarryError, "nothing says where"):
                self.map(place)


class Tree(unittest.TestCase):
    """A decompilation with two modules, the port of its first release, and the facts of another one."""

    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        root = Path(self.folder.name)
        self.source, self.games = root / "decomp", root / "game"
        config = {"modules": {"names": "tables/modules", "programs": [
            {"overlay": 1, "folder": "01_first", "file": "LVL/LEVEL_01.REL", "base": "0x00D00000"},
            {"overlay": 2, "folder": "02_next", "file": "LVL/LEVEL_02.REL", "base": "0x00E00000"}]}}
        facts = {"primary": "game-ntsc", "tables": "config/versions/pal", "title": "Game (PAL)", "frame_rate": 50,
                 "modules_end_moved": -0x400, "defines": {"RAC5_LANGUAGE_PAGE": {"is": "0x10u"}},
                 "names": {"func_L01_00D00500": {"offset": "0x000600"}}}
        for path, text in {
            self.games / "game-ntsc/hostgen.json": json.dumps(config),
            self.games / "game-ntsc/host/a.c": "int a = RAC5_LEVEL_DATA(0x00000210u) + RAC5_AT(02, 0x00000100u);\n"
                                               "void func_L02_00E00100__game(void);\nvoid func_01E70000(void);\n",
            self.games / "game-pal/release/release.json": json.dumps(facts),
            self.source / "config/levels/modules.tsv": "path\tsize\tsha256\nLVL/LEVEL_01.REL\t2049\tx\nLVL/LEVEL_02.REL\t2048\tx\n",
            self.source / "config/versions/pal/modules.tsv":
                "path\tsize\tsha256\nLVL/LEVEL_01.REL\t2048\tx\nLVL/LEVEL_02.REL\t2048\tx\n",
            self.source / "config/versions/pal/boot/addresses.tsv":
                "usa_address\tpal_address\n01E70000\t01E6FD00\n01E71000\t01E70D00\n",
            self.source / "config/versions/pal/levels/addresses.tsv":
                "module\tus_start\tus_last\tpal_start\nLEVEL_01.REL\t0x100\t0x400\t0x120\nLEVEL_02.REL\t0x100\t0x400\t0x140\n",
            self.games / "game-pal/tables/modules/functions.tsv": "01:000120\tabc\t02:000140\n",
        }.items():
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")
        self.release = carry.Release(self.games / "game-pal/release/release.json", self.source)

    def test_where_the_modules_are(self):
        # A file that is a sector shorter begins a sector later, and both end 0x400 lower.
        self.assertEqual(self.release.new_bases, {1: 0x00D00400, 2: 0x00DFFC00})

    def test_names(self):
        self.release.read_homes()
        self.assertEqual(self.release.renamed("func_01E70800 D_1E70010 func_01E70000__game func_PAL_01E6F000"),
                         "func_01E70500 D_01E6FD10 func_01E6FD00__game func_01E6F000")
        # A function has the name of its first module there; data has its own place's.
        self.assertEqual(self.release.renamed("func_L02_00E00100__game D_L02_00E00200"), "func_L01_00D00520__game D_L02_00DFFE40")
        self.assertEqual(self.release.renamed("func_L01_00D00500"), "func_L01_00D00A00")
        self.assertEqual(self.release.renamed("modules/levels/02_next/000100.c"), "modules/levels/01_first/000120.c")

    def test_what_the_host_c_gets(self):
        self.release.read_homes()
        header = carry.version_header(self.release)
        for line in ("#define RAC5_01_0x00000210u 0x00000230u", "#define RAC5_02_0x00000100u 0x00000140u",
                     "#define RAC5_FIELD_MICROSECONDS 20000u", "#define RAC5_STEPS_A_SECOND 25", "#define RAC5_LANGUAGE_PAGE 0x10u"):
            self.assertIn(line + "\n", header)
        self.assertIn("func_01E70000\tfunc_01E6FD00\nfunc_L02_00E00100__game\tfunc_L01_00D00520__game\n",
                      carry.host_names(self.release))


class ThePortsFiles(unittest.TestCase):
    """rac5-pal's files have all that rac5-ntsc's host C asks for, so that a change there does not wait for a build."""

    def texts(self) -> list[str]:
        files = [p for p in (GAMES / "rac5-ntsc/host").iterdir() if p.suffix in (".c", ".cpp", ".h")]
        return [p.read_text(encoding="utf-8") for p in [*files, GAMES / "rac5-ntsc/profile.cpp"]]

    def test_the_offsets(self):
        known = set(re.findall(r"#define RAC5_(\d\d)_(0x[0-9A-F]+u) ", (GAMES / "rac5-pal/host/rac5_version.h").read_text(encoding="utf-8")))
        used = {(m[1] or ("01" if m[2] else "00"), m[4]) for text in self.texts() for m in carry.OFFSET.finditer(text)}
        self.assertEqual(used - known, set(), "write rac5-pal's files again: release_carry_rac5.py")

    def test_the_names(self):
        table = (GAMES / "rac5-pal/host/rac5_names.tsv").read_text(encoding="utf-8")
        known = {line.split("\t")[0] for line in table.splitlines() if line[:1] != "#"}
        used = {name for text in self.texts() for name in re.findall(r"\bfunc_\w+\b", text)
                if carry.BOOT_NAME.match(name) or carry.MODULE_NAME.match(name)}
        self.assertEqual(used - known, set(), "write rac5-pal's files again: release_carry_rac5.py")

    def test_the_header_is_each_releases_own(self):
        # A quoted include looks beside the file first: PAL's program would read the USA release's.
        for text in self.texts():
            self.assertNotIn('#include "rac5_version.h"', text)


if __name__ == "__main__":
    unittest.main()
