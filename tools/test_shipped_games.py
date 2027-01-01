# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""What a game needs before a launcher may carry it (games/*/game.json: "ship", and "unready" gone).
Taking "unready" out of a manifest is the one switch; what is still missing then fails here."""
import json
import re
import unittest
from pathlib import Path

import ci_scope
from openrac_common import games

ROOT = Path(__file__).resolve().parents[1]
ACTIONS = json.loads((ROOT / "launcher/actions.json").read_text(encoding="utf-8"))["versions"]


# (program, game, version) of each: ("rac3-pal", "rac3", "pal").
SHIPPED = [(program, *program.split("-", 1)) for program in games.shipped()]


class ShippedGames(unittest.TestCase):
    def test_each_has_its_program_and_its_icons(self):
        for program, _game, _version in SHIPPED:
            with self.subTest(program):
                for name in ("hostgen.json", "README.md", "icon.png", "icon-macos.png"):
                    self.assertTrue((ROOT / "port/game" / program / name).is_file(), name)

    def test_each_is_built_from_what_an_installer_may_carry(self):
        # A build with no disc leaves out what comes from the disc's assembly, and its calls do
        # nothing. asm_interface.json says what the disc's code told the translator, and what
        # "params_from_code" found there: without it a build with no disc drops those arguments.
        for program, _game, _version in SHIPPED:
            with self.subTest(program):
                config = json.loads((ROOT / "port/game" / program / "hostgen.json").read_text(encoding="utf-8"))
                asm = config.get("asm") or {}
                if asm.get("enabled") and (config.get("from_assembly") or asm.get("params_from_code")):
                    self.assertIn("interface", asm, "what the disc's code says is used, and no asm_interface.json")

    def test_each_plays_from_the_launcher_the_same_way(self):
        for program, game, version in SHIPPED:
            with self.subTest(program):
                listed = {a["id"]: a for a in ACTIONS[f"{game}/{version}"]}
                steps = ["disc-files", "port-build", "port-rebuild", "play"]
                # Size Matters draws its levels from the disc's own files: it has no extracted ones
                # to get ready, to edit or to put a pack over.
                if "--levels" in listed["play"]["args"]:
                    steps += ["port-levels", "play-edited", "overrides-add", "overrides-stack"]
                for step in steps:
                    self.assertIn(step, listed)
                    self.assertNotEqual(listed[step].get("state"), "planned", step)

    def test_each_disc_has_the_games_pc_features(self):
        # One path whatever the disc: the keyboard and mouse and the differences list name them all.
        manifest = ROOT / "port/game/common/keyboard_mouse/openrac-mod.json"
        keyboard = json.loads(manifest.read_text(encoding="utf-8"))["games"]
        for program, game, version in SHIPPED:
            with self.subTest(program):
                self.assertIn(version, keyboard[game])
                lists = json.loads((ROOT / f"port/game/{game}/differences.json").read_text(encoding="utf-8"))
                self.assertTrue([d for d in lists["differences"] if version in d["discs"]])

    def test_each_is_built_by_ci(self):
        linux, windows = (
            [part.strip() for part in re.search(r"PART: \[([^\]]*)\]", (ROOT / ".crow" / name).read_text(
                encoding="utf-8")).group(1).split(",")] for name in ("port-linux.yaml", "port-windows.yaml"))
        self.assertEqual(windows, list(ci_scope.WINDOWS_PARTS))
        for program, game, _version in SHIPPED:
            with self.subTest(program):
                self.assertIn(program, linux)
                self.assertTrue(any(p.startswith(f"{game}-") for p in ci_scope.windows_parts(None)), "no Windows part")

    def test_a_game_that_is_not_ready_says_why_and_ships_nothing(self):
        for game in games.load_all():
            if "unready" in game:
                self.assertTrue(game["unready"].strip().endswith("."), game["id"])
                self.assertFalse([p for p in games.shipped() if p.startswith(f"{game['id']}-")])
            for name, version in game["versions"].items():
                if "unready" in version:
                    self.assertTrue(version["unready"].strip().endswith("."), f"{game['id']} {name}")
                    self.assertNotIn(f"{game['id']}-{name}", games.shipped())


if __name__ == "__main__":
    unittest.main()
