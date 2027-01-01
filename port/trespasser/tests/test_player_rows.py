#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Tests player_rows.py on small units written as hostgen writes them.

Run with python3 -m unittest discover -s port/trespasser/tests -p test_player_rows.py.
"""
import contextlib
import io
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.checks import player_rows  # noqa: E402

HERO = """
struct openrac_td_Hero {
    u8 pad0[12048];
    s32 slot;
    s32 team;
};
typedef struct openrac_td_Hero Hero;
struct openrac_td_Vars {
    s32 kind;
    u8 votes[10];
};
typedef struct openrac_td_Vars Vars;
"""
TABLE = """
void func_00400000(gaddr hero)
{
    s32 slot = (s32)((((Hero *)G(hero))->slot));
    (GREF(s32, ((gaddr)(OPENRAC_DATA(0x00327B40u)) + (gaddr)(slot) * (gaddr)sizeof(s32))) = (s32)(1));
}
"""


def places(**units: str) -> set[tuple[str, str, str]]:
    with tempfile.TemporaryDirectory() as folder:
        functions = []
        for name, text in units.items():
            path = Path(folder) / f"{name}.c"
            path.write_text(HERO + text, encoding="utf-8")
            functions += player_rows.read_unit(path)
        return set(player_rows.places_of(functions))


class Rows(unittest.TestCase):
    def test_a_table_by_the_slot(self):
        self.assertEqual(places(a=TABLE), {("func_00400000", "row", "00327B40")})

    def test_the_ports_rows_are_none(self):
        wide = TABLE.replace("GREF(s32, ((gaddr)", "GREF(s32, rac4_mp_wide_address(((gaddr)").replace("sizeof(s32)))", "sizeof(s32)), 110))")
        self.assertIn("rac4_mp_wide_address", wide)
        self.assertEqual(places(a=wide), set())

    def test_a_slot_is_followed_into_what_it_is_handed_to(self):
        self.assertEqual(places(a="""
            int func_00400100(int index)
            {
                return (int)(GREF(s32, ((gaddr)(OPENRAC_DATA(0x003284A0u)) + (gaddr)((index * 4)) * (gaddr)sizeof(s32))));
            }
            """.replace("\n            ", "\n"), b="""
            void func_00400200(gaddr hero)
            {
                ((s32)(func_00400100((int)((((Hero *)G(hero))->slot)))));
            }
            """.replace("\n            ", "\n")), {("func_00400100", "row", "003284A0")})

    def test_an_array_of_ten_in_an_object(self):
        self.assertEqual(places(a="""
void func_00400300(gaddr hero, gaddr vars)
{
    (GREF(u8, ((gaddr)(((gaddr)(vars) + (gaddr)offsetof(Vars, votes))) + (gaddr)((((Hero *)G(hero))->team)) * (gaddr)sizeof(u8))) = (u8)(1));
}
"""), {("func_00400300", "member", "votes")})

    def test_another_index_is_none(self):
        self.assertEqual(places(a=TABLE.replace("->slot", "->pad0[4]")), set())


class Counts(unittest.TestCase):
    LOOP = """
void func_00400400(void)
{
    s32 i = 0;
    for ((i = (s32)(0)); (i < 10); (i++))
    {
        func_00400500((int)(i));
    }
}
"""

    def test_a_loop_of_ten(self):
        self.assertEqual(places(a=self.LOOP), {("func_00400400", "count", "1")})

    def test_a_count_down_and_a_constant(self):
        self.assertEqual(places(a=self.LOOP.replace("i = (s32)(0)", "i = (s32)(9)").replace("i < 10", "i >= 0").replace("i++", "i--")),
                         {("func_00400400", "count", "1")})
        named = "enum Slots { FIRST, PLAYER_SLOT_COUNT = 10 };\n" + self.LOOP.replace("i < 10", "i < PLAYER_SLOT_COUNT")
        self.assertEqual(places(a=named), {("func_00400400", "count", "1")})

    def test_the_rooms_bound_is_none(self):
        self.assertEqual(places(a=self.LOOP.replace("i < 10", "i < (int)rac4_mp_wide_bound(10)")), set())
        self.assertEqual(places(a=self.LOOP.replace("i < 10", "i < 12")), set())

    def test_a_slot_compared_with_ten(self):
        self.assertEqual(places(a="""
int func_00400600(gaddr record, int slot)
{
    u32 k = (u32)((((u32)(slot)) & ((u32)(255))));
    if ((k >= ((u32)(10))))
    {
        return (int)(0);
    }
    return (int)(1);
}
""", b="""
void func_00400700(gaddr hero)
{
    func_00400600((gaddr)(hero), (int)((((Hero *)G(hero))->slot)));
}
"""), {("func_00400600", "slot", "1")})


class Check(unittest.TestCase):
    def run_on(self, allow: str) -> tuple[int, str]:
        with tempfile.TemporaryDirectory() as folder:
            gen = Path(folder)
            (gen / "game").mkdir()
            (gen / "functions.c").write_text('static const openrac_fn_entry k_exe[] = {\n    {0x00400000u, f, "func_00400000"},\n};\n')
            (gen / "game" / "00400000.c").write_text(HERO + TABLE)
            (gen / "game" / "00400400.c").write_text(HERO + Counts.LOOP)  # of no program that is asked for
            (gen / "allow.tsv").write_text(allow)
            out = io.StringIO()
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()):
                code = player_rows.main([folder, "--allow", str(gen / "allow.tsv"), "--jobs", "1"])
            return code, out.getvalue()

    def test_a_new_place_fails(self):
        code, out = self.run_on("# nothing\n")
        self.assertEqual(code, 1)
        self.assertIn("func_00400000\trow\t00327B40", out)

    def test_a_place_with_a_reason_does_not(self):
        self.assertEqual(self.run_on("func_00400000\trow\t00327B40\ta reason\n"), (0, ""))

    def test_a_row_whose_place_is_gone_fails(self):
        code, out = self.run_on("func_00400000\trow\t00327B40\ta reason\nfunc_00400000\tcount\t1\ta reason\n")
        self.assertEqual(code, 1)
        self.assertIn("not in the C any more", out)


if __name__ == "__main__":
    unittest.main()
