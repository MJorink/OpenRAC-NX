# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Tests for copy_tables_rac4.py on programs made up here: no disc and no decompilation.

    python3 -m unittest port/trespasser/tests/test_copy_tables_rac4.py
"""
from __future__ import annotations

import contextlib
import io
import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))

from translator.links import copy_tables_rac4 as tables  # noqa: E402
from translator.links import variant_units_rac4 as variants  # noqa: E402

NOP, JR_RA, GP = 0, 0x03E00008, 0x0022597F
MAIN, FRONT = tables.MAIN, tables.rac4_view.FRONT_END


def jal(target: int) -> int:
    return 0x0C000000 | target >> 2


def j(target: int) -> int:
    return 0x08000000 | target >> 2


def load(address: int) -> tuple[int, int]:
    """lui $3 / lw $2: the global at ADDRESS."""
    high = (address + 0x8000) >> 16
    return 0x3C030000 | high, 0x8C620000 | address & 0xFFFF


def code(size: int, *words: int) -> bytes:
    return struct.pack(f"<{size // 4}I", *words, *(NOP,) * (size // 4 - len(words)))


# Level 1 and level 2 have every function; the main image has those named without a level.
PROGRAMS = {
    MAIN: [(0x400000, code(8, j(0x403000), NOP)), (0x400100, code(16, jal(0x400000), NOP, JR_RA, NOP)),
           (0x400200, code(80, jal(0x403000), NOP, *load(0x21E500), JR_RA, NOP)),
           (0x403000, code(64, JR_RA)), (0x403100, code(64, JR_RA, 0x24020001))],
    1: [(0x500000, code(8, j(0x503000), NOP)), (0x500100, code(16, jal(0x500000), NOP, JR_RA, NOP)),
        (0x500200, code(80, jal(0x503000), NOP, *load(0x21E700), JR_RA, NOP)),
        (0x500300, code(80, *load(0x21E800), *load(0x21E800), JR_RA, NOP)),
        (0x500400, code(8, j(0x503008), NOP)),
        (0x500500, code(80, jal(0x503000), NOP, jal(0x503100), NOP, JR_RA, NOP)),
        (0x503000, code(64, JR_RA)), (0x503100, code(64, JR_RA, 0x24020001))],
    # Level 2's wrapper goes to the other leaf, and one global of level 1 is two here.
    2: [(0x600000, code(8, j(0x603100), NOP)), (0x600100, code(16, jal(0x600000), NOP, JR_RA, NOP)),
        (0x600200, code(80, jal(0x603100), NOP, *load(0x21E900), JR_RA, NOP)),
        (0x600300, code(80, *load(0x21EA00), *load(0x21EB00), JR_RA, NOP)),
        (0x600400, code(8, j(0x603008), NOP)),
        (0x600500, code(80, jal(0x603100), NOP, jal(0x603000), NOP, JR_RA, NOP)),
        (0x603000, code(64, JR_RA)), (0x603100, code(64, JR_RA, 0x24020001))],
    FRONT: [(0x700200, code(80, jal(0x703000), NOP, *load(0x21E600), JR_RA, NOP)), (0x703000, code(64, JR_RA))],
}


def row(name: str, size: int, *places: str) -> str:
    return "\t".join([name, "main", str(size), "-", "0", str(len(places)), ",".join(places)])


CATALOGUE = [
    row("func_00400000", 8, "01:00500000", "02:00600000"),
    row("func_00400100", 16, "01:00500100", "02:00600100"),
    row("func_00400200", 80, "01:00500200", "02:00600200"),
    row("func_L01_00500300", 80, "01:00500300", "02:00600300"),
    row("func_L01_00500400", 8, "01:00500400", "02:00600400"),
    row("func_L01_00500500", 80, "01:00500500", "02:00600500"),
    row("func_00403000", 64, "01:00503000", "02:00603000"),
    row("func_00403100", 64, "01:00503100", "02:00603100"),
]
MAIN_CODE = {0x400000: 8, 0x400100: 16, 0x400200: 80, 0x403000: 64, 0x403100: 64}


class CopyTables(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with tempfile.TemporaryDirectory() as tmp:
            source, game = Path(tmp) / "decomp", Path(tmp) / "game"
            files = {
                "config/us/functions.tsv": "\n".join(CATALOGUE),
                "config/us/frontend_pairs.tsv": "func_FB_00700200\tfunc_00400200\nfunc_FB_00703000\tfunc_00403000",
                "config/us/inventory.tsv": "\n".join(
                    [f"main\t.text\t{at:08X}\t{size}\tfunction" for at, size in MAIN_CODE.items()]
                    + ["frontbin\t.text\t00700200\t80\tfunction", "frontbin\t.text\t00703000\t64\tfunction"]),
                # The one C of func_00400200 is the front end's copy.
                "config/us/map.tsv": "func_FB_00700200\tsrc/frontbin/FB_00700200.c\tmatch\tfunc_FB_00700200\t-\t100.00\n"
                                     "func_L01_00500300\tsrc/overlays/L01_00500300.c\tmatch\tfunc_L01_00500300\t-\t100.00",
                # A file named after level 1 that says one global of level 2's code, and a record's start.
                "src/overlays/L01_00500300.c": "extern int D_0021EB00, D_L01_0021E7F0, D_0021F000;",
                "src/frontbin/FB_00700200.c": "extern int D_FB_0021E600; int func_FB_00700200(void) { return D_FB_0021E600; }",
            }
            for name, text in files.items():
                (source / name).parent.mkdir(parents=True, exist_ok=True)
                (source / name).write_text(text + "\n", encoding="utf-8")
            game.mkdir()
            (game / "hostgen.json").write_text(json.dumps({"relocate": [0x21E180, 0x780000], "asm": {"gp": hex(GP)}}))
            levels = {level: programs for level, programs in PROGRAMS.items() if level not in (MAIN, FRONT)}
            with mock.patch.object(tables, "level_programs", lambda folder: levels), \
                    mock.patch.object(tables, "elf_sections", lambda p: PROGRAMS[MAIN if p.name == "main.elf" else FRONT]), \
                    mock.patch.object(sys, "argv", ["x", "--source", str(source), "--game", str(game / "hostgen.json")]), \
                    contextlib.redirect_stderr(io.StringIO()):
                tables.main()
            cls.rows = {path.stem: [line.split("\t") for line in path.read_text().splitlines() if not line.startswith("#")]
                        for path in (game / "tables").glob("*.tsv")}

    def test_carry_uses_the_call_ordinal_and_the_callers_own_names(self):
        from translator.catalogue import release
        caller, file = "func_L01_00500500", "src/game/example.c"
        primary = f"{caller}\tfunc_00403000\t1\t00500500\t80\t00503100\t00000000\t2"
        table = release.Release({"units": {file: {"func_00403000": "func_00403100"}}})
        pal = mock.Mock(table=[(caller, 20, [(1, 0x500500)])],
                        code={1: [(0x500500, code(20, jal(0x503000), NOP, NOP, jal(0x504000)))]})
        pal.name.return_value = "func_L01_00504000"
        with tempfile.TemporaryDirectory() as tmp, mock.patch.object(release.Release, "load", return_value=table), \
                mock.patch.object(tables, "Programs", return_value=mock.Mock(code=PROGRAMS)):
            source = Path(tmp)
            (source / "config/us").mkdir(parents=True)
            (source / "config/us/map.tsv").write_text(f"{caller}\t{file}\tmatch\n")
            unit = source / file
            unit.parent.mkdir(parents=True)
            unit.write_text(f"void {caller}(void) {{ func_00403000(); }}\n")
            self.assertEqual(tables.misnamed(pal, source, primary, []),
                             [f"{caller}\tfunc_00403100\t1\t00500500\t20\t00504000\t00000000\t3"])
            split = [("func_00403100", "func_L01_00504000", [])]
            self.assertEqual(tables.misnamed(pal, source, primary, split), [])
            # A row naming the callee as only the primary's relocations do corrects nothing here.
            unit.write_text(f"void {caller}(void) {{ func_00403200(); }}\n")
            self.assertEqual(tables.misnamed(pal, source, primary, []), [])

    def test_a_callee_s_row_is_the_place_the_caller_s_own_level_has_it_at(self):
        # Level 2 calls func_00403100 where level 1, whose names the C has, calls func_00403000, and the other way round.
        rows = {r[1]: r for r in self.rows["call_copies"] if r[0] == "func_L01_00500500"}
        self.assertEqual({name: (r[2], r[5]) for name, r in rows.items()},
                         {"func_00403000": ("1", "00503000"), "func_00403100": ("1", "00503100")})

    def test_a_wrapper_is_split_by_the_function_it_jumps_to_and_so_is_its_caller(self):
        self.assertEqual(self.rows["split_places"], [["func_00400000", "func_L02_00600000", "02:00600000"],
                                                     ["func_00400100", "func_L02_00600100", "02:00600100"]])

    def test_no_wrapper_is_left_whose_copies_call_different_functions(self):
        self.assertEqual(self.rows["variant_callees"], [])

    def test_a_larger_function_keeps_its_copies_and_lists_the_calls_that_differ(self):
        # Caller, callee, home, canon, size, own, the main image's, words: a row for each callee.
        self.assertEqual([r for r in self.rows["call_copies"] if r[0] == "func_00400200"],
                         [["func_00400200", "func_00403000", "1", "00500200", "80", "00503000", "00403000", "0"],
                          ["func_00400200", "func_00403100", "2", "00600200", "80", "00603100", "00403000", "0"]])

    def test_a_global_that_is_two_in_another_level_is_listed(self):
        self.assertEqual([r for r in self.rows["data_copies"] if len(r) == 2], [["func_L01_00500300", "0021E800"]])

    def test_the_globals_of_a_function_with_only_the_front_ends_c_are_the_front_ends(self):
        # And one the C names after another level's code is that level's: func_L01_00500300's.
        self.assertEqual([r for r in self.rows["data_copies"] if len(r) == 4],
                         [["func_L01_00500300", "0021EB00", "2", "0021EB00"],
                          ["func_L99_00700200", "0021E600", "99", "0021E600"]])

    def test_a_jump_inside_the_function_is_no_call(self):
        self.assertEqual(tables.callees(0x1000, (jal(0x2000), j(0x1008), j(0x3000), JR_RA)), [0x2000, 0x3000])


class Folds(unittest.TestCase):
    def test_the_checked_allocator_is_split_despite_its_length(self):
        name = "func_003FBDD8"
        programs = object.__new__(tables.Programs)
        programs.table = [(name, 172, [(0, 0x500000), (FRONT, 0x600000)])]
        programs.names = {(0, 0x501000): "func_L00_00501000", (FRONT, 0x601000): "func_00401000",
                          (MAIN, 0x3FCDD8): "func_00401000"}

        def copies(n, size, places):
            return [(o, a, (NOP,) * 41 + (j(a + 0x1000), NOP))
                    for o, a in places + ([(MAIN, 0x3FBDD8)] if n == name else [])]

        programs.copies = copies
        self.assertEqual(programs.split(), [(name, "func_L00_00500000", [(0, 0x500000)])])

    def test_variant_body_renames_the_tail_call_but_not_an_internal_jump(self):
        parent, name = "func_00400000", "func_L00_00500000"
        unit = object.__new__(variants.Units)
        own = struct.pack("<4I", j(0x400008), NOP, j(0x401000), NOP)
        unit.programs = mock.Mock(code={MAIN: [(0x400000, own)]})
        unit.files, unit.sizes, unit.gp = {parent: "src/game/body.c"}, {parent: 16}, GP
        unit.names = {(MAIN, 0x401000): "func_00401000", (0, 0x501000): "func_L00_00501000"}
        unit.view, unit.source = {}, mock.MagicMock()
        (unit.source / unit.files[parent]).read_text.return_value = "int func_00400000() { return func_00401000(); }"
        row = unit.body(name, parent, (0, 0x500000), (j(0x500008), NOP, j(0x501000), NOP))
        self.assertEqual(row, '#include "../game/body.c" func_00400000=func_L00_00500000 func_00401000=func_L00_00501000')
    def test_both_catalogues_split_the_same_field_accesses(self):
        root = Path(__file__).resolve().parents[2] / "game"
        names = json.loads((root / "rac4-pal/release/release_names.json").read_text())["names"]
        for name in ("func_L00_00687A30", "func_L00_0069C148", "func_L00_006F0C48"):
            self.assertEqual(tables.OTHER_FIELDS[name], tables.OTHER_FIELDS[names[name]])
            for disc, symbol in (("ntsc", name), ("pal", names[name])):
                splits = (root / f"rac4-{disc}/tables/split_places.tsv").read_text()
                self.assertIn(f"\n{symbol}\tfunc_L01_", splits)

    def test_a_small_reader_is_told_apart_by_its_field(self):
        # func_L00_00540E68: lw $v0, 0($a0) in level 0 and lw $v0, 0x2F14($a0) in the others.
        self.assertEqual(tables.fields((0x8C822F14, JR_RA)), (0x2F14,))
        self.assertEqual(tables.fields((0x8F822F14, JR_RA)), ())  # off $gp: an address
        self.assertEqual(tables.fields((*load(0x21E500), JR_RA)), ())

    def test_a_global_below_the_moving_range_that_a_copy_does_not_share_is_listed(self):
        # func_L00_005D72D0 sets 0x0021DADC, below what moves; its copy in level 1 sets another. One all share is not.
        def listed(first, second):
            copies = [(1, 0x500000, (*load(first), JR_RA, NOP)), (2, 0x600000, (*load(second), JR_RA, NOP))]
            programs = mock.Mock(table=[("func_L01_00500000", 80, [(1, 0x500000), (2, 0x600000)])], copies=lambda *_: copies)
            return tables.data(programs, 0x21E180, 0x780000, GP)
        self.assertEqual(listed(0x21DADC, 0x21E660), [("func_L01_00500000", 0x21DADC)])
        self.assertEqual(listed(0x21DADC, 0x21DADC), [])

    def test_a_larger_function_named_for_its_fields_is_parted_by_them(self):
        # func_L00_00687A30 sets slots 97 and 127 of the callbacks, its copy in level 1 slots 1 and 2.
        def setter(first, second):
            return (*(NOP,) * 6, 0xAC430000 | first, JR_RA, 0xAC440000 | second)
        name, places = "func_L00_00687A30", [(0, 0x687A30), (1, 0x52E4C8), (2, 0x5F3320)]
        programs = object.__new__(tables.Programs)
        programs.table, programs.names = [(name, 36, places)], dict.fromkeys(places, name)
        copies = {0: setter(0x1FC, 0x184), 1: setter(8, 4), 2: setter(0x1FC, 0x184)}
        programs.copies = lambda _name, _size, where: [(level, at, copies[level]) for level, at in where]
        self.assertEqual(programs.split(), [(name, "func_L01_0052E4C8", [(1, 0x52E4C8)])])

    def test_a_call_some_copy_makes_to_another_function_is_listed(self):
        # The caller calls a function with two places in level 1 twice; level 2's copy calls another the second time.
        copies = [(1, 0x500000, (jal(0x501000), NOP, jal(0x501100), NOP)),
                  (2, 0x600000, (jal(0x601000), NOP, jal(0x602000), NOP))]
        programs = mock.Mock(table=[("func_L01_00500000", 16, [])], copies=lambda *_: copies)
        family = {"func_L01_00501000": {(1, 0x501000), (1, 0x501100), (2, 0x601000)}}
        self.assertEqual(tables.folded(programs, family),
                         [("func_L01_00500000", "func_L01_00501000", 1, 1, 0x500000, 16, 0x501100, 0, 2)])


class FakeAddresses:
    """Every address of level 1 moves by 0x100 in the release, every other by 0x200."""

    def at(self, program, address):
        return address + (0x100 if program == 1 else 0x200)


class FakeRelease:
    """One function in levels 1 and 2 that forms one global of each."""

    table = [("func_L02_00600300", 80, [(1, 0x500300), (2, 0x600300)])]

    def __init__(self, first, second):
        self.codes = {1: (*load(first), JR_RA, NOP), 2: (*load(second), JR_RA, NOP)}

    def copies(self, _name, _size, places):
        return [(level, at, self.codes[level]) for level, at in places]


class Release(unittest.TestCase):
    """The first release's rows of four columns in another's addresses."""

    NAMES = (FakeAddresses(), {"func_L01_00500300": "func_L02_00600300"}, {})

    def test_a_strayed_global_is_where_the_releases_copy_forms_it(self):
        row = ("func_L01_00500300", 0x21E700, 2, 0x21E700, 1)
        with mock.patch.object(tables, "first_names", return_value=self.NAMES):
            self.assertEqual(tables.strayed_in(FakeRelease(0x21F000, 0x21E900), [row], GP),
                             [("func_L02_00600300", 0x21E800, 2, 0x21E900)])
            with self.assertRaises(SystemExit):
                tables.strayed_in(FakeRelease(0x21F000, 0x21F000), [row], GP)

    def test_a_function_named_after_another_level_keeps_its_files_globals(self):
        with tempfile.TemporaryDirectory() as folder, mock.patch.object(tables, "first_names", return_value=self.NAMES):
            source = Path(folder)
            (source / "config/us").mkdir(parents=True)
            (source / "src/overlays/shared").mkdir(parents=True)
            (source / "src/overlays/shared/L01_00500300.c").write_text("extern int D_0021E800;\n")
            (source / "config/us/map.tsv").write_text("func_L01_00500300\tsrc/overlays/shared/L01_00500300.c\tmatch\n")
            found = tables.refiled(FakeRelease(0x21E900, 0x21F000), source, 0x21E000, 0x400000, GP)
            self.assertEqual(found, [("func_L02_00600300", 0x21E900, 1, 0x21E900)])
            self.assertEqual(tables.refiled(FakeRelease(0x21E900, 0x21E900), source, 0x21E000, 0x400000, GP), [])

    def test_a_prefixed_name_can_belong_to_the_files_level(self):
        with tempfile.TemporaryDirectory() as folder, mock.patch.object(tables, "first_names", return_value=self.NAMES):
            source = Path(folder)
            (source / "config/us").mkdir(parents=True)
            (source / "src/overlays/shared").mkdir(parents=True)
            file = "src/overlays/shared/L01_00500300.c"
            (source / file).write_text("extern int D_L02_0021E700, D_L02_0021E500;\n")
            (source / "config/us/map.tsv").write_text(f"func_L01_00500300\t{file}\tmatch\n")
            found = tables.refiled(FakeRelease(0x21E900, 0x21F000), source, 0x21E000, 0x400000, GP)
            self.assertEqual(found, [("func_L02_00600300", 0x21E900, 1, 0x21E900)])


if __name__ == "__main__":
    unittest.main()
