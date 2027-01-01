#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Tests coop_rows.py on small units written as hostgen writes them.

Run with python3 -m unittest discover -s port/trespasser/tests -p test_coop_rows.py.
"""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.checks import coop_rows  # noqa: E402

ROW = """
void {name}(int arg0)
{{
    (GREF(s32, ((gaddr)({table}) + (gaddr)((arg0 * {size})) * (gaddr)sizeof(u8))) = (s32)(2));
}}
"""
NEXT = """
void {name}(void)
{{
    (GREF(s32, OPENRAC_DATA({table})) = (s32)(0));
}}
"""


def places(**units: str) -> set[tuple[str, str, str]]:
    with tempfile.TemporaryDirectory() as folder:
        read = []
        for name, text in units.items():
            path = Path(folder) / f"{name}.c"
            path.write_text(text, encoding="utf-8")
            read.append(coop_rows.read(path))
        return set(coop_rows.places_of(read))


class CoopRowsTests(unittest.TestCase):
    def test_another_table_after_the_second_row(self):
        row = ROW.format(name="func_004AD868", table="OPENRAC_DATA(0x003091A0u)", size=80)
        found = {("func_004AD868", "two", "003091A0")}
        self.assertEqual(places(_a=row, _b=NEXT.format(name="func_1", table="0x00309240u")), found)
        self.assertEqual(places(_a=row, _b=NEXT.format(name="func_1", table="0x003092E0u")), set())
        self.assertEqual(places(_a=row, _b=NEXT.format(name="func_1", table="0x003091C0u")), set())

    def test_the_levels_own_copy_of_a_widened_one(self):
        table = "openrac_data_in_copy(0, 0x006356E8u, 32u, openrac_self_, 0x0030EFA0u)"
        found = {("func_L00_006356E8", "twin", "0030EFA0")}
        self.assertEqual(places(L00_006356E8=ROW.format(name="func_L00_006356E8", table=table, size=80)), found)
        self.assertEqual(places(L00_006356E8=ROW.format(name="func_L00_006356E8", table=table, size=84)), set())

    def test_the_ports_rows_are_wide_enough(self):
        wide = """
void func_L00_006356E8(int arg0)
{
    (GREF(s32, ((gaddr)(game_coop_bolt_row((gaddr)(OPENRAC_LDATA(0, 0x0030EFA0u)), (int)(arg0))))) = (s32)(2));
}
"""
        self.assertEqual(places(L00_006356E8=wide), set())

    def test_a_records_bytes(self):
        text = """
struct openrac_td_Row {
    s32 state;
    u8 rest[8];
};
typedef struct openrac_td_Row Row;
""" + ROW.format(name="func_1", table="OPENRAC_DATA(0x00300000u)", size=1).replace("sizeof(u8)", "sizeof(Row)")
        after = NEXT.format(name="func_2", table="0x00300018u")
        self.assertEqual(places(_a=text, _b=after), {("func_1", "two", "00300000")})


if __name__ == "__main__":
    unittest.main()
