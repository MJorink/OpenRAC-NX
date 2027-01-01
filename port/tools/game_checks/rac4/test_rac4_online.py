#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Tests online.py's numbers: no game, no disc, no server."""

import importlib.util
import math
import unittest
from pathlib import Path

# By its path: Up Your Arsenal's check has the same name.
SPEC = importlib.util.spec_from_file_location("rac4_online", Path(__file__).resolve().parent / "online.py")
online = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(online)


def circle(t: float) -> tuple[float, float, float]:
    return 10 * math.cos(t / 700), 10 * math.sin(t / 700), 1.0


def log(me: int, late: dict[int, int], members: int = 2, phase: int = 6, stuck: int = -1) -> str:
    """A console's lines: every client's hero on a circle, LATE ms behind."""
    lines = [f"mp-probe link=4 ended=0 match={phase} trouble=0 reason=0 members={members} me={me} host=0"]
    for t in range(5000, 15000, 50):
        for client, ms in late.items():
            x, y, z = circle(0 if client == stuck else t - ms)
            lines.append(f"mp-probe see t={t} slot={client} client={client} state=0 {x:.2f} {y:.2f} {z:.2f} hp=50")
    return "\n".join(lines)


def clock(rate: int) -> str:
    """A match of 20 seconds at RATE ticks a second, after a level that ran twice as fast."""
    look = "mp-probe traffic t=1 stream 0 0 datagrams 0 0 packets 0 0 wanted 00000000 ticks {} at {} ms"
    return "\n".join([look.format(900 + i * 120, i * 1000) for i in range(5)] +
                     [look.format(i * rate, 9000 + i * 1000) for i in range(20)])


class Numbers(unittest.TestCase):
    def test_finds_the_delay(self):
        views = [online.View(log(0, {0: 0, 1: 120})), online.View(log(1, {0: 200, 1: 0}))]
        pairs, wrong = online.judge(views, False)
        self.assertEqual(wrong, [])
        self.assertEqual([(p["viewer"], p["hero"], p["late"]) for p in pairs], [(1, 2, 120), (2, 1, 200)])
        self.assertLess(max(p["off"] for p in pairs), 0.05)
        self.assertEqual(pairs[0]["still"], 0)

    def test_a_hero_that_stands_still_fails(self):
        views = [online.View(log(0, {0: 0, 1: 0}, stuck=1)), online.View(log(1, {0: 0, 1: 0}))]
        self.assertEqual(online.judge(views, False)[1], ["console 1 never saw the hero of console 2 run"])

    def test_missing_players_and_no_match(self):
        self.assertIn("1 of 2 players", online.judge([online.View(log(0, {}, members=1))] * 2, False)[1][0])
        staging = [online.View(log(i, {}, phase=4)) for i in range(2)]
        self.assertIn("never in the match", online.judge(staging, False)[1][0])
        self.assertEqual(online.judge(staging, True), ([], []))

    def test_a_crowd(self):
        dying = "".join(f"mp-probe see t={t} slot=1 client=1 state=0 1 2 3 hp={hp}\n" for t, hp in ((1, 50), (2, 0)))
        views = [online.View(log(0, {0: 0, 1: 120})), online.View(log(1, {0: 200, 1: 0}) + "\n" + dying)]
        said = online.crowd(views, online.judge(views, False)[0], [clock(60), clock(48)])
        self.assertIn("2 views: late 160 ms, at most 200;", said)
        self.assertIn("1 deaths; 1 of them not seen on another console", said)
        self.assertIn("ticks a second: 54.0, from 48.0 to 60.0", said)

    def test_traffic(self):
        text = ("mp-probe traffic t=1000 stream 100 200 datagrams 1000 3000 packets 10 30 wanted 00000000\n"
                "mp-probe traffic t=3000 stream 300 600 datagrams 5000 9000 packets 70 90 wanted 00000002\n")
        self.assertEqual(online.traffic(text), (2.1, 3.2, 30.0, 30.0))
        self.assertIsNone(online.traffic(text.splitlines()[0]))

    def test_an_empty_log(self):
        self.assertEqual(len(online.judge([online.View("")] * 2, False)[1]), 2)


if __name__ == "__main__":
    unittest.main()
