#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Deadlocked's online client against a real game server on this computer, without the game.

rac4_mp_live.py PROGRAM JAR [--java JAVA] [--players 2 8 24] [--seconds 10] [--leave] [--sleep] [--talk] [--pads]
Runs the OpenRAC Server's jar on loopback ports of its own, then PROGRAM (tests/rac4_mp_live_test.c) once
for each player, and prints what every room measured. Fails when a console does not hear all others,
movement runs backwards, or a shot is lost or comes twice. --leave takes the host away in the middle, --sleep
stops the last console long enough to lose its link, which it must get back with its seat. --talk
has each console chat and mark a place too: a line for everybody reaches everybody, a team's its team.
--pads has --talk's room take controllers only: every console must then keep its keyboard and touch off."""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(1, str(Path(__file__).resolve().parents[1] / "tools/game_checks/rac3"))
from menus import LocalServer  # noqa: E402

SHOT_EVERY = 10


def talked(lines: list[list[str]], players: int) -> list[str]:
    """What is missing of, or too much in, one console's chat and marks. Teams are the odd and even slots."""
    me = next((int(x[2]) for x in lines if x[0] == "room" and int(x[2]) >= 0), 0)
    team = [i for i in range(players) if i % 2 == me % 2]
    chat = [" ".join(x[2:]) for x in lines if x[0] == "line" and x[1] != "0"]
    problems = [f"no line of {i}" for i in range(players) if f"hello from {i}" not in chat]
    if sorted(x for x in chat if x.startswith("team of")) != sorted(f"team of {i}" for i in team):
        problems.append("wrong team lines")
    if len(chat) != 2 * players + len(team):
        problems.append(f"{len(chat)} lines")
    if sorted(int(x[1]) for x in lines if x[0] == "mark") != team:
        problems.append(f"marks of {[x[1] for x in lines if x[0] == 'mark']}, not {team}")
    if ["voice", str(players), "of", str(players)] not in lines:
        problems.append("a voice is missing")
    return problems


def room(program: Path, server: LocalServer, home: Path, players: int, seconds: int, leave: bool, sleep: bool, talk: bool,
         pads: bool) -> bool:
    runs = []
    for i in range(players):
        env = {**os.environ, "OPENRAC_LIVE_HOME": str(home), "OPENRAC_LIVE_GUEST": f"{players:032x}{i + 1:032x}"}
        if leave and i == 0:
            env["OPENRAC_LIVE_LEAVE"] = str(seconds // 2)
        if sleep and i == players - 1:
            env["OPENRAC_LIVE_SLEEP"] = "2"
        if talk:
            env["OPENRAC_LIVE_TALK"] = "1"
        if pads:
            env["OPENRAC_LIVE_PADS"] = "1"
        runs.append(subprocess.Popen(
            [program, "join" if i else "host", server.endpoint, f"Live{i + 1}", str(players), str(seconds)],
            env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True))
    texts = [r.communicate(timeout=seconds + 60)[0] for r in runs]
    good, moves, shots, late, sent = True, 0, 0, [], {}
    lines = [[line.split() for line in text.splitlines()] for text in texts]
    ends = [next((x for x in ln if x and x[0] == "end"), None) for ln in lines]
    asleep = None
    # Its own client number tells whose packets are whose. They join in any order.
    for i, ln in enumerate(lines):
        own = [x[2] for x in ln if x[0] == "room" and int(x[2]) >= 0]
        if own and ends[i]:
            sent[own[-1]] = int(ends[i][1])
        if own and sleep and i == players - 1:
            asleep = own[-1]
    for i, (text, ln) in enumerate(zip(texts, lines)):
        heard = {x[1]: x for x in ln if x[0] == "from"}
        problems = [" ".join(x) for x in ln if x[0] in ("backwards", "refused", "closed")]
        if len(heard) != players - 1:
            problems.append(f"heard {len(heard)} of {players - 1}")
        for who, x in heard.items():
            moves += int(x[2])
            shots += int(x[4])
            late.append(int(x[5]))
            want = sent.get(who, 0) // SHOT_EVERY
            if abs(int(x[4]) - want) > 1 and not leave and who != asleep:
                problems.append(f"client {who}: {x[4]} shots of {want}")
        if talk:
            problems += talked(ln, players)
            # The controller, the keyboard and mouse, the touch screen: 1 for one the match does not take.
            if ["devices", "011" if pads else "000"] not in ln:
                problems.append(f"refused devices {[x[1] for x in ln if x and x[0] == 'devices']}")
        if problems:
            good = False
            print(f"  Live{i + 1}: " + "; ".join(problems[:6]))
            print("    " + text[-600:].replace("\n", "\n    "))
    print(f"{players} players: {len(sent)} in the room, {moves} movement packets of "
          f"{sum(sent.values()) * (players - 1)}, {shots} shots, late {min(late, default=0)}-{max(late, default=0)} ms, "
          f"ends {[' '.join(e[2:]) if e else None for e in ends][:3]}: {'ok' if good else 'FAILED'}")
    return good


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("program", type=Path)
    p.add_argument("jar", type=Path)
    p.add_argument("--java", default="java")
    p.add_argument("--players", type=int, nargs="+", default=[2, 8])
    p.add_argument("--seconds", type=int, default=10)
    p.add_argument("--leave", action="store_true")
    p.add_argument("--sleep", action="store_true")
    p.add_argument("--talk", action="store_true")
    p.add_argument("--pads", action="store_true")
    a = p.parse_args()
    if a.pads and not a.talk:
        p.error("--pads needs --talk")
    with tempfile.TemporaryDirectory() as folder:
        # What the server gives a game it holds full rooms of, should this one be older than that, and every
        # console here has one address.
        os.environ.update(FAMILY_PARTY_SIZES="rac3-60-1:24,rac4-60-1:24", HOST_ELECTION_FAMILIES="rac3-60-1,rac4-60-1",
                          MAX_CONNECTIONS_PER_ADDRESS="64")
        os.environ.update(MAX_CONNECTIONS_PER_ADDRESS="200", HUB_ADDRESS="127.0.0.1:1")
        server = LocalServer(a.jar, a.java, Path(folder) / "server")
        server.start()
        try:
            good = [room(a.program.resolve(), server, Path(folder), n, a.seconds, a.leave, a.sleep, a.talk, a.pads)
                    for n in a.players]
        finally:
            server.stop()
        log = (Path(folder) / "server/server.log").read_text().splitlines()
        if a.sleep:
            print("\n".join(x for x in log if "VERBOSE" not in x))
        if not all(good):
            print("\n".join([x for x in log if "VERBOSE" not in x][-40:]))
    return 0 if all(good) else 1


if __name__ == "__main__":
    sys.exit(main())
