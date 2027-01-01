#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Tests pace.py's own logic: no game, no disc."""

import io
import json
import sys
import tempfile
import unittest
from contextlib import redirect_stdout
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import pace  # noqa: E402


def dump(ticks: int, between: int = 0, rate: float = 60.0) -> list[dict]:
    """A frame dump of TICKS ticks at RATE a second, with BETWEEN frames after each."""
    out = []
    step = 1 / rate / (between + 1)
    for tick in range(ticks):
        for n in range(between + 1):
            out.append({"tick": tick, "kind": "between" if n else "tick", "t": tick / rate + n * step,
                        "frame_ms": step * 1000, "game_ms": None if n else 2.0})
    return out


class Pace(unittest.TestCase):
    def test_the_speed_is_the_ticks_a_second(self):
        plain, fast = pace.measure(dump(600), 100), pace.measure(dump(600, 3), 100)
        self.assertAlmostEqual(plain["ticks_a_second"], 60)
        self.assertAlmostEqual(fast["ticks_a_second"], 60)
        self.assertAlmostEqual(fast["frames_a_second"], 240)
        self.assertEqual(plain["between"], 0)
        self.assertGreater(fast["between"], 1000)
        self.assertEqual(plain["game_ms"], 2.0)
        self.assertIsNone(pace.measure(dump(110), 100))

    def test_frame_times(self):
        frames = dump(200)
        frames[150]["frame_ms"] = 80.0
        p = pace.measure(frames, 0)
        self.assertEqual((p["worst_ms"], p["slow"], p["frames"]), (80.0, 1, 200))
        self.assertAlmostEqual(p["p99_ms"], 1000 / 60)

    def judged(self, **runs) -> list[str]:
        return pace.judge({k: {"status": "ok", "drift": None, **v} for k, v in runs.items()}, 60.0, 0.05)

    def test_the_same_speed_passes(self):
        self.assertEqual(self.judged(original={"pace": pace.measure(dump(600), 0)},
                                     unlimited={"pace": pace.measure(dump(600, 2), 0), "drift": (0.01, 5)}), [])

    def test_what_is_wrong_is_said(self):
        said = self.judged(original={"pace": None, "status": "crash"},
                           unlimited={"pace": pace.measure(dump(600, 0, 120), 0), "drift": (3.0, 120)})
        self.assertEqual(said, ["original: the run ended as crash", "original: too few ticks to measure",
                                "unlimited: 120.00 ticks a second, not 60", "unlimited: no frame was drawn between ticks",
                                "unlimited: the hero is 3.00 units off at frame 120"])

    def test_the_hero_is_compared_frame_by_frame(self):
        a = pace.hero_places([{"f": 1, "hp": [0, 0, 0]}, {"f": 2, "hp": [1, 0, 0]}, {"f": 2, "hp": [9, 0, 0], "k": 1},
                              {"f": 3}, {"f": 4, "hp": [None, 0, 0]}])
        self.assertEqual(a, {1: [0, 0, 0], 2: [1, 0, 0]})
        self.assertEqual(pace.drift(a, {1: [5, 0, 0], 2: [1, 2, 0]}, 2), (2.0, 2))
        self.assertIsNone(pace.drift(a, {}, 0))

    def test_the_runs_are_in_real_time_at_each_rate(self):
        calls = []

        def run(exe, data, levels, out, **options):
            calls.append(options)
            between = 0 if options["settings"]["frame_rate"] != "unlimited" else 2
            Path(options["env"]["OPENRAC_DEBUG_DUMP"]).write_text(
                "".join(json.dumps(f) + "\n" for f in dump(options["frames"], between)))
            (out / "trace.jsonl").write_text(
                "".join(json.dumps({"f": f, "hp": [f, 0, 0]}) + "\n" for f in range(options["frames"])))
            return mock.Mock(status="ok")

        with tempfile.TemporaryDirectory() as tmp, mock.patch.object(pace.hidden_run, "run", run), \
                redirect_stdout(io.StringIO()) as said:
            code = pace.main(["--exe", "x", "--data", "d", "--level", "4", "--out", tmp])
            self.assertIn("The game's speed is the same at every rate.", (Path(tmp) / "report.md").read_text())
        self.assertEqual(code, 0, said.getvalue())
        self.assertEqual([c["settings"]["frame_rate"] for c in calls], ["original", "60", "unlimited"])
        for c in calls:
            self.assertIsNone(c["env"]["OPENRAC_UNCAPPED"])
            self.assertEqual((c["args"], c["press"]), (["--level", "4"], "960:0:120:128:0"))


if __name__ == "__main__":
    unittest.main()
