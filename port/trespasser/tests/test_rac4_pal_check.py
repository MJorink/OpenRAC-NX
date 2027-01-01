# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Disc-free checks for the PAL audit."""
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.match import rac4_pal_check as check  # noqa: E402


class Audit(unittest.TestCase):
    def test_defining_file_must_name_its_own_match_even_when_callers_use_another_copy(self):
        file = "src/game/00400000.c"
        name = "func_00400000"
        names = {("main", 0x400020): "func_00400020"}
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp)
            config = source / "config/pal"
            config.mkdir(parents=True)
            (config / "map.tsv").write_text(f"{name}\t{file}\tmatch\tfunc_00400020\tmain:.text:00400020:8\n")
            table = check.rel.release.Release({"names": {name: "func_00400010"}})
            with self.assertRaisesRegex(ValueError, "expected func_00400020"):
                check.definitions(source, table, {}, names)
            table.units[file] = {name: "func_00400020"}
            self.assertEqual(check.definitions(source, table, {}, names), 1)

    def test_folded_call_uses_the_ordinal_among_all_family_members(self):
        code = {1: [(0x500000, struct.pack("<3I", 0x0C140008, 0, 0x0C140010))]}
        names = {(1, 0x500020): "variant", (1, 0x500040): "callee"}
        row = ["caller", "callee", "1", "1", "00500000", "12", "00500040", "00000000", "2"]
        check.folded_calls(code, [row], names, {"variant": "callee"})
        with self.assertRaisesRegex(ValueError, "count or ordinal"):
            check.folded_calls(code, [row], names, {})
        row[2] = "0"
        with self.assertRaisesRegex(ValueError, "wrong target"):
            check.folded_calls(code, [row], names, {"variant": "callee"})

    def test_data_must_be_formed_by_the_named_copy(self):
        code = {p: [(0x500000, struct.pack("<2I", 0x3C020022, 0x24420000 + p * 4))] for p in (1, 2)}
        sites = {"caller": [(1, 0x500000), (2, 0x500000)]}
        sizes = {check.program(p): {0x500000: 8} for p in code}
        row = ["caller", "00220004", "2", "00220008"]
        check.data_copies(code, [row], sites, sizes, 0)
        row[2] = "1"
        with self.assertRaisesRegex(ValueError, "does not form"):
            check.data_copies(code, [row], sites, sizes, 0)

    def test_save_folder_uses_the_boot_line_and_the_programs_default_region(self):
        template = b"/BA****-*****EXAMPLE"
        self.assertEqual(check.save_folder(template, b" " * 16 + b"SCES_111.22"), "BESCES-11122EXAMPLE")
        self.assertEqual(check.save_folder(template, b" " * 16 + b"SCUS_333.44"), "BASCUS-33344EXAMPLE")

    def test_call_positions_are_the_union_of_a_callers_copies(self):
        code = {1: [(0x500000, struct.pack("<3I", 0x0C140008, 0, 0x0C140010))],
                2: [(0x600000, struct.pack("<3I", 0x0C180008, 0, 0x0C180010))]}
        row = ["caller", "callee", "1", "00500000", "12", "00500020", "00000000", "0,2"]
        sites = {"caller": [(1, 0x500000), (2, 0x600000)]}
        names = {(1, 0x500020): "callee", (2, 0x600040): "callee"}
        self.assertEqual(check.calls(code, [row], "copies", (names, sites)), 2)
        with self.assertRaisesRegex(ValueError, "word 2"):
            check.calls(code, [row], "misnamed")
        with self.assertRaisesRegex(ValueError, "no copy"):
            check.calls(code, [row], "copies", ({}, sites))
        with self.assertRaisesRegex(ValueError, "no jal"):
            check.calls(code, [row[:-1] + ["1"]], "copies", (names, sites))

    def test_save_size_uses_the_sentinel_and_rounds_each_chunk(self):
        data = struct.pack("<12I", 44, 5, 0, 0, 88, 9, 3, 0, 0, 0, 0, 0)
        self.assertEqual(check.chunks([(0x5000, data)], 0x5000), ({0: 5, 3: 9}, 52))
        with self.assertRaisesRegex(ValueError, "missing save descriptor"):
            check.chunks([(0x5000, data[:-16])], 0x5000)

    def test_stale_table_reports_first_changed_row_without_writing(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "example.tsv"
            path.write_text("a\nb\n")
            with self.assertRaisesRegex(ValueError, "example.tsv:2:"):
                check.compare({path: "a\nc\n"})
            self.assertEqual(path.read_text(), "a\nb\n")

    def test_language_offsets_are_relative_to_the_first_record(self):
        data = bytearray(96)
        struct.pack_into("<8I", data, 12, *([48] * 8))
        struct.pack_into("<III", data, 48, 1, 0, 16)
        check.text_layout(data, 1)
        struct.pack_into("<I", data, 56, 40)
        with self.assertRaisesRegex(ValueError, "text outside"):
            check.text_layout(data, 1)
