#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Tests menus.py's own logic: no game, no disc."""

import io
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import menus  # noqa: E402


def line(frame: int, texts: list[str], mode: int = 0, level: int = 4) -> str:
    """A line of the menu log, as host/walk.c writes it."""
    state = f"{frame}\tmode={mode}\tlevel={level}\tprogram={level}\tloads=2\tpage=0\theld=0000"
    return state + "".join(f"\t{10 * i},20|{t}" for i, t in enumerate(texts)) + "\n"


class Walk(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)

    def log(self, pages: dict[int, tuple]) -> dict[int, dict]:
        """A log whose page changes at each of the frames given: (texts, mode)."""
        path = self.root / "menu.log"
        now = ([], 0)
        with path.open("w") as f:
            for frame in range(max(pages) + 60):
                now = pages.get(frame, now)
                f.write(line(frame, *now))
        return menus.read_log(path)

    def test_the_log_is_read_with_its_state_and_texts(self):
        log = self.log({0: (["SAVE", "a\\x7Cb"], 3)})
        self.assertEqual(log[5]["state"]["mode"], "3")
        self.assertEqual(log[5]["texts"], ["SAVE", "a\\x7Cb"])

    def test_every_route_has_a_name_of_its_own_and_checks_on_the_grid(self):
        every = menus.routes()
        self.assertEqual(len({r.name for r in every}), len(every))
        for r in every:
            press, checks = menus.timeline(r)
            self.assertEqual(len(checks), len(r.steps))
            self.assertTrue(all(frame % menus.GRID == 0 for _, frame in checks), r.name)
            self.assertEqual(len(press.split(",")), sum(s.press is not None for s in r.steps))
            # A hidden run is under a minute even at the game's own 60 frames a second.
            self.assertLess(checks[-1][1], 60 * 55, r.name)

    def test_the_brief_s_pages_are_walked(self):
        names = {r.name for r in menus.routes()}
        self.assertLessEqual({"title", "new-game", "load-saved", "options-save", "options-load", "pause", "options",
                              "title-settings"}, names)

    def test_a_page_that_prints_and_responds_passes(self):
        route = menus.Route("r", [menus.Step("menu", None, 20, expect=["OPTIONS"], changes=False),
                                  menus.Step("open", "cross", 40, expect=["SOUND"], absent=["OPTIONS"],
                                             state={"mode": "3"})], boot_wait=100)
        log = self.log({0: (["OPTIONS"], 0), 130: (["SOUND"], 3)})
        self.assertEqual([r["problems"] for r in menus.check(route, log, {}, "ok")], [[], []])

    def test_what_is_wrong_is_said(self):
        route = menus.Route("r", [menus.Step("menu", None, 20, expect=["OPTIONS"], changes=False),
                                  menus.Step("open", "cross", 40, expect=["SOUND"], absent=["OPTIONS"],
                                             state={"mode": "3"}),
                                  menus.Step("late", "down", 400)], boot_wait=100)
        log = self.log({0: (["OPTIONS", "(null)"], 0), 140: (["OPTIONS", "(null)"], 0)})
        menu, opened, late = menus.check(route, log, {}, "crash")
        self.assertEqual(menu["problems"], ["(null) printed"])
        self.assertEqual(opened["problems"], ["(null) printed", "'SOUND' not printed", "'OPTIONS' still printed",
                                              "mode is 0, not 3", "no change after cross"])
        self.assertIn("the run ended at 199 (crash)", late["problems"][0])

    def test_a_crash_after_the_last_check_fails_the_route(self):
        route = menus.Route("r", [menus.Step("menu", None, 20, changes=False)], boot_wait=20)
        [only] = menus.check(route, self.log({0: (["A"], 0)}), {}, "crash")
        self.assertEqual(only["problems"], ["the run: crash"])

    def test_aspects_print_the_same(self):
        same = [{"step": "a", "texts": ["X"], "problems": []}]
        other = [{"step": "a", "texts": ["X", "Y"], "problems": []}]
        self.assertEqual(menus.compare_aspects({"4:3": same, "16:9": same}), [])
        self.assertIn("(Y)", menus.compare_aspects({"4:3": same, "16:9": same, "21:9": other})[0])

    def test_a_walk_runs_hidden_with_its_own_card_and_reports(self):
        calls = []

        def run(exe, data, levels, out, **options):
            calls.append(options)
            Path(options["env"]["OPENRAC_RAC4_MENU_LOG"]).write_text(
                "".join(line(f, ["PRESS START"], 0) for f in range(options["frames"])))
            return mock.Mock(shots={}, status="ok")

        with mock.patch.object(menus.hidden_run, "run", run), redirect_stdout(io.StringIO()) as said:
            code = menus.main(["--exe", "x", "--data", "d", "--out", str(self.root / "out"), "--only",
                               "title,load-saved,pause"])
        self.assertEqual(code, 1)
        self.assertIn("load-saved: left out", said.getvalue())
        self.assertEqual([c["settings"]["aspect"] for c in calls], ["4:3", "16:9", "21:9", "32:9"] * 2)
        self.assertTrue(all(c["card"] is None for c in calls))
        self.assertNotIn("OPENRAC_RAC4_NEXT", calls[0]["env"])
        self.assertEqual(calls[4]["env"]["OPENRAC_RAC4_NEXT"], "60:4")
        text = (self.root / "out/report.md").read_text()
        self.assertIn("| title | 4:3 | left | 960 | ok |", text)
        self.assertIn("'SINGLE PLAYER' not printed", text)


if __name__ == "__main__":
    unittest.main()
