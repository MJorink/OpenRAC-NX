# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Tests of rac4-pal's generator (release_rac4.py), its 60 Hz words (rac4_pal60.py) and what release.py and
release_host.py do for them. No disc and no decompilation is needed.

Run with python3 -m unittest discover -s port/trespasser/tests -p test_release_rac4.py."""
import json
import re
import struct
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.lower.lower import folded_row  # noqa: E402
from translator.match import rac4_pal60  # noqa: E402
from translator.csource import rac4_view  # noqa: E402
from translator.catalogue import release  # noqa: E402
from translator.match import release_host  # noqa: E402
from translator.match import release_rac4 as rac4  # noqa: E402

CORE, LEVEL = "00157C58", "00400000"


class LibraryHeaders(unittest.TestCase):
    def test_pal_math_uses_the_two_pal_globals(self):
        names = json.loads((rac4.RELEASE / "release/release_names.json").read_text())["names"]
        headers = rac4.library_headers(names)
        self.assertIn("#define HUGE_VAL D_00193F50", headers["headers/math.h"])
        self.assertIn("#define _LIB_VERSION D_00193F58", headers["headers/math.h"])
        for path, body in headers.items():
            with self.subTest(path=path):
                self.assertEqual((rac4.RELEASE / path).read_text(), body)
                self.assertNotIn('#include "../', body)


class MergedCalls(unittest.TestCase):
    def check_last_call(self, game, caller, family, count, last, target, level, other):
        # When the compiler merges branches, even the last C call must follow the same
        # jal as the first one. Falling back to the nearest family member can show a
        # moby's coordinates as subtitles (level 2) or call a particle effect (level 15).
        tables = game / "tables"
        rows = rac4.rows(tables / "folded_calls.tsv")
        program = SimpleNamespace(
            folded_rows={(c, f, int(k)): tuple(row[:5]) for c, f, k, *row in rows},
            folded_jals={(r[0], r[1]): int(r[8]) for r in rows if len(r) > 8})
        row = folded_row(program, caller, family, last)
        self.assertIsNotNone(row)
        self.assertEqual(row[3], target)
        copies = {(home, own): words for c, _, home, _, _, own, _, words
                  in rac4.rows(tables / "call_copies.tsv") if c == caller}
        sites = copies[row[0], target]
        self.assertEqual(len(sites.split(",")), count)
        self.assertEqual(sites, copies[level, other])

    def test_marker_calls_stay_out_of_the_subtitle_setter(self):
        for caller, count in [("func_L01_004CC2E0", 3), ("func_L01_004DABD0", 2)]:
            with self.subTest(caller=caller):
                self.check_last_call(rac4.PRIMARY, caller, "func_L00_0061E5D0", count, count,
                                     "005A85F8", "2", "00559410")

    def test_pal_level_15_movement_takes_one_float(self):
        self.check_last_call(rac4.RELEASE, "func_L01_004688C8", "func_L00_005668B0", 8, 9,
                             "0046A320", "15", "004D6B00")


class FakeDisc:
    """The functions of a disc: name -> [(program, address)], and its C: (file, name) -> catalogue name."""

    def __init__(self, places, c):
        self.places = places
        self.names = {p: n for n, found in places.items() for p in found}
        self.c = {key: (name, places[name][0]) for key, name in c.items()}

    def name_at(self, program, address):
        return self.names.get((program, address)) or (
            None if program != rac4.MAIN and rac4.moves(address) else self.names.get((rac4.MAIN, address)))


def discs():
    """Four functions: one whose code is the same, one with other numbers, one PAL keeps its own C of, one in PAL only."""
    us = FakeDisc({"func_00400000": [(-1, 0x400000)], "func_00400100": [(-1, 0x400100)], "func_00400200": [(-1, 0x400200)]},
                  {("src/game/a.c", "func_00400000"): "func_00400000", ("src/game/b.c", "func_00400100"): "func_00400100",
                   ("src/game/c.c", "func_00400200"): "func_00400200"})
    pal = FakeDisc({"func_00400010": [(-1, 0x400010)], "func_00400110": [(-1, 0x400110)],
                    "func_00400210": [(-1, 0x400210)], "func_00400300": [(-1, 0x400300)]},
                   {("src/game/a.c", "func_00400000"): "func_00400010", ("src/pal/game/b.c", "func_00400110"): "func_00400110",
                    ("src/pal/game/c.c", "func_00400210"): "func_00400210",
                    ("src/pal/game/d.c", "func_00400300"): "func_00400300"})
    return us, pal


def addresses(by_hand=None):
    return rac4.Addresses([["main", "00100000", "0021DFFF", "0x0"], ["main", "00400000", "00400210", "0x10"],
                           ["level_01", "00400000", "004000FF", "0x20"]], by_hand or {})


class Generator(unittest.TestCase):
    def test_an_alias_of_main_becomes_its_own_level_function(self):
        key = "src/levels/01_a/L01_00400008.c", "func_L01_00400008"
        us, pal = discs()
        us.names[1, 0x400008] = "func_00400000"
        us.c[key] = ("func_00400000", (1, 0x400008))
        pal.c[key] = ("func_L01_00400028", (1, 0x400028))
        names = rac4.Names(us, pal, addresses(), {})
        self.assertEqual(names.function(key[1]), "func_L01_00400028")
        self.assertEqual(names.word("func_00400008", 1), "func_L01_00400028")
        self.assertEqual(names.function("func_00400000"), "func_00400010")

    def test_a_definition_can_supply_another_placement_than_its_callers_name(self):
        table = {"names": {"func_00400000": "func_00400010"}, "units": {}}
        rac4.name_definitions(table, {("src/game/a.c", "func_00400000"): "func_00400020"})
        view = release.Release(table)
        self.assertEqual(view.text("func_00400000", "src/game/a.c"), "func_00400020")
        self.assertEqual(view.text("func_00400000", "src/game/b.c"), "func_00400010")

    def test_a_headers_inline_call_gets_the_name_measured_for_the_file_that_includes_it(self):
        with tempfile.TemporaryDirectory() as tmp:
            for file, text in {"include/pal/a.h": "static void f(void) { func_00400000(); func_00400030(); }",
                               "src/pal/game/a.c": '#include "pal/a.h"\nvoid func_00500000(void) { f(); }',
                               "src/pal/game/b.c": '#include "pal/a.h"\nvoid func_00500010(void) { f(); }'}.items():
                path = Path(tmp) / file
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(text)
            table = {"units": {"src/pal/game/a.c": {"func_00400000": "func_00400010", "func_00400030": "func_00400040"},
                               "src/pal/game/b.c": {"func_00400030": "func_00400050"}}}
            rac4.name_headers(Path(tmp), table, {("src/pal/game/a.c", "func_00500000"): "func_00500000",
                                                 ("src/pal/game/b.c", "func_00500010"): "func_00500010"})
            self.assertEqual(table["units"]["include/pal/a.h"], {"func_00400000": "func_00400010"})

    def test_multiplayer_menu_words_move_with_level_zero(self):
        facts = json.loads((rac4.RELEASE / "release/release.json").read_text())
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "mp_front.c"
            path.write_text("unsigned manager = 0x00220D14u, frames = 0x002209A4u;")
            shifts = rac4.Addresses([["main", "002209A4", "00220D14", "0xA0"],
                                     ["level_00", "002209A4", "002209A4", "0xB0"],
                                     ["level_00", "00220D14", "00220D14", "0xC0"]], {})
            names = rac4.Names(*discs(), shifts, {})
            self.assertEqual(rac4.host_addresses([path], names, facts, {}),
                             {"0x002209A4": "0x00220A54", "0x00220D14": "0x00220DD4"})

    def test_a_levels_function_in_the_host_c_is_found_by_its_name(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "a.c"
            path.write_text("gaddr at = OPENRAC_LCODE(0, 0x005AF608u);")
            names = SimpleNamespace(programs={}, addresses=SimpleNamespace(at=lambda program, address: None),
                                    function={"func_L00_005AF608": "func_L00_005B0608"}.get)
            self.assertEqual(rac4.host_addresses([path], names, {}, {}), {"0x005AF608": "0x005B0608"})

    def test_overlay_entry_and_text_length_take_precedence_over_boot_addresses(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for version, entry, size in (("us", "00400008", "00150000"), ("pal", "00401008", "00152000")):
                folder = root / "config" / version
                folder.mkdir(parents=True)
                (folder / "levels.tsv").write_text(f"1\t-\t-\t-\t-\t{entry}\n")
                (folder / "programs.tsv").write_text(f"main\t-\t-\t-\t00100000\t.text:00400000:{size}:1\n")
            names = rac4.Names(*discs(), addresses(), {}, programs=rac4.program_values(root))
            path = root / "program.c"
            path.write_text("unsigned start = 0x00400008u, size = 0x00150000u;")
            self.assertEqual(rac4.host_addresses([path], names, {}, {}),
                             {"0x00400008": "0x00401008", "0x00150000": "0x00152000"})

    def test_an_address_is_its_programs(self):
        table = addresses({"main:00500000": {"is": "00500044"}})
        self.assertEqual(table.at(-1, 0x400004), 0x400014)
        self.assertEqual(table.at(1, 0x400004), 0x400024)
        self.assertEqual(table.at(1, 0x157C58), 0x157C58)       # the core is one in every program
        self.assertEqual(table.at(-1, 0x70000000), 0x70000000)  # the scratchpad on every disc
        self.assertEqual(table.at(-1, 0x500000), 0x500044)
        self.assertIsNone(table.at(1, 0x400200))

    def test_pal_runs_ntscs_c_but_where_it_must_not(self):
        us, pal = discs()
        names = rac4.Names(us, pal, addresses(), {})
        ours = rac4.at_60(us, pal, names, set(), {"func_00400210"})
        self.assertEqual(ours, {("src/game/b.c", "func_00400100"): "func_00400110"})
        gone, empty, kept = rac4.definitions(us, pal, set(), ours)
        self.assertEqual(gone, {"func_00400110": ["src/pal/game/b.c"], "func_00400200": ["src/game/c.c"]})
        self.assertEqual(empty, ["src/game/c.c", "src/pal/game/b.c"])
        self.assertEqual(sorted(kept.values()), sorted(pal.places))

    def test_a_match_to_the_next_setter_does_not_mask_the_60_hz_twin(self):
        us, pal = discs()
        key = ("src/game/b.c", "func_00400100")
        pal.c[key] = ("func_00400010", (-1, 0x400010))
        names = rac4.Names(us, pal, addresses(), {"func_00400100": "func_00400110"})
        rac4.respect_twins(pal, names.twins)
        ours = rac4.at_60(us, pal, names, set(), set())
        self.assertEqual(ours[key], "func_00400110")
        _, empty, kept = rac4.definitions(us, pal, set(), ours)
        self.assertIn("src/pal/game/b.c", empty)
        self.assertEqual(list(kept.values()).count("func_00400110"), 1)

    def test_a_function_in_assembly_is_not_taken_from_ntsc(self):
        us, pal = discs()
        names = rac4.Names(us, pal, addresses(), {})
        self.assertNotIn(("src/game/b.c", "func_00400100"), rac4.at_60(us, pal, names, {"func_00400100"}, set()))

    def test_a_name_without_a_twin_is_marked(self):
        us, pal = discs()
        names = rac4.Names(us, pal, addresses(), {})
        self.assertEqual(names.word("func_00400100", -1), "func_00400110")
        self.assertEqual(names.word("D_L01_00400008", 1), "D_L01_00400028")
        self.assertEqual(names.word("D_00400900", 1), f"D_{release.DEAD}_00400900")

    def test_keys_are_merged_over_the_primarys(self):
        self.assertEqual(rac4.merge({"a": 1, "b": {"c": 2, "d": 3}, "e": 4}, {"about": "x", "b": {"c": 5}, "e": None}),
                         {"a": 1, "b": {"c": 5, "d": 3}})

    def test_a_table_for_24_players_is_found_in_every_program(self):
        """A table at one address in two programs of NTSC-U's can be at two on PAL."""
        table = rac4.Addresses([["main", "00300000", "00310000", "0x0", "9"], ["level_06", "00300000", "00310000", "-0x80", "9"],
                                ["level_41", "00300000", "00310000", "0x40", "9"]], {},
                               [["8", "002F0000", "002F0010", "-0x80", "9"], ["8", "00320000", "00320010", "-0x80", "9"]])
        unplaced = []
        self.assertEqual(rac4.wide_place("at 00300010 4 10:41=00300100", table, unplaced),
                         "at 00300010 4 10:6=002FFF90,8=002FFF90,41=00300140")
        self.assertEqual(unplaced, [0, 1, 2, 4, 5, 7, 10, 11, 13, 14, 15])
        self.assertEqual(rac4.wide_place("settings 00000124 4 10", table, []), "settings 00000124 4 10")
        with self.assertRaises(ValueError):
            rac4.wide_place("at 00300010 4 10:1=00300100", table, [])

    def test_the_rooms_tables_are_where_the_host_c_reads_them(self):
        """mp_wide.h's addresses in PAL's names (host/rac4_names.tsv) are mp/wide.json's, a map's in the maps' program."""
        def places(folder):
            wide = json.loads((folder / "mp/wide.json").read_text(encoding="utf-8"))["storage"]
            return {name: (m[1], m[2]) for name, place in wide.items()
                    if (m := re.match(r"at (\w+) \d+ \d+(?:.*\b41=(\w+))?", place))}
        ours, pals = places(rac4.PRIMARY), places(rac4.RELEASE)
        header = (rac4.PRIMARY / "host/mp_wide.h").read_text(encoding="utf-8")
        names = dict(row[:2] for row in rac4.rows(rac4.RELEASE / "host/rac4_names.tsv"))
        found = 0
        for name, at in re.findall(r"^    X\((\w+), 0x([0-9A-F]{8})u", header, re.M):
            k = ours[name].index(at)
            self.assertEqual(names.get(f"0x{at}", f"0x{at}"), f"0x{pals[name][k]}", name)
            found += 1
        self.assertGreater(found, 25)

    def test_two_functions_that_are_one_on_pal_are_named_once(self):
        class Names:
            def word(self, text, level):
                return {"func_L00_00533220": "func_00403230"}.get(text, text)
        value = {"names": ["func_00403230", "func_L00_00533220"], "types": {"func_00403230": ["int", "int"]}}
        self.assertEqual(rac4.carried(value, Names(), {}, "x"),
                         {"names": ["func_00403230"], "types": {"func_00403230": ["int", "int"]}})

    def test_functions_of_equal_code_at_one_place_are_told_apart(self):
        from translator.catalogue import version_relocs_rac4 as relocs
        us = {"level_00": {0x100: (64, "a"), 0x140: (8, "g"), 0x150: (8, "g"), 0x160: (64, "b")}}
        pal = {"level_00": {0x110: (64, "a"), 0x150: (8, "g"), 0x160: (8, "g"), 0x170: (64, "b")}}
        rows = [("level_00", 0x100, 0x100, 0x10, 3), ("level_00", 0x140, 0x140, 0x20, 1), ("level_00", 0x150, 0x160, 0x10, 3)]
        self.assertEqual(relocs.apart(rows, us, pal),
                         [("level_00", 0x100, 0x100, 0x10, 3), ("level_00", 0x140, 0x140, 0x10, 1), ("level_00", 0x150, 0x160, 0x10, 3)])

    def test_a_call_the_primary_corrects_gets_no_measured_name(self):
        us = SimpleNamespace(files=lambda: {"func_L41_00500000": "src/levels/shared/a.c"})
        measured = [["src/overlays/shared/a.c", "func_L00_00600000", "func_L00_00600100"],
                    ["src/overlays/shared/b.c", "func_L00_00600000", "func_L00_00600100"]]
        self.assertEqual(rac4.not_misnamed(us, measured, [["func_L41_00500000", "func_L00_00600000", "41"]]), measured[1:])

    def test_a_guards_rows_are_in_pals_names(self):
        table = "# about\n# name\treason\nD_00100000\tcode at 0x00100000, func_00200000's\nfunc_00300000\tgone\n"
        said = {"D_00100000": ["D_00100010", "D_00100040"], "func_00200000": ["func_00200020"],
                "func_00300000": [f"func_{release.DEAD}_00300000"]}.get
        self.assertEqual(rac4.guard_rows(table, said),
                         ["# name\treason", "D_00100010\tcode at 0x00100010, func_00200020's",
                          "D_00100040\tcode at 0x00100040, func_00200020's"])
        self.assertEqual(rac4.guard_rows(table, said, {"D_00100000"}), ["# name\treason"])

    def test_every_key_of_the_primary_is_pals_too(self):
        """A new hostgen.json key, or a new table, of NTSC-U's that PAL was not written again for."""
        ours = json.loads((rac4.PRIMARY / "hostgen.json").read_text(encoding="utf-8"))
        pals = json.loads((rac4.RELEASE / "hostgen.json").read_text(encoding="utf-8"))
        own = json.loads((rac4.RELEASE / "release/release.json").read_text(encoding="utf-8"))["hostgen"]
        names = json.loads((rac4.RELEASE / "release/release_names.json").read_text(encoding="utf-8"))["names"]
        for key in ("wide", "wide_c"):
            if key not in pals["asm"]:
                self.assertIsNone(own["asm"].get(key, ""), key)  # left out by release.json, not forgotten
                continue
            self.assertTrue((rac4.RELEASE / pals["asm"][key]).is_file(), key)
        self.assertEqual([k for k in ours if k not in pals and k not in own], [])
        for key, value in ours.items():
            if key in own or key == "about":
                continue
            with self.subTest(key):
                if isinstance(value, str) and value.startswith(("tables/", "checks/")):
                    self.assertEqual(pals[key], value)
                    self.assertTrue((rac4.RELEASE / value).is_file(), value)
                elif isinstance(value, dict):
                    self.assertEqual({names.get(k, k) for k in value} - set(pals[key]), set())
                elif not isinstance(value, list):
                    self.assertEqual(pals[key], value)
        for flag in set(ours["asm"]) - set(own["asm"]):
            self.assertIn(flag, pals["asm"])

    def test_globals_named_by_pals_address_come_back_to_it(self):
        """rac4_view's US_DATA gives four files' globals NTSC-U's addresses; PAL's names give PAL's back."""
        table = release.Release.load(rac4.RELEASE / "release/release_names.json")
        for name, us in rac4_view.US_DATA.items():
            level = "src/levels/00_multiplayer_menu/L00_00727530.c" if name == "D_00220F98" else "src/game/0054B938.c"
            # func_0048A9A8's serial number: the C says D_0021EC9C, PAL's code reads $gp - 0x6624, 0x0021F3DC, in
            # the main program and in the front end's.
            want = "D_0021F3DC" if name == "D_0021EC9C" else name
            self.assertEqual(table.text(f"D_{us:08X}", level), want)

    def test_the_committed_files_name_what_they_rest_on(self):
        facts = json.loads((rac4.RELEASE / "release/release.json").read_text(encoding="utf-8"))
        for part in ("twins", "addresses", "host_addresses", "edits"):
            for key, row in facts[part].items():
                if isinstance(row, dict):
                    self.assertTrue(row["why"].strip(), f"{part} {key}")
        listed = [name for row in facts["own_c"] for name in row["functions"]]
        self.assertEqual(len(listed), len(set(listed)))
        report = json.loads((rac4.RELEASE / "release/release_carry.json").read_text(encoding="utf-8"))
        for part in ("host_unresolved", "hand_unresolved", "marked", "without_c", "own_c_unused", "host_unused", "left_out"):
            self.assertFalse(report[part], part)


