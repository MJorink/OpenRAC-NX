# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Check the profile walk's boot presses and isolated process without starting a game."""

import argparse
import io
import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import menus
import profile_walk


class ProfileWalkTest(unittest.TestCase):
    def test_stops_after_network_choice(self):
        for version in menus.TICKS:
            route = next(r for r in menus.routes(version) if r.name == "mp-hub")
            timeline = menus.press_spec(route)[1]
            network = next(start for step, start, _ in timeline if step.name == "login and city picker")
            self.assertEqual(profile_walk.boot(version).split(",")[-1], f"{network}:4000:{menus.HOLD}")

    def run_walk(self, pages, exit_code=0, lines=()):
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            args = argparse.Namespace(exe=folder / "game", data=folder / "data", play_signed=folder / "example",
                                      hub=7177, version="pal")
            with patch("subprocess.Popen") as launch, patch("sys.stdout", new_callable=io.StringIO) as output:
                process = launch.return_value.__enter__.return_value
                process.stdout = ["ignored private output", *(f"[info] profile walk [{page}]" for page in pages), *lines]
                process.wait.return_value = exit_code
                result = profile_walk.walk(args, folder)
                self.output = output.getvalue()
                self.assertNotIn("private", self.output)
                self.assertNotIn("--frames", launch.call_args.args[0])
                return result, launch.call_args.kwargs["env"]

    def test_only_a_disposable_profile(self):
        with patch.dict(os.environ, OPENRAC_RAC3_PROFILE="Skip", SIGNED_NAME="Saved", OPENRAC_SHOT="on",
                        OPENRAC_RAC3_MENU_LOG="on", OPENRAC_SERVER="other"):
            passed, env = self.run_walk(profile_walk.PAGES)
        self.assertTrue(passed)
        self.assertEqual(env["SIGNED_NAME"], "")
        self.assertRegex(env["SIGNED_WALK"], r"^Q[0-9]{8}$")
        self.assertEqual(env["OPENRAC_SERVER"], "127.0.0.1:7177")
        for key in ("OPENRAC_SHOT", "OPENRAC_RAC3_MENU_LOG", "OPENRAC_RAC3_PROFILE"):
            self.assertNotIn(key, env)

    def test_timeout_reports_the_disc_popup_without_game_text(self):
        passed, _ = self.run_walk(profile_walk.PAGES[:4], 2, [
            "[info] profile view [your code]",
            "[info] profile view [login]",
            "[warning] rac3: online: no answer to stats request 6",
            "[info] profile disc [screen=36 accept=0 lobby=1 hub=1 cities=1 stats=0]",
            "[info] profile view [private]",
            "[info] profile disc [screen=36 accept=0 lobby=1 hub=1 cities=1 stats=0] private",
            "play_signed: timed out waiting for online",
        ])
        self.assertFalse(passed)
        self.assertIn("waiting for online", self.output)
        self.assertIn("login", self.output)
        self.assertIn("city picker", self.output)
        self.assertIn("hub signed in", self.output)
        self.assertIn("stats idle", self.output)
        self.assertIn("Career data timed out 1 time", self.output)

    def test_older_game_only_reports_milestones(self):
        passed, _ = self.run_walk(profile_walk.PAGES[:4], 2)
        self.assertFalse(passed)
        self.assertIn("Last milestone was code", self.output)
        self.assertIn("waiting for online", self.output)
        self.assertNotIn("before the profile box", self.output)

    def test_wrong_identity_is_reported_without_the_name(self):
        passed, _ = self.run_walk(profile_walk.PAGES[:4], 2, [
            "[info] profile view [online name mismatch]",
            "play_signed: timed out waiting for online",
        ])
        self.assertFalse(passed)
        self.assertIn("online name mismatch", self.output)

    def test_must_restore_and_exit_cleanly(self):
        self.assertFalse(self.run_walk(profile_walk.PAGES[:-1])[0])
        self.assertFalse(self.run_walk(["restored"])[0])
        self.assertFalse(self.run_walk(profile_walk.PAGES, 1)[0])
