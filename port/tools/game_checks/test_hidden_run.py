#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Tests hidden_run.py with a stand-in for the game: no disc, no window."""

import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hidden_run  # noqa: E402

# Traces every frame, "takes" the shots, writes to its card; --hang never ends, --fail ends with 3.
GAME = """#!{python}
import json, os, sys, time
a = sys.argv
frames = int(a[a.index("--frames") + 1])
every, prefix = os.environ["OPENRAC_SHOT"].split(":", 1)
assert os.environ["OPENRAC_HIDDEN"] and os.environ["SDL_AUDIO_DRIVER"] == "dummy"
assert "OPENRAC_MINE" not in os.environ
open(a[a.index("--cards") + 1] + "/written", "w").close()
with open(os.environ["OPENRAC_TRACE"], "w") as t:
    for f in range(frames):
        t.write(json.dumps({{"f": f}}) + "\\n")
        if f % int(every) == 0 and f >= int(os.environ["OPENRAC_SHOT_FROM"]):
            open(prefix + str(f) + ".png", "w").close()
if "--hang" in a:
    t = time.sleep(60)
sys.exit(3 if "--fail" in a else 0)
"""


class HiddenRun(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.exe = self.root / "openrac-game"
        self.exe.write_text(GAME.format(python=sys.executable))
        self.exe.chmod(0o755)
        if sys.platform == "win32":
            # Windows does not interpret the fake game's shebang.
            popen = hidden_run.subprocess.Popen

            def run_python(command, **kwargs):
                return popen([sys.executable, *command], **kwargs)

            patch = mock.patch.object(hidden_run.subprocess, "Popen", run_python)
            patch.start()
            self.addCleanup(patch.stop)
        for name, value in (("someone_plays", None), ("make_sheet", None)):
            patch = mock.patch.object(hidden_run, name, return_value=value)
            patch.start()
            self.addCleanup(patch.stop)

    def play(self, **more):
        return hidden_run.run(self.exe, self.root, None, self.root / "out", **more)

    def test_the_wanted_frames_are_kept(self):
        with mock.patch.dict("os.environ", {"OPENRAC_MINE": "1"}):
            result = self.play(frames=100, shots=[30, 75, 120], press="10:8:4")
        self.assertEqual(result.status, "ok")
        self.assertEqual(list(result.shots), [30, 75, 120])
        self.assertEqual(json.loads((self.root / "out/run.json").read_text())["press"], "10:8:4")

    def test_online_play_asks_no_public_server(self):
        for good in ("127.0.0.1:7170", "127.0.0.2:1", "localhost:7170", "192.168.1.87:7177"):
            self.assertEqual(hidden_run.local_server(good), good)
        for bad in ("hub.openrac.dev:7177", "8.8.8.8:1", "10.0.0.1:1", "192.169.0.1:1", "127.0.0.1", "127.0.0.1.org:1", ":1"):
            with self.assertRaises(SystemExit):
                self.play(env={"OPENRAC_SERVER": bad})
        seen = {}
        popen = hidden_run.subprocess.Popen

        def start(*args, **more):
            seen.update(more["env"])
            return popen(*args, **more)

        for given in (None, {"OPENRAC_SERVER": None}, {"OPENRAC_SERVER": ""}):
            with mock.patch.object(hidden_run.subprocess, "Popen", side_effect=start):
                self.play(frames=10, env=given)
            self.assertEqual(seen["OPENRAC_SERVER"], "127.0.0.1:1")

    def test_the_card_given_is_not_written_to(self):
        card = self.root / "mine"
        card.mkdir()
        (card / "save").write_text("s")
        self.play(frames=10, card=card)
        self.assertEqual([p.name for p in card.iterdir()], ["save"])
        self.assertTrue((self.root / "out/card/save").exists() and (self.root / "out/card/written").exists())

    def test_a_run_is_stopped_at_its_limit(self):
        result = self.play(frames=10, seconds=2, args=["--hang"])
        self.assertEqual(result.status, "stopped")
        self.assertLess(result.seconds, 10)

    def test_an_error_code_is_a_crash(self):
        result = self.play(frames=10, args=["--fail"])
        self.assertEqual((result.status, result.exit_code), ("crash", 3))

    def test_a_played_game_on_macos(self):
        listed = "  7 /bin/zsh\n  8 /A/Ratchet - Deadlocked (NTSC).app/Contents/MacOS/Ratchet - Deadlocked (NTSC)\n  9 /b/openrac-rac3-pal\n"
        for hidden, player in (({"8", "9"}, None), ({"8"}, 9), ({"9"}, 8)):
            def ps(*options, hidden=hidden):
                return listed if options[0] == "-axo" else "game --data" + " OPENRAC_HIDDEN=1" * (options[-1] in hidden)
            with mock.patch.object(hidden_run, "ps", ps):
                self.assertEqual(hidden_run.mac_player(), player)

    def test_no_run_while_someone_plays(self):
        with mock.patch.object(hidden_run, "someone_plays", return_value=7), self.assertRaises(SystemExit):
            self.play()


class Helpers(unittest.TestCase):
    @unittest.skipUnless(sys.platform == "win32", "Windows process list")
    def test_windows_player(self):
        for output, expected in ((b"1234\r\n", 1234), (b"", None)):
            with mock.patch.object(hidden_run.subprocess, "run", return_value=mock.Mock(stdout=output)):
                self.assertEqual(hidden_run.windows_player(), expected)

    def test_spacing(self):
        self.assertEqual(hidden_run.spacing([300, 420, 900]), 60)
        self.assertEqual(hidden_run.spacing([7, 9]), 1)

    def test_a_hidden_game_is_not_a_player(self):
        with tempfile.TemporaryDirectory() as folder:
            for pid, env in (("11", b"OPENRAC_HIDDEN=1\0"), ("12", b"HOME=/\0")):
                (Path(folder) / pid).mkdir()
                (Path(folder) / pid / "cmdline").write_bytes(b"/x/openrac-rac3-pal\0--window\0")
                (Path(folder) / pid / "environ").write_bytes(env)
            self.assertEqual(hidden_run.someone_plays(Path(folder)), 12)


if __name__ == "__main__":
    unittest.main()
