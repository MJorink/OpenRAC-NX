#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Tests wide_c.py: more players than the game's tables have entries for, in the functions' C.

Run with python3 -m unittest discover -s port/trespasser/tests -p test_wide_c.py.
The small games here have tables of eight; the port's C beside them (HOST) keeps entries 8 to 15.
"""
import contextlib
import io
import json
import re
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
import test_hostgen  # noqa: E402
from translator.catalogue import program  # noqa: E402
from translator.csource import wide_c  # noqa: E402
from translator.lower import lower  # noqa: E402

SITE = 0x00500000
# SCORES and, right behind it, LIVES; the settings object has its TEAMS at 0x20; ROWS is [row][slot].
TABLES = ["SCORES", "LIVES", "TEAMS", "FLAGS", "COUNT", "BITS_READ", "BITS_WRITE"]
STORAGE = {"SCORES": "at 00240000 4 8", "LIVES": "at 00240020 4 8", "TEAMS": "settings 00000020 2 8",
           "FLAGS": "own 00000000 1 8"}
HOST = """
    static const unsigned base[] = {0x240000, 0x240020, 0, 0x240040, 0}, step[] = {4, 4, 2, 1, 0};
    static int slots = 10;
    unsigned wide_address(unsigned a, int t) {
        const unsigned from = t == 2 ? GREF(unsigned, 0x240100) + 0x20 : base[t];
        const unsigned at = a - from;
        if (t == 4) { return a + 100; }                       /* a value of the port's own */
        if (t == 5) { return a | GREF(unsigned char, 0x250900) << 8; } /* a byte of bits, 8 more of them */
        if (t == 6) { GREF(unsigned char, 0x250900) = a >> 8; return a; }
        return at < 8 * step[t] || at >= 16 * step[t] ? a : 0x250000 + 0x100 * t + at - 8 * step[t];
    }
    int wide_bound(int n) { return n + slots - 8; }
    unsigned wide_rowoff(unsigned slot4, unsigned row32) {
        return slot4 < 32 ? slot4 + row32 : 0x260000 - 0x240200 + row32 + slot4 - 32;
    }
    unsigned wide_rowptr(unsigned p) { return p; }
    unsigned wide_scratch(unsigned p, unsigned slot) { return slot < 8 ? p : 0x250800; }
"""
DATA = """
    extern int D_L39_00240000[8], D_L39_00240020[8];
    extern unsigned char D_L39_00240040[8];
    typedef struct { int pad[8]; short teams[8]; int mode; } Settings;
    extern Settings *D_L39_00240100;
    extern int D_L39_00240200[3][8];
"""
START = """
    int func_L39_00500000(int n);
    int test_main(void) {
        int i;
        for (i = 0; i < 10; i++) {
            *(int *)(i < 8 ? 0x240000 + 4 * i : 0x250000 + 4 * (i - 8)) = i + 1;
            *(int *)(i < 8 ? 0x240020 + 4 * i : 0x250100 + 4 * (i - 8)) = 100 + i;
            *(short *)(i < 8 ? 0x300020 + 2 * i : 0x250200 + 2 * (i - 8)) = 1000 + i;
            *(unsigned char *)(i < 8 ? 0x240040 + i : 0x250300 + (i - 8)) = i;
        }
        *(int *)0x240100 = 0x300000;
        test_print(func_L39_00500000(9));
        return 0;
    }
