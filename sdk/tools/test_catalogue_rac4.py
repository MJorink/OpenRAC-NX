# SPDX-License-Identifier: MIT
# Copyright (c) 2026 the OpenRAC contributors
"""Tests of catalogue_rac4.py, Deadlocked's catalogue, on tables and a level's program made here, and of the committed
files against each other and the C header; no disc data.
python3 -m unittest discover -s sdk/tools -p test_catalogue_rac4.py"""

import struct
import tempfile
import unittest
from pathlib import Path

import catalogue_rac4 as cat

TEXTS = {5: "Test Gun", 6: "Test Mod", 7: "First Night", 8: "#", 9: "Sharp"}


class Program:
    """A program whose tables are zero but for the rows given: address -> bytes."""

    def __init__(self, parts):
        self.parts = parts

    def at(self, address, size):
        out = bytearray(size)
        for start, data in self.parts.items():
            if address <= start < address + size:
                out[start - address:start - address + len(data)] = data
        return bytes(out[:size])


def row(table, index, **at):
    """Row INDEX of TABLE: x<offset>=(format, values...)."""
    address, size, _ = table
    data = bytearray(size)
    for name, (kind, *values) in at.items():
        struct.pack_into("<" + kind, data, int(name[1:], 16), *values)
    return {address + size * index: bytes(data)}


class Tables(unittest.TestCase):
    def test_texts_by_id_the_first_row_wins(self):
        strings = b"one\0two\0"
        data = struct.pack("<IH10x", 48, 7) + struct.pack("<IH10x", 52, 9) + struct.pack("<IH10x", 52, 7) + strings
        self.assertEqual(cat.text_table(data), {7: "one", 9: "two"})

    def test_an_items_row(self):
        got = cat.weapon_rows(Program({
            **row(cat.WEAPONS, 4, x8=("H", 5), x28=("B", 1), x42=("HH", 8, 9), x50=("i", 60000), x58=("H", 100)),
            **row(cat.WEAPONS, 6, x8=("H", 5), x58=("H", 100))}), TEXTS)
        self.assertEqual(len(got), 19)
        self.assertEqual(got[3], {"item": 4, "name": "Test Gun", "constant": "TEST_GUN", "gun": 1, "max_ammo": 8,
                                  "online_max_ammo": 9, "price": 60000, "ammo_price": 100})
        # The same name twice makes two constants; what takes no ammo sells none.
        self.assertEqual((got[5]["constant"], got[5]["ammo_price"]), ("TEST_GUN_2", 0))

    def test_a_mods_weapons(self):
        got = cat.mod_rows(Program({
            **row(cat.ALPHA_MODS, 1, xd=("10B", 3, 2, 0, 0, 0, 0, 0, 0, 0, 0), x20=("H", 6), x30=("i", 400)),
            **row(cat.OMEGA_MODS, 2, x9=("10B", 7, 0, 0, 0, 0, 0, 0, 0, 0, 0), x18=("H", 6), x30=("i", 500)),
            **row(cat.SPECIAL_MODS, 1, x9=("B", 4), x14=("H", 6))}), TEXTS)
        by = {(r["kind"], r["mod"]): r for r in got}
        self.assertEqual(by["alpha", 1], {"kind": "alpha", "mod": 1, "name": "Test Mod", "weapons": "2,3", "price": 400})
        self.assertEqual((by["omega", 2]["weapons"], by["omega", 2]["price"]), ("7", 500))
        self.assertEqual((by["special", 1]["weapons"], by["special", 1]["price"]), ("4", 0))

    def test_a_levels_missions(self):
        program = Program({
            **row(cat.MISSION_SETS, 1, x0=("i", 2), x10=("ii", 40, 41)),
            **row(cat.MISSIONS, 40, x8=("H", 7), x1c=("ii", 30, 500), x38=("5i", 100, 3, 0, 2, 0)),
            **row(cat.MISSIONS, 41, x8=("H", 8), x18=("i", 1), x38=("5i", 0, -1, 0, 0, 39))})
        got = [r for r in cat.mission_rows(program, TEXTS) if r["level"] == 2]
        self.assertEqual([(r["mission"], r["number"], r["name"]) for r in got], [(40, 0, "First Night"), (41, 1, "")])
        self.assertEqual((got[0]["bolts"], got[0]["dread_points"], got[0]["needs_points"]), (500, 30, 100))
        self.assertEqual((got[1]["unused"], got[1]["needs_mission"], got[1]["needs_medals"]), (1, 39, ""))

    def test_a_skill_points_key_gives_its_level(self):
        rows = {**row(cat.SKILL_POINTS, 3, x0=("i", 121), xc=("H", 9), x24=("i", 476))}
        # Rows of zeroes read as level 1's first: keep only the one set.
        got = [r for r in cat.skill_point_rows(Program(rows), TEXTS) if r["name"]]
        self.assertEqual(got, [{"key": 121, "level": 5, "name": "Sharp", "bolts": 400}])


