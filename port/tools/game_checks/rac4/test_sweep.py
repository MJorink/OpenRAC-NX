#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Tests sweep.py's own logic: no game, no disc."""

import io
import json
import os
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sweep  # noqa: E402

REPORT = """==== OpenRAC crash report ====
Reason:   access (SIGSEGV) at host address 0x7FFC2D140FF8
Kind:     fault

Backtrace (the newest call first):
/x/openrac-rac4-ntsc(+0x9010) [0x55eee73f8deb]
/usr/lib/libc.so.6(+0x3e6f0) [0x7efe4443e6f0]
/x/openrac-rac4-ntsc(+0x1010) [0x55eee6880545]
/x/openrac-rac4-ntsc(+0x2020) [0x55eee62c4504]
/x/openrac-rac4-ntsc(+0x2020) [0x55eee62c4504]
/x/openrac-rac4-ntsc(+0x3000) [0x55eee62c4504]
(the program is loaded at 0x55EEE484A000)
"""
SYMBOLS = "\n".join(("0000000000001000 T leaf", "0000000000002000 t middle(int, char)", "0000000000003000 T after",
                     "0000000000009000 T handler", "0000000000001008 d data", "                 U outside"))


def result(**given) -> dict:
    """A run's result with nothing wrong, but for what is GIVEN."""
    return {"case": "4:0:safe:1", "level": 4, "mission": 0, "way": "safe", "seed": 1, "outcome": "ok", "exit": 0,
            "growth_mb": 0, "flat": [], "reached": 90, "control": 200, "last": 4799, "moved": 50.0,
            "lines": {}} | given


class Cases(unittest.TestCase):
    def test_a_case_s_text_names_the_same_case(self):
        for case in (sweep.Case(4, 3, "safe", 7), sweep.Case(41, -1, "mortal", 1), sweep.Case(0, -1, "safe", 2)):
            self.assertEqual(sweep.read_case(case.text), case)

    def test_a_level_s_missions_are_the_rows_in_use_and_the_flights_are_left_out(self):
        with tempfile.TemporaryDirectory() as folder:
            for name in ("level_04", "level_24", "level_41", "level_95"):
                (Path(folder) / name).mkdir()
            found = sweep.missions(Path(folder))
        self.assertEqual(found, {4: [0, 1, 2, 3, 5, 6], 24: [0, 1, 2, 3, 5, 6], 41: []})
        self.assertEqual(sweep.chosen("4:3,4:4,40-50", found), [(4, 3), (41, -1)])
        self.assertEqual(len(sweep.chosen("", found)), 13)


