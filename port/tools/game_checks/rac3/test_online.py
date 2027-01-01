# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""online.py's presses and its verdict on a match (no game needed).

    python3 -m unittest discover -s port/tools/game_checks/rac3 -p test_online.py
"""
import argparse
import io
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

import menus
import online


class PressTest(unittest.TestCase):
    def test_frames_count_from_the_menu_and_buttons_have_names(self):
        self.assertEqual(online.presses("0:down,20:l1+r1:9", 100),
                         f"100:40:{menus.HOLD},120:c00:9")
        self.assertEqual(online.presses("", 100), "")

    def test_the_way_in_ends_at_the_online_menu_on_both_discs(self):
        for version in menus.TICKS:
            spec, menu = online.login(version)
            self.assertLess(int(spec.split(",")[-1].split(":")[0]), menu)


class MatchTest(unittest.TestCase):
    def test_control_uses_pipes_and_keeps_the_game_log_separate(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            args = argparse.Namespace(out=root, window_size="320x180", aspect="16:9", ask_rules=True,
                                      version="pal", exe=root / "game", data=root, shots=False,
                                      frames=200, timeout=10, env=[])
            process = Mock(stdin=io.BytesIO(), stdout=io.BytesIO())
            process.wait.return_value = 0
            drive = Mock()
            with patch.object(online.subprocess, "Popen", return_value=process) as launch, patch("builtins.print"):
                result = online.play("p00", "", args, 1, drive=drive)
            command, streams = launch.call_args.args[0], launch.call_args.kwargs
            self.assertIn("--control", command)
            self.assertEqual(streams["env"]["OPENRAC_PRESS"], online.login("pal")[0])
            self.assertEqual(streams["stdin"], subprocess.PIPE)
            self.assertEqual(streams["stdout"], subprocess.PIPE)
            self.assertEqual(Path(streams["stderr"].name), result["log"])
            drive.assert_called_once_with(process, result["log"])
            self.assertTrue(process.stdin.closed and process.stdout.closed)
            self.assertEqual(result["code"], 0)

    def verdict(self, text: str) -> bool:
        with tempfile.TemporaryDirectory() as temp:
            log = Path(temp) / "run.log"
            log.write_text(text)
            return online.in_match(log)

    def test_everyone_has_to_be_there_at_the_end(self):
        line = "[info] rac3: heroes gen=0 client=0 attached={} expected={} extra=0\n"
        self.assertTrue(self.verdict(line.format(1, 2) + line.format(2, 2)))
        self.assertFalse(self.verdict(line.format(2, 2) + line.format(1, 2)))
        self.assertFalse(self.verdict(line.format(1, 1)))
        self.assertFalse(self.verdict("no match\n"))


if __name__ == "__main__":
    unittest.main()
