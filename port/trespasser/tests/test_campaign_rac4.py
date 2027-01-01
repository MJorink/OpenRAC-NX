# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Tests for rac4_campaign.py's all-down checks: levels 21, 25 and 35 end a fight when no hero is left. Each site's
condition, written here in the shape the level's code has, is edited, built and run for every set of fallen heroes.
No disc and no decompilation; what coop_extra_up answers in the game is rac4_coop_heroes_test's.

    python3 -m unittest port/trespasser/tests/test_campaign_rac4.py
"""
from __future__ import annotations

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))

from translator.csource import rac4_campaign  # noqa: E402
import test_hostgen  # noqa: E402

FIELD, CAST = "%s[%d]->health", "((Hero *)%s[%d])->health"

# Where a level keeps its hero list, and whether it is played online and by more than one.
STATION = ("D_003660F8", "D_0021E824", "D_0021E828")
CATHEDRAL = ("D_00363038", "D_0021E694", "D_0021E698")
CONTROL = ("D_00362C38", "D_0021E6D4", "D_0021E6D8")

BRANCHES = """if ({online} == 0 && {coop} == 1 && {second} <= 0.0f) {{ lost = 1; }}
        else if ({online} != 0 || {coop} != 1) {{ lost = 1; }}"""
NESTED = """if ({online} != 0) {{ lost = 1; }} else {{
            b = {coop};
            if (b == 1 && {second} <= {zero}) lost = 1;
            else if ({online} != 0 || b != 1) lost = 1;
        }}"""
JOINED = """if ({online} != 0 || ({coop} == 1 && {second} <= 0.0f)) lost = 1;
        else if ({online} != 0 || {coop} != 1) lost = 1;"""
KEPT = """if ({online} == 0 && (b = {coop}) == 1 && {second} <= 0.0f) {{ lost = 1; }}
        else if ({online} != 0 || b != 1) {{ lost = 1; }}"""

SITES = {
    21: [("L01_004E0558", STATION, FIELD, BRANCHES, "0.0f"), ("L01_004E2FD8", STATION, CAST, NESTED, "f20"),
         ("L01_00504D48", STATION, FIELD, BRANCHES, "0.0f"), ("L01_00506848", STATION, CAST, NESTED, "0.0f"),
         ("L01_00509890", STATION, CAST, BRANCHES, "0.0f"), ("L01_00509E68", STATION, CAST, BRANCHES, "0.0f")],
    25: [("L05_004D6DC0", CATHEDRAL, FIELD, BRANCHES, "0.0f"), ("L05_004DA3E0", CATHEDRAL, FIELD, JOINED, "0.0f")],
    35: [("L15_004D74D0", CONTROL, FIELD, KEPT, "0.0f")],
}

PROGRAM = """#include <stdio.h>
typedef int s32; typedef float f32; typedef unsigned char u8;
typedef struct {{ u8 pad[0x2E20]; f32 health; }} Hero;
static Hero store[4]; static {type} {heroes}[4]; static s32 {online}, {coop}, count;
int coop_extra_up(void) {{
    for (int i = 2; i < count; i++) if (store[i].health > 0.0f) return 1;
    return 0;
}}
static s32 over(void) {{
    s32 lost = 0, b = 0; f32 f20 = 0.0f; (void)b; (void)f20;
    if ({first} <= 0.0f) {{
        {check}
    }}
    return lost;
}}
int main(void) {{
    for (int i = 0; i < 4; i++) {heroes}[i] = ({type})&store[i];
    for (count = 1; count <= 4; count++) {{
        {coop} = count > 1;
        for (int down = 0; down < 1 << count; down++) {{
            for (int i = 0; i < 4; i++) store[i].health = down >> i & 1 ? 0.0f : 5.0f;
            printf("%d %d %d\\n", count, down, over());
        }}
    }}
    return 0;
}}
"""


@unittest.skipUnless(test_hostgen.have_compiler(), "needs Clang on a POSIX host")
class AllDown(unittest.TestCase):
    def lost(self, site, edited=True) -> dict[tuple[int, int], bool]:
        """{(heroes, mask of the fallen): whether the level's code takes the fight for lost}"""
        name, (heroes, online, coop), form, shape, zero = site
        check = shape.format(online=online, coop=coop, second=form % (heroes, 1), zero=zero)
        text = PROGRAM.format(heroes=heroes, online=online, coop=coop, first=form % (heroes, 0), check=check,
                              type="Hero *" if form is FIELD else "u8 *")
        if edited:
            text = rac4_campaign.redirect(rac4_campaign.path_for(name), text)
        with tempfile.TemporaryDirectory() as tmp:
            source, exe = Path(tmp) / "site.c", Path(tmp) / "site"
            source.write_text(text)
            subprocess.run(["clang", "-std=gnu11", str(source), "-o", str(exe)], check=True)
            lines = subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout.splitlines()
        return {(n, down): bool(lost) for n, down, lost in (map(int, line.split()) for line in lines)}

    def check(self, level: int) -> None:
        for site in SITES[level]:
            with self.subTest(site[0]):
                self.assertEqual(self.lost(site), {(n, down): down == (1 << n) - 1
                                                   for n in range(1, 5) for down in range(1 << n)})

    def test_dreadzone_station(self):
        self.check(21)

    def test_dark_cathedral(self):
        self.check(25)

    def test_control_level(self):
        self.check(35)

    def test_the_discs_code_ends_it_with_the_first_two(self):
        lost = self.lost(SITES[21][0], edited=False)
        self.assertTrue(lost[2, 0b11] and lost[4, 0b0011])

    def test_every_all_down_edit_is_here(self):
        named = {name for name, edits in rac4_campaign.EDITS.items() if any("coop_extra_up" in e[1] for e in edits)}
        self.assertEqual(named, {site[0] for sites in SITES.values() for site in sites})


if __name__ == "__main__":
    unittest.main()