"""


class Table(unittest.TestCase):
    def test_protected_members_select_the_bank_on_both_discs(self):
        """Direct hero fields must reach mp_protected.h just like a dereferenced handle."""
        class Hero(lower.Unit):
            def object_of(self, base, arrow):
                return lower.LV("", "player", base["record"])

        games = Path(__file__).resolve().parents[2] / "game"
        protected = {"GatlingCheckedHero.unk_19E6", "NodeTurretCheckedHero.unk_19E6",
                     "struct MpHero.unk_1A41", "ScrambledValueKeyMp.key"}
        for folder in (games / "rac3-pal", games / "rac3-ntsc"):
            cfg = json.loads((folder / "mp/hostgen.json").read_text())
            game = program.Program()
            game.gref_members = set(cfg.get("gref_members", []))
            self.assertEqual(game.gref_members, protected)
            unit = Hero(game, "hero.c", {}, lower.UnitReport("hero.c"))
            for member in protected | {"Other.unk_19E6", "Other.unk_1A41", "Other.key", "struct MpHero.state_type"}:
                with self.subTest(game=cfg["id"], member=member):
                    record, name = member.split(".")
                    ty = "const unsigned char" if name == "key" else "unsigned char"
                    field = {"inner": [{"record": record}], "name": name, "type": {"qualType": ty}}
                    lv = unit.lv_member(field)
                    self.assertIn(f"offsetof({record}, {name})", lv.addr)
                    if member in protected:
                        self.assertEqual(lv.text, f"GREF({ty}, {lv.addr})")
                    else:
                        self.assertIn(f"->{name}", lv.text)

    def test_protected_members_are_still_bytes_in_the_source(self):
        """A record rename or a change to an array must not silently bypass the bank selection."""
        root = Path(__file__).resolve().parents[3]
        source = root / "games/rac3/decomp"
        if not (source / "config/file_names.tsv").is_file():
            self.skipTest("rac3-decomp is not checked out")
        files = {"GatlingCheckedHero": "src/levels/shared/gameplay/gatling_choose_target.c",
                 "NodeTurretCheckedHero": "src/levels/shared/gameplay/navigation/node_turret_choose_target.c",
                 "struct MpHero": "include/structs/mp_hero.h", "ScrambledValueKeyMp": "include/structs/ui_types.h"}
        cfg = json.loads((root / "port/game/rac3-pal/mp/hostgen.json").read_text())
        for member in cfg["gref_members"]:
            with self.subTest(member=member):
                record, name = member.split(".")
                text = (source / files[record]).read_text(encoding="utf-8")
                head, tail = (record, "") if record.startswith("struct ") else ("typedef struct", record)
                self.assertRegex(text, rf"{head}\s*{{[^{{}}]*\bu8\s+{name}\s*;[^{{}}]*}}\s*{tail};")

    def read(self, *rows: str) -> dict:
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp, "wide_c.tsv")
            path.write_text("".join(f"func_00100000\t{r}\n" for r in rows))
            return wide_c.read_hand(path)

    def test_a_row_names_an_expression_and_where_it_is(self):
        rows = self.read("ea SCORES\tp->x[i]", "value LIVES\ti + 0x10 @ f(i + 0x10, 2) #2,3", "not bound\tj < 8",
                         "also SCORES\tv * 4 before i = 0")["func_00100000"]
        self.assertEqual([(r.edit, r.table, r.text, r.inside, r.which, r.arg, r.unless) for r in rows],
                         [("ea", "SCORES", "p->x[i]", "", (), "", False),
                          ("value", "LIVES", "i + 16", "f(i + 16, 2)", (2, 3), "", False),
                          ("bound", "", "j < 8", "", (), "", True),
                          ("also", "SCORES", "i = 0", "", (), "v * 4", False)])

    def test_a_row_that_says_no_edit_stops(self):
        for row in ("ae SCORES\tx", "ea\tx", "bound SCORES\tj < 8", "also SCORES\ti = 0", "ea SCORES\tv before i"):
            with self.subTest(row=row), self.assertRaises(ValueError):
                self.read(row)

    def test_no_table_is_no_rows(self):
        self.assertEqual(wide_c.read_hand(None), {})


@unittest.skipUnless(test_hostgen.have_compiler(), "needs Clang on a POSIX host")
class InTheC(test_hostgen.Translate):
    """Each test's func_L39_00500000 is run with ten players."""

    def play(self, c: str, sites: list[str], rows: str = "", stubs: int = 0, moved: dict | None = None) -> list[str]:
        """The lines a small game prints: its C, its instructions' edits and the rows by hand. MOVED: names of
        level 39's globals and their addresses there (a release's "level_data")."""
        wide = {"address": "wide_address", "bound": "wide_bound", "span": "wide_span", "rowoff": "wide_rowoff",
                "rowptr": "wide_rowptr", "scratch": "wide_scratch", "tables": TABLES, "settings": "00240100",
                "storage": STORAGE, "rows": "00240200 32 3", "programs": {"39": {"own": "00240040"}},
                "sites": {"39": {f"{SITE + 4 * k:08X}": s for k, s in enumerate(sites)}}}
        name = "levels/shared/L39_00500000.c" if moved else "a.c"
        here = "gaddr openrac_relocate_level_data(int level, gaddr a) { return a; }\n"  # one level: where it is
        return self.run_program(
            {name: DATA + c + START}, places=f"func_L39_{SITE:08X}\tlevel\t256\tfp\t1\t39:{SITE:08X}\n",
            config={"asm": {"wide": "wide.json", "wide_c": "wide_c.tsv"}, "symbols": ["../moved.json"]},
            host_c=HOST + here * bool(moved),
            extra_files={"moved.json": json.dumps({"values": {}, "level_data": {"39": moved or {}}}),
                         "wide.json": json.dumps(wide),
                         "wide_c.tsv": "".join(f"func_L39_{SITE:08X}\t{r}\n" for r in rows.splitlines())}, stubs=stubs)

    def test_an_index_a_pointer_and_a_loop_reach_the_port_s_slots(self):
        out = self.play("""
            int func_L39_00500000(int n) {
                int sum = 0, i;
                int *p = D_L39_00240000;
                for (i = 0; i < 8; i++, p++) {
                    sum += *p;
                }
                return sum * 1000 + D_L39_00240020[n];
            }
        """, ["ea SCORES", "ea LIVES", "bound"])
        self.assertEqual(out, [str(55 * 1000 + 109)])

    def test_a_release_s_address_of_a_name_tells_the_table(self):
        out = self.play("""
            extern int D_L39_00250000[];
            int func_L39_00500000(int n) { return D_L39_00250000[n]; }
        """, ["ea SCORES"], moved={"D_L39_00250000": "0x00240000"})
        self.assertEqual(out, ["10"])

    def test_the_settings_are_read_through_their_pointer(self):
        out = self.play("""
            int func_L39_00500000(int n) {
                Settings *s = D_L39_00240100;
                s->teams[n] += 5;
                return s->teams[n] + D_L39_00240100->teams[n - 1] + D_L39_00240040[n];
            }
        """, ["ea TEAMS", "ea FLAGS"])
        self.assertEqual(out, [str(1014 + 1008 + 9)])

    def test_a_function_that_sets_the_settings_pointer_reads_them_too(self):
        out = self.play("""
            int func_L39_00500000(int n) {
                if (n < 0) { D_L39_00240100 = (Settings *)0x240000; }
                return D_L39_00240100->teams[n];
            }
        """, ["ea TEAMS"])
        self.assertEqual(out, ["1009"])

    def test_a_loop_up_to_an_enum_s_constant(self):
        out = self.play("""
            enum { PLAYERS = 8 };
            int func_L39_00500000(int n) {
                int i = 0, sum = 0;
                do { sum += D_L39_00240000[i]; } while (++i < PLAYERS);
                return sum;
            }
        """, ["ea SCORES", "bound"])
        self.assertEqual(out, ["55"])

    def test_an_access_has_its_own_table_s_edit_alone(self):
        # LIVES comes right behind SCORES: entry 0 of the one has the address of entry 8 of the other.
        out = self.play("""
            int func_L39_00500000(int n) { return D_L39_00240000[n] * 1000 + D_L39_00240020[n % 3]; }
        """, ["ea SCORES", "ea LIVES"])
        self.assertEqual(out, [str(10 * 1000 + 100)])

    def test_an_address_a_call_is_given_is_the_port_s(self):
        out = self.play("""
            void func_00100000(int *lives) { test_print(lives[0]); }
            int func_L39_00500000(int n) { func_00100000(&D_L39_00240020[n]); return 1; }
        """, ["arg LIVES r4"])
        self.assertEqual(out, ["109", "1"])

    def test_a_loop_counts_down_from_the_last_player(self):
        out = self.play("""
            int func_L39_00500000(int n) {
                int i, sum = 0;
                for (i = 7; i >= 0; i--) { sum += D_L39_00240000[i]; }
                for (i = 0; i < 8; i++) { sum += 1000; }
                return sum;
            }
        """, ["ea SCORES", "span"], "not bound\ti < 8")
        self.assertEqual(out, [str(55 + 8000)])

    def test_the_rows_name_what_no_table_s_address_tells(self):
        out = self.play("""
            int func_L39_00500000(int n) {
                unsigned char mine[8];
                int count = 3;
                D_L39_00240200[1][n] = 6;
                mine[n - 8] = 0;
                mine[n]++;
                count = count + 1;
                return count * 10000 + *(int *)(0x260000 + 0x20 + 4) * 1000 + mine[1];
            }
        """, ["value COUNT r2", "rowoff r2 r3", "scratch r3"], "value COUNT\tcount + 1\nscratch\tmine[n]")
        self.assertEqual(out, [str(104 * 10000 + 6000)])

    def test_what_a_step_reads_and_stores(self):
        out = self.play("""
            int func_L39_00500000(int n) { int kept = n; kept++; D_L39_00240000[0] = 0; return D_L39_00240000[0] + kept; }
        """, ["value COUNT r2"], "store COUNT\tkept++")
        self.assertEqual(out, ["110"])

    def test_bits_past_a_byte_s_are_kept(self):
        out = self.play("""
            int func_L39_00500000(int n) {
                unsigned char *bits = &D_L39_00240040[0];
                *(unsigned char *)0x250900 = 5;
                *bits = 1;
                *bits |= 1 << n;
                return ((*bits >> n) & 1) * 1000 + *(unsigned char *)0x250900;
            }
        """, ["value BITS_READ r2", "value BITS_WRITE r2"], "load BITS_READ\t*bits |= (1 << n)\n"
             "store BITS_WRITE\t*bits |= (1 << n)\nvalue BITS_READ\t*bits @ *bits >> n")
        self.assertEqual(out, ["1007"])

    def refused(self, c: str, sites: list[str], rows: str = "") -> str:
        errors = io.StringIO()
        with contextlib.redirect_stderr(errors), self.assertRaises((AssertionError, SystemExit)) as stop:
            self.play(c, sites, rows)
        return errors.getvalue() + str(stop.exception)

    def test_an_edit_with_no_place_in_the_c_stops_the_build(self):
        c = "int func_L39_00500000(int n) { return D_L39_00240000[n]; }"
        self.assertIn("no LIVES", self.refused(c, ["ea SCORES", "ea LIVES"]))
        self.assertIn("no bound", self.refused(c, ["ea SCORES", "bound"]))

    def test_an_index_before_the_table_s_first_entry_is_asked_about(self):
        # LIVES[n - 1] is worked out from the last entry of SCORES.
        c = "int func_L39_00500000(int n) { return D_L39_00240000[n] + D_L39_00240020[n - 1]; }"
        self.assertIn("can be in LIVES or SCORES", self.refused(c, ["ea SCORES", "ea LIVES"]))
        self.assertEqual(self.play(c, ["ea SCORES", "ea LIVES"], "ea LIVES\tD_L39_00240020[n - 1]"), [str(10 + 108)])

    def test_a_row_the_c_does_not_have_stops_the_build(self):
        said = self.refused("int func_L39_00500000(int n) { return D_L39_00240000[n]; }", ["ea SCORES"], "ea LIVES\tlives[n]")
        self.assertIn("is not in its C", said)


# What InTheC takes from Translate is run_program: its tests run in test_hostgen.py.
for _name in [n for n in dir(test_hostgen.Translate) if n.startswith("test_")]:
    if _name not in vars(InTheC):
        setattr(InTheC, _name, None)


if __name__ == "__main__":
    unittest.main()