class Classes(unittest.TestCase):
    def test_a_classes_header(self):
        blob = bytearray(0x100)
        blob[8], blob[0xc], blob[0xd] = 12, 3, 5
        struct.pack_into("<3i", blob, 0x48, 0x80, 0, 0xa0)
        blob[0x90], blob[0xb0] = 31, 8
        self.assertEqual(cat.class_facts(bytes(blob)), cat.ClassFacts(12, [31, 0, 8], 5))

    def test_the_update_table_of_a_program(self):
        base = 0x3c0000
        rows = struct.pack("<9I", 10, 0x4000, base + 0x24, 500, 0, base + 0x28, 0xffffffff, 0, 0) + bytes(16)
        noise = struct.pack("<3I", 3, 4, 5) * 4
        sections = [{"offset": 0, "bytes": len(noise), "address": 0x100000},
                    {"offset": len(noise), "bytes": len(rows), "address": base}]
        self.assertEqual(cat.update_table(sections, noise + rows), {10: 0x4000, 500: 0})
        self.assertEqual(cat.update_table(sections[:1], noise), {})

    def test_names_come_from_the_decompilation(self):
        with tempfile.TemporaryDirectory() as tmp:
            config = Path(tmp) / "config"
            (config / "us").mkdir(parents=True)
            (config / "us" / "functions.tsv").write_text(
                "# comment\nfunc_L02_00400000\tshared\t64\tx\t0\t2\t02:00400000,05:00410000\n"
                "func_L02_00400100\tshared\t64\tx\t0\t1\t02:00400100\n")
            (config / "names.tsv").write_text("func_L02_00400000\tflyer_update\tdescriptive\n"
                                              "func_L02_00400100\tprop_update\tdescriptive\n")
            names = cat.Names(Path(tmp))
        self.assertEqual(names.update(25, 0x410000), "func_L02_00400000")  # two players' level: the story's program
        found = {
            20: cat.ClassRow(cat.ClassFacts(4, [10], 2), {2, 5}, True, {"func_L02_00400000"}),
            30: cat.ClassRow(None, {2}, False, {"func_L02_00400100"}),
            31: cat.ClassRow(None, {2}, True, {"func_L02_00400100"})}
        rows = cat.class_rows(found, names)
        self.assertEqual((rows[0]["name"], rows[0]["levels"], rows[0]["frames"]), ("flyer", "2,5", "10"))
        self.assertEqual((rows[1]["name"], rows[1]["missions_only"]), ("", 1))  # an update two classes share


class Files(unittest.TestCase):
    def test_the_committed_files_agree(self):
        self.assertEqual(cat.problems(), [])

    def test_what_disagrees_is_told(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            for name in cat.COLUMNS:
                (folder / name).write_text((cat.OUT / name).read_text())
            mods = folder / "mods.tsv"
            mods.write_text(mods.read_text() + "alpha\t9\tNone\t77\t0\n")
            self.assertEqual(cat.problems(folder), ["mods.tsv: alpha mod 9 fits 77, which is no item"])
            header = folder / "rac4.h"
            header.write_text("#define OPENRAC_RAC4_ITEM_SWINGSHOT 3\n")
            self.assertIn("rac4.h: OPENRAC_RAC4_ITEM_SWINGSHOT is 3, weapons.tsv says 14", cat.problems(folder, header))
            (folder / "levels.tsv").unlink()
            self.assertEqual(cat.problems(folder), [f"{folder / 'levels.tsv'} is missing"])


if __name__ == "__main__":
    unittest.main()