class Player(unittest.TestCase):
    def test_the_same_case_is_the_same_pad_and_another_seed_is_not(self):
        case = sweep.Case(4, 0, "safe", 1)
        self.assertEqual(sweep.pad(case, 4800), sweep.pad(case, 4800))
        self.assertNotEqual(sweep.pad(case, 4800), sweep.pad(sweep.Case(4, 0, "safe", 2), 4800))
        self.assertNotEqual(sweep.pad(case, 4800), sweep.pad(case, 4800, 1))

    def test_every_entry_is_one_the_port_reads_and_every_button_comes(self):
        held = 0
        for seed in range(4):
            for entry in sweep.pad(sweep.Case(4, 0, "safe", seed), 4800).split(","):
                self.assertRegex(entry, r"^\d+:[0-9a-f]+:\d+(:\d+:\d+:\d+:\d+)?$")
                held |= int(entry.split(":")[1], 16)
        # All but Select, L3 and R3.
        self.assertEqual(held, 0xFFFF & ~0x7)

    def test_the_front_end_waits_for_the_title(self):
        first = sweep.pad(sweep.Case(0, -1, "safe", 1), 4800).split(",")[0]
        self.assertEqual(first, f"{sweep.MENU_PRESS}:8:4")

    def test_the_passes_differ_in_what_keeps_him_alive(self):
        safe = sweep.environment(sweep.Case(4, 2, "safe", 1), 4800)
        mortal = sweep.environment(sweep.Case(24, 2, "mortal", 1), 4800, "shots")
        self.assertEqual(safe["OPENRAC_RAC4_NEXT"], "60:4:2")
        self.assertIn("OPENRAC_INVINCIBLE", safe)
        self.assertNotIn("OPENRAC_INVINCIBLE", mortal)
        self.assertIn("OPENRAC_TELEPORT", mortal)
        self.assertIn("OPENRAC_PRESS2", mortal)
        self.assertEqual(mortal["OPENRAC_NO_RENDER"], "shots")
        self.assertNotIn("OPENRAC_NO_RENDER", safe)
        self.assertNotIn("OPENRAC_PRESS2", safe)

    def test_the_first_level_s_mission_is_asked_for_again_after_its_lesson(self):
        self.assertEqual(sweep.environment(sweep.Case(1, 3, "safe", 1), 4800)["OPENRAC_RAC4_NEXT"], "60:1:3,1000:1:3")

    def test_a_trip_goes_through_several_levels_in_use(self):
        case = sweep.Case(22, -1, "trip", 1)
        stops = sweep.trip(case)
        env = sweep.environment(case, 6000)
        self.assertEqual((len(stops), stops[0][0]), (sweep.TRIP, 22))
        for level, mission in stops:
            self.assertIn(mission, sweep.MISSIONS[level - 20 if level > 20 else level])
        entries = env["OPENRAC_RAC4_NEXT"].split(",")
        self.assertEqual(entries[1], f"{60 + sweep.STAY}:{stops[1][0]}:{stops[1][1]}")
        self.assertIn("OPENRAC_PRESS2", env)

    def test_a_map_is_a_match_started_through_the_menus_by_every_pad(self):
        case = sweep.Case(64, -1, "safe", 1)
        players = sweep.match(case)[0]
        env = sweep.environment(case, sweep.MATCH_FRAMES)
        self.assertIn(players, (3, 4))
        self.assertNotIn("OPENRAC_RAC4_NEXT", env)
        self.assertEqual([f"OPENRAC_PRESS{n}" in env for n in (2, 3, 4)], [n <= players for n in (2, 3, 4)])
        self.assertEqual(sweep.match(sweep.Case(44, -1, "safe", 1))[0], 2)

        def readies(player):
            script = sweep.Pad(None, 0)
            script.to_match(2, 1, 3, player)
            return [e for e in script.entries if e.split(":")[1] == f"{sweep.mask('cross'):x}"], script.at

        (first, end), (second, other_end) = readies(0), readies(1)
        self.assertEqual(end, other_end)
        self.assertEqual(len(second), 1)
        self.assertEqual(second[0], first[-2])


class Faults(unittest.TestCase):
    def test_a_report_s_calls_are_named_without_the_handler(self):
        names = sweep.named(REPORT, "openrac-rac4-ntsc", sweep.Symbols(SYMBOLS))
        # The last call's offset is the end of the call in the function before.
        self.assertEqual(names, ["leaf", "middle"])
        self.assertEqual(sweep.fault_key("crash", sweep.reason(REPORT), names), "crash: leaf < middle")

    def test_the_same_reason_at_another_address_is_the_same(self):
        self.assertEqual(sweep.reason(REPORT), sweep.reason(REPORT.replace("0x7FFC2D140FF8", "0x7FF000000008")))
        self.assertEqual(sweep.fault_key("hang", "exit 4", []), "hang: exit 4")

    def test_outcomes(self):
        self.assertEqual(sweep.outcome("crash", 4, True, False), "hang")
        self.assertEqual(sweep.outcome("crash", 3, True, False), "crash")
        self.assertEqual(sweep.outcome("stopped", -15, False, False), "slow")
        self.assertEqual(sweep.outcome("ended", 0, False, False), "ended")
        self.assertEqual(sweep.outcome("ended", 0, False, True), "ok")
        self.assertEqual(sweep.outcome("crash", -9, False, False), "killed")
        self.assertEqual(sweep.outcome("stopped", -9, False, False), "slow")
        self.assertEqual(sweep.outcome("ended", 0, False, False, starved=True), "killed")
        self.assertEqual(sweep.outcome("crash", 3, True, False, starved=True), "crash")
        self.assertEqual(sweep.ran("[info] 4800 frames, 187 a second\n"), 4800)

    def test_lines_that_differ_in_numbers_count_together(self):
        lines = sweep.worth_lines("[warning] no image 12\n[warning] no image 13\n[info] fine\n"
                                  "  +12 us [main] failed\n==== OpenRAC crash report ====\n[error] later\n")
        self.assertEqual(lines, {"[warning] no image #": 2})