class ReleaseTable(unittest.TestCase):
    def table(self):
        return release.Release({"names": {"D_00237000": "D_00237100", "func_00400000": "func_00400010"},
                                "names_in": {"1": {"D_00237000": "D_00237200"}}, "own": ["src/pal/"],
                                "units": {"src/pal/game/x.c": {"D_00230000": "D_00230100"}},
                                "edits": {"src/pal/game/x.c": [["/ 50", "/ 60", 1]]}})

    def test_six_digits_and_a_files_own_ending(self):
        text = "D_237000 D_00237000 D_237000_b func_00400000__game S_237000"
        self.assertEqual(self.table().text(text, "src/game/a.c"),
                         "D_237100 D_00237100 D_237100_b func_00400010__game S_237000")
        self.assertEqual(self.table().text("D_237000 D_00237000", "src/levels/shared/L01_00400000.c"), "D_237200 D_00237200")

    def test_the_releases_own_c_keeps_its_names(self):
        self.assertEqual(self.table().text("func_00400000__pal D_00237000 D_00230000", "src/pal/game/x.c"),
                         "func_00400000 D_00237000 D_00230100")

    def test_an_edit_is_made_as_often_as_it_says(self):
        self.assertEqual(self.table().splice("a / 50;", "src/pal/game/x.c"), "a / 60;")
        with self.assertRaises(ValueError):
            self.table().splice("a / 50 / 50;", "src/pal/game/x.c")


