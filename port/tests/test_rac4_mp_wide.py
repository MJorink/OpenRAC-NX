# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Deadlocked's room catalogue, without a game or a disc."""
import json
import re
import unittest
from pathlib import Path

GAME = Path(__file__).resolve().parents[1] / "game/rac4-ntsc"
WIDE = json.loads((GAME / "mp/wide.json").read_text())
EDITS = [line.split("\t") for line in (GAME / "mp/wide_c.tsv").read_text().splitlines()
         if line and not line.startswith("#")]


class Rooms(unittest.TestCase):
    def test_table_numbers(self):
        header = (GAME / "host/mp_wide.h").read_text()
        tables = re.findall(r"^    X\((\w+),", header, re.M)
        self.assertEqual(tables, list(WIDE["storage"]))
        specials = re.findall(r"^    WIDE_(\w+)", header, re.M)
        self.assertEqual(tables + specials, WIDE["tables"])

    def test_random_picks(self):
        # The spawn loop is named after its C in level 0. Its map copy is at 00624090.
        self.assertIn("bound", WIDE["functions"].get("func_L00_006FCB68", "").split("; "))
        # The two scans in 00541B68 are comparisons. The random pick is an argument.
        self.assertIn(["func_00541B68", "bound", "func_00472560(10)"], EDITS)
        self.assertIn(["func_00544548", "not bound", "j < 9"], EDITS)

    def test_who_owns_a_weapon(self):
        # Without these the weapons of players past the tenth have no owner: their shots hit nobody.
        for name in ("func_00510E28", "func_00510D50", "func_L01_003D8760", "func_L00_00599710"):
            self.assertIn("bound", WIDE["functions"].get(name, "").split("; "))
        # The records' ends, which a second match in the same room starts from.
        self.assertIn(["func_0015E7A8", "bound", "p + 10"], EDITS)
        self.assertIn(["func_0015F298", "bound", "record + 10"], EDITS)

    def test_weapon_picks(self):
        # j first scans heroes and then enumerates weapon IDs in three different loops.
        name = "func_L01_00590358"
        self.assertIn("bound", WIDE["functions"][name].split("; "))
        self.assertNotIn([name, "not bound", "j < 10"], EDITS)
        for width in (10, 11, 15, 17, 24):
            def limit(comparison):
                return 10 if [name, "not bound", comparison] in EDITS else width

            eligible = [j for j in range(2, 20) if j != limit("j == 10")
                        and (j <= limit("j > 10") or j == 15)]
            self.assertEqual(eligible, [2, 3, 4, 5, 6, 7, 8, 9, 15])

    def test_request_timer(self):
        name = "func_L00_005F0F58"
        self.assertIn("bound", WIDE["functions"][name].split("; "))
        self.assertNotIn([name, "not bound", "i < 10"], EDITS)
        self.assertIn([name, "not bound", "p->idle_frames < 10"], EDITS)

    def test_new_match(self):
        # The record reset counts down from the last index, outside a for initializer.
        self.assertIn(["func_0015E718", "bound", "i = 9"], EDITS)
        for name, column in (("func_0015E718", "NET_RECORDS"),
                             ("func_L00_0075C110", "NET_SAVED")):
            rules = WIDE["functions"][name].split("; ")
            self.assertIn("bound", rules)
            self.assertIn("ea " + column, rules)

    def test_kill_text(self):
        # 00541060 indexes the 26 variants from 00519958, independently of the players.
        for name, storage in WIDE["storage"].items():
            if name.startswith("COLOR_"):
                self.assertNotRegex(storage, "003DDA40|00397F60|00398218")

    def test_hud_order(self):
        self.assertEqual(WIDE["storage"]["HUD_ROWS"], "at 002F3414 12 10:41=002F9FD4")
        self.assertEqual(WIDE["storage"]["HUD_ORDER"], "at 002F348C 4 10:41=002FA04C")
        for name in ("func_00547670", "func_L00_006FEA60", "func_L41_00626338"):
            self.assertIn("bound", WIDE["functions"][name].split("; "))
        for name, index in (("func_00498DE8", "k"), ("func_00498FF0", "i")):
            self.assertIn([name, "ea HUD_ORDER", f"D_002F3408.ordered[{index} - 1]"], EDITS)

    def test_front_end(self):
        self.assertEqual(WIDE["functions"]["func_L99_00544408"], "bound")
        self.assertIn(["func_L99_00437C30", "ea HERO_LIST", "D_003365B8[n]"], EDITS)
        for name, clear in (("func_L00_007575D8", "func_0011A518"),
                            ("func_L41_00418CE8", "func_00453608")):
            self.assertIn("bound", WIDE["functions"][name].split("; "))
            self.assertIn([name, "value TEAM_SEEN", "seen"], EDITS)
            self.assertIn([name, "bound", f"{clear}(seen, 0, 10)"], EDITS)

    def test_teleport_lookup(self):
        hand = GAME / "hand"
        self.assertIn("func_0053C9F0\tgame_53C9F0.c", (hand / "overrides.tsv").read_text())
        for addr, slot in (("3DF780", "player_index"), ("3DF978", "index")):
            self.assertIn(f"func_L00_006EBFC0(moby, 0x100 + player->{slot})",
                          (hand / f"overlay_{addr}.c").read_text())
        send = (hand / "overlay_3DF440.c").read_text()
        self.assertIn("func_L01_006B4FC0(object, arg1 % 10, 0, -1)", send)
        self.assertIn("local0 = arg1;", send)

    def test_pad_storage(self):
        # Both kinds of pad use the same two banks per moby. Check all writers and readers.
        guest = (GAME.parents[1] / "runtime/include/openrac/guest.h").read_text()
        start, size = [int(v, 16) for v in re.findall(
            r"#define GUEST_PORT_LOW(?:_SIZE)? (0x\w+)u\b", guest)]
        votes = set()
        for addr in ("40F438", "40F880", "410110", "4109B8"):
            src = (GAME / f"hand/overlay_{addr}.c").read_text()
            rows = re.findall(r"\(u8 \*\)(0x\w+)\)\[.*?& (0x\w+)\) \* (0x\w+)", src)
            self.assertGreaterEqual(len(rows), 3)
            votes.update(rows)
        (layout,) = votes
        nodes, mask, stride = (int(v, 16) for v in layout)
        pads = set()
        for addr in ("3DEA10", "3DF5B8", "3DF608", "3DF978", "4B04F8"):
            src = (GAME / f"hand/overlay_{addr}.c").read_text()
            rows = re.findall(r"(0x\w+) \+ [^;]*?>> 8\) % (\d+)\) \* (\d+) "
                              r"\+ \w+ / 10 - 1\) << (\d+)", src)
            self.assertTrue(rows)
            self.assertEqual(len(rows), src.count(">> 8) %"))
            pads.update(rows)
        (layout,) = pads
        base, buckets, banks, shift = (int(v, 0) for v in layout)
        self.assertGreaterEqual(base, nodes + (mask + 1) * stride)
        self.assertGreaterEqual(1 << shift, 0x1EC)  # jump pad through slow[9]
        self.assertEqual(banks, 2)
        self.assertLessEqual(base + ((buckets * banks) << shift), start + size)


if __name__ == "__main__":
    unittest.main()