class Reports(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)

    def test_the_trace_tells_control_the_way_and_the_split_copy(self):
        path = self.root / "trace.jsonl"
        rows = [{"f": 1, "c": None, "lv": -1, "m": 6}, {"f": 2, "c": 0, "lv": 4, "m": 0, "hp": [0, 0, 0], "hs": 1},
                {"f": 3, "c": 1, "lv": 4, "m": 0, "hp": [3, 0, 0], "hs": 2},
                {"f": 4, "c": 2, "lv": 4, "m": 0, "hp": [90, 0, 0], "hs": 2}, {"f": 5, "c": None, "lv": 1, "m": 6}]
        path.write_text("".join(json.dumps(r) + "\n" for r in rows) + '{"f":6,')
        for level in (4, 24):
            way = sweep.followed(path, level)
            self.assertEqual((way["reached"], way["control"], way["left"], way["last"], way["moved"], way["states"]),
                             (2, 2, 5, 5, 3.0, 2))
            self.assertEqual(way["of_frame"][2], sweep.PLAY)
            self.assertEqual(way["of_frame"][1], -1)

    def test_memory_growth_is_the_second_half_s(self):
        self.assertEqual(sweep.memory_growth([100, 600, 1000, 1000, 1000, 1000, 1000, 1000]), 0)
        self.assertEqual(sweep.memory_growth([1000] * 8 + [1000, 1100, 1200, 1300, 1400, 1500, 1600, 1700]), 600)

    def test_a_run_without_a_fault_can_be_worth_a_look(self):
        self.assertEqual(sweep.looks(result()), [])
        self.assertEqual(sweep.looks(result(moved=0.0)), ["the hero never moved"])
        self.assertEqual(sweep.looks(result(reached=None)), ["the level never came"])
        self.assertEqual(len(sweep.looks(result(flat=[1, 2], growth_mb=900))), 2)

    def test_the_table_shows_a_mission_s_worst_run_and_faults_are_grouped(self):
        runs = [result(), result(mission=2, outcome="crash", exit=3, last=300, case="4:2:safe:1"),
                result(mission=2, seed=2, case="4:2:safe:2"),
                result(mission=11, outcome="crash", exit=3, last=200, case="4:11:safe:1")]
        for i, r in enumerate(runs):
            (self.root / str(i)).mkdir()
            (self.root / str(i) / "result.json").write_text(json.dumps(r))
            if r["outcome"] == "crash":
                (self.root / str(i) / "crash.txt").write_text(REPORT)
        with redirect_stdout(io.StringIO()), \
                mock.patch.object(sweep.Symbols, "of", return_value=sweep.Symbols(SYMBOLS)):
            self.assertEqual(sweep.write_reports(self.root, Path("openrac-rac4-ntsc")), 1)
        self.assertIn("    4 safe    . C         C\n", (self.root / "table.txt").read_text())
        row = (self.root / "faults.tsv").read_text().splitlines()[1].split("\t")
        self.assertEqual((row[0], row[1], row[3], row[5]), ("2", "crash: leaf < middle", "4:11:safe:1", "4:11 4:2"))

    def test_a_run_ended_for_want_of_memory_is_counted_and_played_again(self):
        events, kept = self.root / "memory.events", self.root / "result.json"
        events.write_text("low 0\noom 3\noom_kill 2\noom_group_kill 0\n")
        self.assertEqual(sweep.out_of_memory(events), 2)
        self.assertEqual(sweep.out_of_memory(self.root / "none"), 0)
        self.assertFalse(sweep.finished(kept))
        kept.write_text(json.dumps(result(outcome="killed")))
        self.assertFalse(sweep.finished(kept))
        kept.write_text(json.dumps(result()))
        self.assertTrue(sweep.finished(kept))

    def test_a_process_s_memory_is_read_where_there_is_one(self):
        self.assertGreaterEqual(sweep.resident(os.getpid()), 0)
        self.assertEqual(sweep.resident(2**30), 0)


if __name__ == "__main__":
    unittest.main()