class SharedHost(unittest.TestCase):
    def test_addresses_are_renamed_only_when_the_table_has_them(self):
        names = {"func_00400000": "func_00400010", "0x00237000": "0x00237100"}
        self.assertEqual(release_host.rename("func_00400000(0x00237000u, 0x00237004u);", names),
                         "func_00400010(0x00237100u, 0x00237004u);")
        self.assertEqual(release_host.rename("f(0x00237000u);", {"func_00400000": "func_00400010"}), "f(0x00237000u);")

    def test_the_files_written_for_pal(self):
        with tempfile.TemporaryDirectory() as folder:
            out, source, table = Path(folder) / "out", Path(folder) / "a.h", Path(folder) / "names.tsv"
            source.write_text("#define SCENE 0x00237000u\n", encoding="utf-8")
            table.write_text("0x00237000\t0x00237100\n", encoding="utf-8")
            self.assertEqual(release_host.main(["--names", str(table), "--out", str(out), str(source)]), 0)
            self.assertIn("#define SCENE 0x00237100u", (out / "a.h").read_text(encoding="utf-8"))


def bits(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", value))[0]


class Words(unittest.TestCase):
    def test_which_numbers_are_times(self):
        kind = rac4_pal60.kind
        self.assertEqual(kind(bits(0.05), bits(0.06)), "time")
        self.assertEqual(kind(bits(0.001), bits(0.00144)), "time")
        self.assertEqual(kind(bits(0.99), bits(0.988)), "time")
        self.assertEqual(kind(bits(0.21), bits(0.19)), "number")  # laid out for longer words
        self.assertEqual(kind(bits(0.12), bits(0.1)), "number")
        self.assertEqual(kind(200, 167), "time")
        self.assertEqual(kind(432, 492), "other")
        self.assertEqual(kind(120 << 16 | 90, 100 << 16 | 75), "time")
        self.assertEqual(kind(120 << 16 | 90, 100 << 16 | 91), "other")

    def test_a_word_among_unlike_ones_is_none(self):
        near = [(0x300000 + 4 * i, 0x300000 + 4 * i, 0xDEADBEEF + i, 0x12345678 + i) for i in range(8)]
        self.assertEqual(rac4_pal60.timed([*near, (0x300020, 0x300020, 60, 50)]), [])
        self.assertEqual(rac4_pal60.timed([(0x300020, 0x300060, 60, 50)]), [(0x300060, 50, 60)])

    def test_words_between_two_runs_are_paired_by_their_neighbours(self):
        self.assertEqual(rac4_pal60.between([1, 60, 2, 3], [1, 50, 2, 3]), [(1, 1)])
        self.assertEqual(rac4_pal60.between([1, 60, 2], [1, 50, 7, 2]), [])

    def test_a_section_without_relocation_runs_and_a_moved_table(self):
        us = struct.pack("<6I", 7, 60, 8, 48 << 16, bits(0.05), 9)
        pal = struct.pack("<7I", 42, 7, 50, 8, 40 << 16, bits(0.06), 9)
        self.assertEqual(rac4_pal60.section_times(us, pal, 0x1000, 0x2000, lambda x: None),
                         [(0x2008, 50, 60), (0x2010, 40 << 16, 48 << 16), (0x2014, bits(0.06), bits(0.05))])

    def test_a_pointer_that_looks_like_packed_ticks(self):
        us = struct.pack("<3I", 7, 48 << 16, 9)
        pal = struct.pack("<3I", 7, 40 << 16, 9)
        self.assertEqual(rac4_pal60.section_times(us, pal, 0x1000, 0x2000, {48 << 16: 40 << 16}.get), [])

    def test_an_instance_files_numbers(self):
        def file(*words):
            return struct.pack(f"<{len(words)}I", *words)
        pal, us = 0x3EE147AE, 0x3EBBBBBC
        found = rac4_pal60.file_words({(1, -1): file(1, us, 2), (7, -1): file(pal)}, {(1, -1): file(1, pal, 2), (7, -1): file(pal)})
        self.assertEqual(found, [(12, 4, pal, us)])  # NTSC-U's level 7 has the number too
        with self.assertRaises(SystemExit):
            rac4_pal60.file_words({(1, -1): file(1, us)}, {(1, -1): file(1, 2)})


class Variants(unittest.TestCase):
    """The rows of hand/units.tsv in PAL's names."""

    ROW = '#include "../game/a.c" func_00400010=func_L01_00500010 func_00400110=func_L00_00600000'

    def test_a_port_include_keeps_its_keys_and_moves_values_in_the_callers_level(self):
        names = rac4.Names(*discs(), addresses(), {})
        body = '#include "port/game/rac4-ntsc/hand/a.c" func_00400000=func_L01_00400008 0x00400000=0x00400004u'
        rows = rac4.own_c_rows("func_L01_00400008\t" + body, names, {}, "hand", {}, [])
        self.assertEqual(rows, ['func_L01_00400028\t#include "port/game/rac4-ntsc/hand/a.c" '
                                'func_00400000=func_L01_00400028 0x00400000=0x00400024u'])

    def test_seed_arithmetic_does_not_move_with_the_data_around_it(self):
        names = rac4.Names(*discs(), rac4.Addresses([["main", "00200000", "003FFFFF", "0x100"]], {}), {})
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "seed.c"
            path.write_text("D_0021DC80 = D_0021DC80 * 0x3343FD + 0x269EC3;")
            self.assertEqual(rac4.hand_names([path], names, {}, {}, {}, {}), [("seed.c", "D_0021DC80", "D_0021DD80")])

    def test_a_hand_file_defines_the_variant_under_its_split_name(self):
        names = rac4.Names(*discs(), addresses(), {})
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "read.c"
            path.write_text("int func_L01_00400008(void) { return 0; }")
            split = {"func_L01_00400008": "func_L02_00400010"}
            self.assertEqual(rac4.hand_names([path], names, {}, {}, {}, split),
                             [("read.c", "func_L01_00400008", "func_L02_00400010")])

    def test_the_callee_is_what_the_discs_code_calls(self):
        self.assertEqual(rac4.called(self.ROW, "func_L01_00500010", ["func_L00_00600000"]), self.ROW)
        self.assertEqual(rac4.called(self.ROW, "func_L01_00500010", ["func_L00_00600040"]), self.ROW.replace("600000", "600040"))
        body = "extern void func_00400110(s32); void func_L01_00500010(s32 a0) { func_00400110(a0); }"
        self.assertEqual(rac4.called(body, "func_L01_00500010", ["func_00400210"]), body.replace("400110", "400210"))

    def test_two_other_callees_are_refused(self):
        with self.assertRaises(SystemExit):
            rac4.called(self.ROW, "func_L01_00500010", ["func_00400210", "func_00400310"])


class Aligned(unittest.TestCase):
    """release/aligned.tsv answers only where no proven run does."""

    def test_an_address_between_two_runs(self):
        found = rac4.Addresses([["level_01", "00300000", "00300010", "0x10"]], {}, [["1", "00300008", "00300040", "0x80"]])
        self.assertEqual(found.at(1, 0x300008), 0x300018)
        self.assertEqual(found.at(1, 0x300020), 0x3000A0)
        self.assertIsNone(found.at(1, 0x300044))
        self.assertIsNone(found.at(2, 0x300020))


class Headers(unittest.TestCase):
    """The primary's headers as each level's files read them (release.py read_headers)."""

    def test_a_headers_names_are_the_levels_that_includes_it(self):
        table = release.Release({"names": {"D_00200000": "D_00200100"}, "names_in": {"3": {"D_00200000": "D_00200300"}},
                                 "own": ["src/pal/", "include/pal/"]})
        with tempfile.TemporaryDirectory() as folder:
            include = Path(folder)
            (include / "pal").mkdir()
            (include / "pal/a.h").write_text("extern int D_00200000;\n")
            (include / "b.h").write_text('#include "pal/a.h"\n')
            (include / "c.h").write_text("extern int D_00200000;\n")
            (include / "d.h").write_text("typedef int d;\n")
            table.read_headers(include)
        self.assertEqual(table.headers, {None: {"pal/a.h", "b.h"}, 3: {"pal/a.h", "b.h", "c.h"}})
        unit = '#include "pal/a.h"\n#include "c.h"\n#include "d.h"\n'
        self.assertEqual(table.text(unit, "src/game/x.c"), unit.replace("pal/a.h", "port_first/main/pal/a.h"))
        self.assertEqual(table.text(unit, "src/levels/03_x/L03_00400000.c"),
                         unit.replace("pal/a.h", "port_first/L03_/pal/a.h").replace("c.h", "port_first/L03_/c.h"))
        self.assertEqual(table.text(unit, "src/pal/game/x.c"), unit)
        self.assertEqual(table.text("extern int D_00200000;", release.Release.header(3, "pal/a.h")), "extern int D_00200300;")


if __name__ == "__main__":
    unittest.main()
