# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""netmany.py's walks and verdicts, with no game or connections."""

import argparse
import io
import json
import signal
import tempfile
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from unittest.mock import Mock, patch

import netmany


def plan(number, **options):
    args = dict(players=17, scenario="random", seed=1, seconds=300, tail=30, bots=7, late=60,
                again=False, host_leaves=0, mode=None, room=0)
    return netmany.player_script(argparse.Namespace(**(args | options)), number, 0)


class ScriptTest(unittest.TestCase):
    def test_only_host_brings_bots_and_last_joins_late(self):
        host, guest, late = map(plan, (0, 15, 16))
        self.assertIn("OPENRAC_RAC3_BOTS=7", host["env"])
        self.assertNotIn("OPENRAC_RAC3_BOTS=7", guest["env"])
        self.assertIn("game_new_kills = 0", host["options"])
        self.assertEqual((host["late"], guest["late"], late["late"]), (0, 0, 60))
        self.assertEqual(late["frames"], host["frames"] - 60 * netmany.TICKS)
        self.assertTrue(all(p["matches"][0].startswith("0:") for p in (host, guest, late)))

    def test_full_bot_room_in_each_mode(self):
        for mode, index in (("siege", 0), ("ctf", 1), ("deathmatch", 2)):
            host = plan(0, players=1, bots=23, late=0, mode=mode, room=24)
            self.assertIn("OPENRAC_RAC3_BOTS=23", host["env"])
            self.assertIn("game_new_room = 24", host["options"])
            self.assertIn(f"game_new_mode = {index}", host["options"])

    def test_play_again_uses_one_capture_and_two_local_scripts(self):
        host, guest = [plan(i, again=True, bots=0, late=0, seconds=40, host_leaves=20) for i in (0, 1)]
        self.assertIn("game_new_captures = 1", host["options"])
        self.assertIn("OPENRAC_RAC3_MP_PROBE_FLAGS=home@43+back@60", host["env"])
        self.assertEqual(guest["env"], [])
        for player in (host, guest):
            first, second = player["matches"]
            self.assertTrue(first.startswith("0:") and second.startswith("0:"))
            self.assertGreater(player["frames"], 20 * netmany.TICKS)

    def test_control_preserves_holds_sticks_and_overlapping_buttons(self):
        pads = list(netmany.steps("0:0:4:0:255:60:128,2:4000:1,1:8:2", 5))
        self.assertEqual([p["buttons"] for p in pads], [0, 8, 0x4008, 0, 0])
        self.assertEqual(pads[2]["left"], [0, 255])
        self.assertEqual(pads[2]["right"], [60, 128])
        self.assertNotIn("left", pads[-1])


def frame(ms, me, slots):
    return "".join(f"probe see ms={ms} nt={ms} me={me} ev=1 slot={s} own={int(s == me)} "
                   f"x={ms / 1000:.3f} y=0 z=0 hp=5 item=1 veh=0 morph=0\n" for s in slots)


def play(me, slots, start, seconds, rate=60):
    return "".join(frame(start + round(1000 * i / rate), me, slots) for i in range(seconds * rate))


RESULTS = "rac3: mp screens: current 1 popup -1 ids 0x19 0x12 focus 0\n"
STAGING = "rac3: mp screens: current 1 popup -1 ids 0x19 0x21 focus 0\n"
CHANGE = "rac3: host session=11 client=1 previous=10 epoch=2\n"


HUB = "rac3: mp screens: current 0 popup -1 ids 0x19 focus 0\n"
LISTED = "rac3: online: 1 games listed, 1 kept\n"
JOIN = "rac3: online: lobby request 1/0xf3, 196 bytes\n"


class ConsoleTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.here = Path(temp.name)
        self.now = 100
        clock = patch.object(netmany.time, "time", side_effect=lambda: self.now)
        clock.start()
        self.addCleanup(clock.stop)

    def console(self, number, **options):
        spec = dict(out=self.here, start_timeout=210, timeout=800, players=17, bots=7,
                    seconds=300, again=False, late=60, host_leaves=0) | options
        spec["total"] = spec["players"] + spec["bots"]
        return netmany.Console(spec, dict(number=number, **plan(number, **options)))

    def advance(self, pads, ticks=1):
        return [next(pads).get("buttons", 0) for _ in range(ticks)]

    def test_host_waits_for_23_ready_then_for_own_first_probe(self):
        host = self.console(0)
        pads = host.play()
        host.observe(HUB)
        self.assertNotIn(8, self.advance(pads, 400))
        host.observe(STAGING + "rac3: room: 18 ready of 18 players: START enabled\n")
        self.assertFalse(any(self.advance(pads, 4000)))
        host.observe("rac3: room: 22 ready of 23 players: START greyed\n")
        self.assertFalse(any(self.advance(pads, 500)))
        host.observe("rac3: room: 23 ready of 23 players: START enabled\n")
        self.assertEqual(next(pads)["buttons"], 8)
        self.advance(pads, 10)
        host.observe(frame(150000, 0, range(1, 24)))
        self.assertFalse(any(self.advance(pads, 3000)))
        self.assertFalse(host.arrivals or host.began or host.start.exists())
        host.observe(frame(196000, 0, range(23)))
        self.assertEqual(host.began, 196)
        self.assertEqual(float(host.start.read_text()), 196)
        self.assertEqual(next(pads), next(netmany.steps(host.player["matches"][0], 1)))

    def test_empty_list_retry_and_small_room_ready(self):
        guest = self.console(1, players=3, bots=0, late=0)
        pads = guest.play()
        guest.observe(HUB)
        self.assertIn(0x4000, self.advance(pads, 200))
        guest.observe("rac3: online: 1 games listed, 0 kept\n")
        self.assertFalse(any(self.advance(pads, 4000)))
        guest.observe(LISTED)
        self.assertEqual(next(pads)["buttons"], 0x4000)
        self.assertIn(0x4000, self.advance(pads, 65))
        guest.observe(JOIN + STAGING + "presence multiplayer stage=staging map=40 players=2 max=8\n")
        self.assertFalse(any(self.advance(pads, 200)))
        guest.observe("presence multiplayer stage=staging map=40 players=3 max=8\n")
        self.assertEqual(next(pads)["buttons"], 0x2000)
        self.advance(pads, 20)
        self.assertFalse(any(self.advance(pads, 200)))
        guest.observe(frame(180000, 1, range(3)))
        self.assertIn("left", next(pads))

    def test_missing_player_times_out_with_actual_and_expected_counts(self):
        host = self.console(0)
        pads = host.play()
        host.observe(HUB)
        self.advance(pads, 400)
        host.observe(STAGING + "rac3: room: 22 ready of 22 players: START enabled\n")
        self.advance(pads, 100)
        self.now += 211
        with self.assertRaisesRegex(TimeoutError, "START timed out .*22 ready, 22/23"):
            next(pads)
        self.assertFalse(host.start.exists())

    def test_late_join_uses_host_clock_even_when_ready_early(self):
        for delay in (3, 60):
            guest = self.console(16, late=delay)
            pads = guest.play()
            guest.observe(HUB + LISTED)
            self.advance(pads, 220)
            self.assertFalse(any(self.advance(pads, 100)))
            guest.start.write_text("220.25\n")
            self.now = 220 + delay
            self.assertEqual(self.advance(pads), [0])
            self.now += 0.25
            self.assertEqual(next(pads)["buttons"], 0x4000)
            guest.observe(JOIN + STAGING)
            self.assertFalse(any(self.advance(pads, 200)))
            guest.observe(frame(300000, 23, range(24)))
            self.assertIn("left", next(pads))
            self.assertEqual(guest.arrivals, [300])
            guest.start.unlink()
            self.now = 100

    def test_results_then_a_fresh_ready_count_and_departure(self):
        host = self.console(0, players=2, bots=0, late=0, seconds=10, again=True, host_leaves=5)
        pads = host.play()
        host.observe(HUB)
        self.advance(pads, 400)
        ready = "rac3: room: 2 ready of 2 players: START enabled\n"
        host.observe(STAGING + ready)
        self.assertIn(8, self.advance(pads, 100))
        host.observe(frame(120000, 0, range(2)))
        self.now = 120
        self.assertIn("left", next(pads))
        self.now = 140
        self.assertFalse(host.leave_due(self.now))
        self.assertFalse(any(self.advance(pads, 100)))
        host.observe(RESULTS)
        self.assertIn(0x2000, self.advance(pads, 80))
        host.observe(STAGING)
        self.assertFalse(any(self.advance(pads, 100)))
        host.observe(ready)
        self.assertIn(8, self.advance(pads, 60))
        self.assertFalse(host.leave_due(180))
        host.observe(frame(190000, 0, range(2)))
        self.assertIn("left", next(pads))
        self.assertFalse(host.leave_due(194))
        self.assertTrue(host.leave_due(195))

    def test_late_guest_votes_in_second_room_with_everyone_present(self):
        guest = self.console(2, players=3, bots=0, late=3, seconds=10, again=True)
        pads = guest.play()
        guest.observe(HUB + LISTED)
        guest.start.write_text("100\n")
        self.advance(pads, 200)
        self.now = 103
        self.assertEqual(next(pads)["buttons"], 0x4000)
        guest.observe(JOIN + STAGING)
        self.assertFalse(any(self.advance(pads, 120)))
        guest.observe(frame(106000, 2, range(3)))
        self.assertIn("left", next(pads))
        guest.observe(RESULTS)
        self.assertIn(0x2000, self.advance(pads, 80))
        guest.observe(STAGING + "presence multiplayer stage=staging map=40 players=2 max=8\n")
        self.assertFalse(any(self.advance(pads, 100)))
        guest.observe("presence multiplayer stage=staging map=40 players=3 max=8\n")
        self.assertEqual(next(pads)["buttons"], 0x2000)
        self.advance(pads, 200)
        guest.observe(frame(152000, 2, range(3)))
        self.assertIn("left", next(pads))
        self.assertEqual(guest.arrivals, [106, 152])

    def test_late_player_shares_the_last_computer_with_early_players(self):
        last = {"name": "last"}
        plans = [({"name": "first"}, "a", dict(late=60, start_timeout=210)),
                 (last, "b", dict(players=[plan(15), plan(16)]))]
        with patch.object(netmany, "sh") as read, patch.object(netmany, "put") as write:
            read.return_value.stdout = "100.25\n"
            netmany.forward_start(plans, {"first": 0.5, "last": -0.25})
            write.assert_called_once_with(last, "99.5\n", "b/start")

    def test_control_waits_for_ack_and_reads_only_new_log_lines(self):
        guest = self.console(1, players=2, bots=0, late=0)
        path = self.here / "run.log"
        path.write_bytes(HUB.encode())
        process = Mock(stdin=io.BytesIO())
        reply = b'@openrac-control {"ok":true,"ran":1}\n'
        process.stdout.read.side_effect = [b"another line\n@openrac-", b'control {"ok":true,"ready":true}\n',
                                           reply, reply, b""]
        with patch.object(netmany.select, "select", return_value=([process.stdout], [], [])), \
                patch.object(netmany.time, "sleep") as sleep, \
                patch.object(netmany.time, "monotonic", return_value=100), \
                patch.object(guest, "observe", wraps=guest.observe) as observe:
            guest.drive(process, path)
        sent = [json.loads(line) for line in process.stdin.getvalue().splitlines()]
        self.assertEqual(len(sent), 3)
        self.assertTrue(all(p["cmd"] == "step" for p in sent))
        self.assertEqual([call.args[0] for call in observe.call_args_list], [HUB, "", ""])
        self.assertAlmostEqual(sleep.call_args_list[0].args[0], 1.001 / netmany.TICKS)

    def test_departure_in_first_match_counts_from_host_arrival(self):
        host = self.console(0, host_leaves=75)
        self.assertFalse(host.leave_due(200))
        host.observe(frame(200000, 0, range(23)))
        self.assertFalse(host.leave_due(274))
        self.assertTrue(host.leave_due(275))


class ReportTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.here = Path(temp.name)
        self.meta = dict(name="test", players=3, split=[3], clocks={"one": 0}, seconds=8, line="lan")
        self.machine = dict(exit={}, began=1, ended=9, samples=[])
        (self.here / "one").mkdir()
        (self.here / "server.json").write_text('{"exit": null}')
        (self.here / "server.log").write_text("ready\n")
        for i in range(3):
            self.client(i, play(i, range(3), 1000, 8))

    def client(self, i, log, code=0):
        name = f"p{i:02}"
        self.machine["exit"][name] = code
        folder = self.here / "one" / name
        folder.mkdir(exist_ok=True)
        path = folder / "run.log"
        path.write_text(f"rac3: party abc gen=1 session={10+i} client={i} host=10 capacity=8\n" + log)
        return path

    def judge(self, **options):
        (self.here / "meta.json").write_text(json.dumps(self.meta | options))
        (self.here / "one" / "machine.json").write_text(json.dumps(self.machine))
        with patch.object(netmany, "ProcessPoolExecutor", ThreadPoolExecutor):
            return netmany.analyse(self.here, 1)

    def test_not_a_union_of_different_frames_or_a_covered_screen(self):
        log = self.client(0, frame(1000, 0, [0, 1]) + frame(1017, 0, [0, 2]))
        self.assertFalse(netmany.roster(log.read_text(), 3))
        self.assertEqual(list(netmany.screens("rac3: mp screens: current 1 popup 2 ids 0x12 0x21 0xb")), [33])
        events = netmany.events([frame(1000, 0, [0]), STAGING, RESULTS, frame(2000, 0, [0])])
        self.assertFalse(events["second"])

    def test_timeout_is_reported_even_if_the_game_exited_cleanly(self):
        self.machine.update(began=None, ended=None, errors={"p00": "START timed out (2 ready, 2/3 in staging)"})
        for i in range(3):
            self.client(i, STAGING if i < 2 else HUB)
        result = self.judge()
        self.assertFalse(result["ok"])
        self.assertEqual(result["stats"]["pairs"], 0)
        self.assertIn("p00 (one): START timed out (2 ready, 2/3 in staging)", netmany.summary(result))

    def test_late_bot_roster_and_table(self):
        self.meta["seconds"] = 14
        self.machine["ended"] = 15
        for i in range(2):
            note = "rac3: bot 1 starts\n" if i == 0 else ""
            self.client(i, note + play(i, [0, 1, 3], 1000, 5) + "rac3: late join client=2 seats=1 team=2\n"
                        + play(i, range(4), 6000, 9))
        self.client(2, "rac3: late join has the match, bytes=100 snapshot=2\n" + play(2, range(4), 7000, 8))
        result = self.judge(bots=1, late=5)
        self.assertTrue(result["ok"], result["problems"])
        self.assertTrue(set(netmany.ROWS) <= result["stats"].keys())
        self.assertEqual(result["stats"]["pairs"], 6)
        self.assertAlmostEqual(result["stats"]["joined_s"], 5, delta=0.02)
        self.client(2, play(2, range(3), 7000, 8))
        bad = self.judge(bots=1, late=5)
        self.assertFalse(bad["ok"])
        self.assertEqual(bad["stats"]["first_seen_min"], 3)
        self.assertIn("snapshots", str(bad["problems"]))

    def test_results_reopen_second_match_then_host_election(self):
        self.machine["killed"] = ["p00"]

        def match(i):
            first = play(i, range(3), 1000, 8) + RESULTS
            if i == 0:
                first += "rac3: room open again, host=10\n"
            return first + STAGING + play(i, range(3), 20000, 5)

        self.client(0, match(0), -signal.SIGTERM)
        self.client(1, match(1) + CHANGE + "rac3: match host=11 started=1 open=1 controls=1\n"
                    + play(1, [1, 2], 25000, 8))
        self.client(2, match(2) + CHANGE + play(2, [1, 2], 25000, 8))
        result = self.judge(again=True, host_leaves=5)
        self.assertTrue(result["ok"], result["problems"])
        self.assertEqual(result["stats"]["new_host"], 11)
        self.client(2, match(2) + CHANGE)
        self.assertIn("after_leave", str(self.judge(again=True, host_leaves=5)["problems"]))
        self.client(2, match(2).replace(RESULTS, "") + CHANGE.replace("session=11", "session=12"))
        bad = self.judge(again=True, host_leaves=5)
        self.assertIn("no results", str(bad["problems"]))
        self.assertIn("disagree", str(bad["problems"]))

    def test_departure_in_the_first_match_needs_live_survivors(self):
        self.machine["killed"] = ["p00"]
        self.client(0, play(0, range(3), 1000, 5), -signal.SIGTERM)
        for i in (1, 2):
            elected = CHANGE + ("rac3: match host=11 started=1 open=1 controls=1\n" if i == 1 else "")
            self.client(i, play(i, range(3), 1000, 5) + elected + play(i, [1, 2], 6000, 8))
        result = self.judge(host_leaves=5)
        self.assertTrue(result["ok"], result["problems"])
        self.client(2, play(2, range(3), 1000, 5) + CHANGE + play(2, [1, 2], 6000, 8, 55))
        self.assertTrue(self.judge(host_leaves=5)["overloaded"])

    def test_one_slow_client_crash_and_bad_relays_fail(self):
        self.client(0, play(0, range(3), 1000, 8) + "[error] ==== the program stopped: fault ====\n")
        self.client(1, play(1, range(3), 1000, 8, 57), -11)
        self.machine["killed"] = ["p01"]
        (self.here / "server.log").write_text("Relay refused\nRelay drop (invalid)\n")
        result = self.judge()
        self.assertFalse(result["ok"])
        self.assertTrue(result["overloaded"])
        for problem in ("Relay refused", "Relay drop (invalid)", "exit -11", "crash report", "p01 57"):
            self.assertIn(problem, str(result["problems"]))


if __name__ == "__main__":
    unittest.main()
