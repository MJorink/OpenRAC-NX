#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Plays a Deadlocked online match with hidden consoles and a server on this computer.

    python3 port/tools/game_checks/rac4/online.py --exe <openrac-rac4-ntsc> --data <data> --levels <levels>
        --server-jar <server.jar> [--java JAVA] [--out build/rac4-online] [--players 2] [--map 44] [--mode 2]
        [--link "delay=80 jitter=20 loss=3"] [--seconds 90] [--every 200] [--free] [--duel KILLS] [--room-only]
        [--script "CONSOLE SECONDS COMMAND;..."] [--rules OFFSET=VALUE,...] [--drawn 2] [--fight KILLS]
        [--lan ADDRESS --room 24] [--join HOST:PORT --first 9 --room 24]

The first console opens MULTIPLAYER, makes a room and starts the match when everybody is in it; the others
join. Nobody chooses anything by hand (OPENRAC_RAC4_MP_PLAY, port/game/rac4-ntsc/host/mp_probe.c). In the
match every console runs about on its left stick and writes where it sees each hero. From those lines this
prints, for every console's view of every other hero:

    late     how far behind that hero's own console the view is, in ms
    off      the mean distance to the hero's own path once that delay is taken away, in game units
    worst    the largest such distance
    still    the share of the time the view stood still while the hero ran

It fails when a console does not reach the match, or never sees another hero move. --link puts every console
but the first behind a bad line of its own (rac3/badlink.py has the words; Linux only). --duel has everybody shoot at
the first console's hero until the match ends after KILLS kills, and fails unless every console saw the same
deaths and has the same results. --script has a console (0: every one) do what it is told in place of running
about (OPENRAC_RAC4_MP_SCRIPT, port/game/rac4-ntsc/host/mp_probe_script.c). --room-only ends well once everybody is in the room.
--fight is a match for a full room: all meet around the first hero, then half of them die at one time by the hands of the
other half, by turns, until somebody has KILLS kills; the results are compared as a duel's are.
--drawn N has only the first N consoles draw (OPENRAC_NO_RENDER for the others, which then take a third of the memory).

A room too large for one computer is split over two: the first runs with --lan and its own address in the local
network and --room and the number of players in all; OUT/server.txt then holds the address for the second, which
runs with --join, --first and the number of its first console. Each judges what its own consoles saw.

OUT has a folder for each console (run.log, its pictures, sheet.png), the server's log, and online.json with
the numbers, so that two builds can be compared.
"""

from __future__ import annotations

import argparse
import bisect
import json
import math
import os
import re
import shutil
import statistics
import sys
import threading
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parent), str(HERE.parent / "rac3")]
import hidden_run  # noqa: E402

# The title, then MULTIPLAYER in the main menu.
MENU = "760:40:4,790:40:4,830:4000:4"
CROWD = 4  # more consoles than this: all but two of them have a small, plain picture, for the machine's sake
LIGHT = {"window_size": "320x240", "render_scale": "50", "msaa": "1", "enhanced_graphics": "0", "enhanced_shadows": "0",
         "bounced_light": "0", "reflection_probes": "0", "modern_water": "0", "texture_pack": "0", "gtao": "0"}
# A console without a picture. Two of the C library's heaps instead of one for every thread: they are most of its memory.
HEADLESS = {"OPENRAC_NO_RENDER": "1", "MALLOC_ARENA_MAX": "2"}
FAST = 820  # frames: up to here nothing waits, so that the minute of a run goes to the match
RUN_FROM, RUN_TO, TURN = 1500, 10000, 60  # frames: when the consoles run about, and how long one way
DUEL_FROM = 1900  # after the map has loaded: before it, a button would be one for the menu
FIRE, CROSS = 800, 4000  # R1 and Cross in OPENRAC_PRESS, both hexadecimal
STICKS = ((128, 0), (255, 128), (128, 255), (0, 128), (255, 0), (0, 255))
SEE = re.compile(r"mp-probe see t=(-?\d+) slot=(\d+) client=(\d+) state=(-?\d+) (\S+) (\S+) (\S+) hp=(\S+)")
RESULT = re.compile(r"mp-probe result slot=(\d+) .* kills=(-?\d+) deaths=(-?\d+) .*?suicides=(-?\d+)")
STATE = re.compile(r"mp-probe link=(-?\d+) ended=\d+ match=(-?\d+) .*members=(\d+) me=(-?\d+)")
TRAFFIC = re.compile(r"mp-probe traffic t=(-?\d+) stream (\d+) (\d+) datagrams (\d+) (\d+) packets (\d+) (\d+)")
DEAD = 0x99  # a hero's state
TICKS = re.compile(r"mp-probe traffic .* ticks (-?\d+) at (\d+) ms")
MOST = 1200.0    # seconds a run may last, for a match of fifteen minutes; --seconds is what it does last
PLAYING = 6      # enum mp_match_phase's MATCH_PLAYING
LATEST = 1000    # ms: the longest delay looked for
STEP = 10        # ms between two tried delays
MOVED = 0.02     # units between two looks below which a hero stands


def script_of(scripts: list[str], console: int) -> str:
    """The commands of CONSOLE, counted from 1, out of "CONSOLE SECONDS COMMAND;..." texts, in the order of their time."""
    commands = []
    for text in scripts:
        number, _, rest = text.partition(" ")
        if int(number) in (0, console):
            commands += [c.strip() for c in rest.split(";") if c.strip()]
    return ";".join(sorted(commands, key=lambda c: float(c.split()[0])))


def presses(console: int, duel: int) -> str:
    """The way into the menu, then a run about, each console on its own way round. In a duel the first one
    only asks to come back after a death, and the others hold fire."""
    runs = []
    if duel:
        button, held = (FIRE, 50) if console else (CROSS, 4)
        return ",".join([MENU, *(f"{frame}:{button}:{held}" for frame in range(DUEL_FROM, RUN_TO, TURN))])
    for i, frame in enumerate(range(RUN_FROM, RUN_TO, TURN)):
        x, y = STICKS[(i * (console % 5 + 1) + console) % len(STICKS)]
        runs.append(f"{frame}:0:{TURN}:{x}:{y}")
    return ",".join([MENU, *runs])


def fight(kills: int) -> str:
    """The script of a full room (mp_probe_script.c has the words), long enough for KILLS kills of each half."""
    steps = ["4 ring 0 5"]
    for start in range(9, 9 + 12 * (kills + 2), 12):
        for after, attack, die in ((0, "odd", "even"), (6, "even", "odd")):
            t = start + after
            steps += [f"{t} {attack} pair 2.5", f"{t + 0.5} {die} health 1", f"{t + 0.7} {attack} press 800 1500"]
    return ";".join(steps)


class View:
    """What one console printed: its own client number, how far it came, and the path of every hero it saw."""

    def __init__(self, text: str):
        self.me, self.phase, self.members = -1, -1, 0
        self.paths: dict[int, list[tuple[int, tuple[float, ...]]]] = {}
        self.deaths: dict[int, int] = {}  # by client: how often its hero died
        self.health: dict[int, float] = {}
        self.results = [tuple(map(int, m)) for m in RESULT.findall(text)]  # of every match, in turn
        self.matches, self.ended = 0, {}  # and the deaths seen until the last one's end
        for line in text.splitlines():
            if m := SEE.search(line):
                # Who falls to his death dies on the others' consoles by his state alone.
                client, health = int(m[3]), 0.0 if int(m[4]) == DEAD else float(m[8])
                if health <= 0 < self.health.get(client, 0):
                    self.deaths[client] = self.deaths.get(client, 0) + 1
                self.health[client] = health
                place = tuple(float(v) for v in m.group(5, 6, 7))
                path = self.paths.setdefault(int(m[3]), [])
                if all(map(math.isfinite, place)) and (not path or int(m[1]) > path[-1][0]):
                    path.append((int(m[1]), place))
            elif "mp-probe results " in line:
                self.matches, self.ended = self.matches + 1, dict(self.deaths)
            elif m := STATE.search(line):
                self.phase = max(self.phase, int(m[2]))
                self.members = max(self.members, int(m[3]))
                self.me = int(m[4]) if int(m[4]) >= 0 else self.me


def at(path: list, t: float) -> tuple[float, ...] | None:
    """Where a path is at T, between its two looks; None outside of it."""
    i = bisect.bisect_right(path, t, key=lambda p: p[0])
    if i == 0 or i == len(path):
        return None
    (a, p), (b, q) = path[i - 1], path[i]
    return tuple(u + (v - u) * (t - a) / (b - a) for u, v in zip(p, q))


def traffic(text: str) -> tuple[float, ...] | None:
    """What a console sent and got in a match: kB a second out and in, then datagrams a second out and in."""
    looks = [tuple(map(int, m)) for m in TRAFFIC.findall(text)]
    if len(looks) < 2 or looks[-1][0] <= looks[0][0]:
        return None
    ms, tcp_out, tcp_in, udp_out, udp_in, sent, got = (b - a for a, b in zip(looks[0], looks[-1]))
    return (tcp_out + udp_out) / ms, (tcp_in + udp_in) / ms, sent * 1000 / ms, got * 1000 / ms


def compare(own: list, seen: list) -> dict | None:
    """The numbers of a hero SEEN by another console against its OWN path."""
    best = None
    for late in range(0, LATEST + 1, STEP):
        off = [math.dist(p, q) for t, p in seen if (q := at(own, t - late))]
        if len(off) >= 10 and (best is None or statistics.fmean(off) < best["off"]):
            best = {"late": late, "off": statistics.fmean(off), "worst": max(off), "looks": len(off)}
    if best is None:
        return None
    ran = still = 0
    for (t, p), (u, q) in zip(seen, seen[1:]):
        a, b = at(own, t - best["late"]), at(own, u - best["late"])
        if a and b and math.dist(a, b) > 5 * MOVED:
            ran += 1
            still += math.dist(p, q) < MOVED
    return best | {"ran": ran, "still": still / ran if ran else 0.0}


def ticks(text: str) -> float | None:
    """The game's ticks a second over the middle of the longest stretch of a match, by the computer's clock."""
    looks, best = [(int(m[1]), int(m[2])) for m in TICKS.finditer(text)], []
    run: list = []
    for look in looks:
        run = [*run, look] if run and look[0] > run[-1][0] else [look]  # the count begins again with a level
        best = max(best, run, key=len)
    best = best[len(best) // 10:-max(1, len(best) // 10)]
    if len(best) < 2 or best[-1][1] - best[0][1] < 5000:
        return None
    return (best[-1][0] - best[0][0]) * 1000 / (best[-1][1] - best[0][1])


def crowd(views: list[View], pairs: list[dict], texts: list[str]) -> str:
    """A full room in three lines: how late and how far off its players see each other, whether every console saw
    everybody's deaths, and how many ticks a second the game made, measured in the match by each computer's own clock."""
    lines = []
    if pairs:
        late, off = sorted(x["late"] for x in pairs), sorted(x["off"] for x in pairs)
        lines.append(f"{len(pairs)} views: late {statistics.median(late):.0f} ms, at most {late[-1]}; "
                     f"off {statistics.median(off):.2f}, at most {off[-1]:.2f}")
    # Up to the match's end where it has one: whoever dies in that moment falls on his own console alone.
    seen = [v.ended if v.matches else v.deaths for v in views]
    own = {v.me: d.get(v.me, 0) for v, d in zip(views, seen)}
    missed = sum(max(0, n - d.get(who, 0)) for d in seen for who, n in own.items())
    lines.append(f"{sum(own.values())} deaths; {missed} of them not seen on another console")
    rate = sorted(r for t in texts if (r := ticks(t)))
    if rate:
        lines.append(f"ticks a second: {statistics.median(rate):.1f}, from {rate[0]:.1f} to {rate[-1]:.1f}")
    return "\n".join(lines)


def play(a: argparse.Namespace, server, links: list) -> list:
    """Every console's run, all at the same time."""
    results: list = [None] * a.players

    def one(n: int) -> None:
        i = n + a.first - 1
        folder = a.out / f"console{i + 1}"
        address = a.join or (links[n].endpoint if links[n] else server.endpoint)
        what = f"join {address} Guest{i + 1}" if i else f"host {address} Host {a.room} {a.map} {a.mode} {int(not a.free)}"
        script = script_of(a.script, i + 1)
        env = {"OPENRAC_RAC4_MP_PLAY": what, "OPENRAC_RAC4_MP_SCRIPT": script or None,
               "OPENRAC_RAC4_MP_RULES": a.rules or None, "XDG_DATA_HOME": str(folder / "home"),
               # On a Mac the player's own files are under HOME alone.
               **({"HOME": str(folder / "home")} if sys.platform == "darwin" else {}), "OPENRAC_UNCAPPED": None,
               "OPENRAC_RAC4_LOAD_SECONDS": "0", "OPENRAC_UNCAPPED_UNTIL": str(FAST), "OPENRAC_NO_BLEND": "1",
               "OPENRAC_RAC4_MP_DUEL": str(a.duel) if a.duel else None, **(HEADLESS if n >= a.drawn else {}), **dict(e.split("=", 1) for e in a.env)}
        shape = a.aspects[i % len(a.aspects)]
        across, down = (int(n) for n in shape.split(":"))
        settings = {"window_size": f"{720 * across // down}x720", "aspect": shape}
        if a.room > CROWD and i > 1:
            settings = {**LIGHT, "aspect": shape}
        # A console without a picture needs no scenery: 380 MB instead of 800 where a processor draws.
        levels = a.levels if n < a.drawn else a.out / "nolevels"
        results[n] = hidden_run.run(a.exe, a.data, levels, folder,
                                    press=MENU if script else presses(i, a.duel), frames=100000,
                                    shots=None, every=a.every, start=RUN_FROM, seconds=a.seconds, most=MOST, env=env,
                                    alone=False, settings=settings)

    hidden_run.nobody_plays()
    threads = [threading.Thread(target=one, args=(i,)) for i in range(a.players)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    return results


def judge_duel(views: list[View], kills: int) -> list[str]:
    """What is wrong with a duel: other results than on the first console, or no end. The deaths each console saw are
    compared with two players only: more of them go on shooting behind the end of the match."""
    first, wrong = views[0], []
    # With teams a match ends by the team's kills, and in a full room several fall at one time.
    most = max((r[1] - r[3] for r in first.results), default=0)
    enough = most == kills if len(views) == 2 else sum(r[1] for r in first.results) >= kills
    if first.matches and not enough:
        wrong.append(f"nobody has the {kills} kills that end a match: {first.results}")
    for i, v in enumerate(views):
        if not v.matches:
            wrong.append(f"console {i + 1}: the match never ended")
        elif (v.matches, v.results) != (first.matches, first.results):
            wrong.append(f"console {i + 1} saw {v.matches} matches, results {v.results}; "
                         f"console 1 {first.matches}, {first.results}")
        elif len(views) == 2 and sum(v.ended.values()) != sum(r[2] for r in v.results):
            wrong.append(f"console {i + 1} saw {sum(v.ended.values())} deaths, and its results are {v.results}")
    return wrong


def judge(views: list[View], room_only: bool, room: int = 0, first: int = 1) -> tuple[list[dict], list[str]]:
    """The numbers of every pair, and what is wrong. ROOM: the players in all, when some are on another computer."""
    wrong = []
    room = room or len(views)
    for i, v in enumerate(views, first - 1):
        if v.members < room:
            wrong.append(f"console {i + 1}: {v.members} of {room} players in its room")
        elif v.phase < PLAYING and not room_only:
            wrong.append(f"console {i + 1}: never in the match (phase {v.phase})")
    pairs = []
    if (room_only and len(views) <= CROWD) or wrong:
        return pairs, wrong
    for i, v in enumerate(views, first - 1):
        for j, other in enumerate(views, first - 1):
            if i == j:
                continue
            got = compare(other.paths.get(other.me, []), v.paths.get(other.me, []))
            if not room_only and (not got or not got["ran"] or got["still"] == 1):
                wrong.append(f"console {i + 1} never saw the hero of console {j + 1} run")
            if got:
                pairs.append({"viewer": i + 1, "hero": j + 1} | got)
    return pairs, wrong


def main() -> int:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("--exe", "--data", "--levels", "--server-jar"):
        p.add_argument(name, type=Path, required=True)
    p.add_argument("--java", default="java")
    p.add_argument("--out", type=Path, default=Path("build/rac4-online"))
    p.add_argument("--players", type=int, default=2)
    p.add_argument("--map", type=int, default=44, help="the level's number, 41 to 53")
    p.add_argument("--mode", type=int, default=2, help="the disc's mode number: 2 is Deathmatch")
    p.add_argument("--link", default="")
    p.add_argument("--seconds", type=float, default=90)
    p.add_argument("--every", type=int, default=200, help="frames between two pictures")
    p.add_argument("--aspects", type=lambda t: t.split(","), default=["16:9"],
                   help="the pictures' shapes, a console each and round again, as 4:3,21:9")
    p.add_argument("--env", action="append", default=[], help="NAME=VALUE for every console")
    p.add_argument("--free", action="store_true", help="no teams: everybody against everybody")
    p.add_argument("--fight", type=int, default=0, metavar="KILLS")
    p.add_argument("--duel", type=int, default=0, metavar="KILLS")
    p.add_argument("--script", action="append", default=[], metavar='"CONSOLE SECONDS COMMAND;..."')
    p.add_argument("--rules", default="", help="bytes over the mode's rules: OFFSET=VALUE,..., the offset hexadecimal; slot=N last: the joiners' slots start there")
    p.add_argument("--room-only", action="store_true")
    p.add_argument("--drawn", type=int, default=64, help="how many of the consoles here draw")
    p.add_argument("--lan", default="", help="this computer's address, for consoles on another one")
    p.add_argument("--join", default="", help="the match runs on another computer, at this HOST:PORT")
    p.add_argument("--first", type=int, default=1, help="the number of the first console here")
    p.add_argument("--room", type=int, default=0, help="the players in all, with --lan and --join")
    a = p.parse_args()
    a.room = a.room or a.players
    ends = a.duel or a.fight  # the kills that end a match
    if a.fight:
        a.script.append(f"0 {fight(a.fight)}")
        a.rules = ",".join(filter(None, (f"19={a.fight}", a.rules)))  # RULE_KILLS
    if a.join and (a.first < 2 or a.link):
        p.error("--join needs --first of 2 or more, and has no --link")
    from menus import LocalServer  # rac3's, which the lab there uses too

    for name in ("exe", "data", "levels", "server_jar", "out"):
        setattr(a, name, getattr(a, name).resolve())
    if a.out.exists() and not (a.out / "online.json").exists() and any(a.out.iterdir()):
        raise SystemExit(f"{a.out} holds something else than an earlier run of this check")
    if a.out.exists():
        shutil.rmtree(a.out)
    a.out.mkdir(parents=True)
    (a.out / "online.json").write_text("{}\n")
    (a.out / "nolevels").mkdir()
    # What the server gives a game it holds full rooms of, should this jar be older than that, and every
    # console here has one address.
    os.environ.update(FAMILY_PARTY_SIZES="rac3-60-1:24,rac4-60-1:24", HOST_ELECTION_FAMILIES="rac3-60-1,rac4-60-1",
                      MAX_CONNECTIONS_PER_ADDRESS="64")
    server = LocalServer(a.server_jar, a.java, a.out / "server")
    links: list = [None] * a.players
    from badlink import BadLink
    try:
        if not a.join:
            server.start()
        if a.lan:
            links.append(BadLink(("127.0.0.1", server.port), "", address=a.lan).start())
            (a.out / "server.txt").write_text(f"{a.lan}:{server.port}\n")
        if a.link:
            for i in range(1, a.players):
                links[i] = BadLink(("127.0.0.1", server.port), a.link, seed=i, address=f"127.0.0.{i + 1}").start()
                links[i].endpoint = f"127.0.0.{i + 1}:{server.port}"
        runs = play(a, server, links)
    finally:
        for link in filter(None, links):
            link.stop()
        server.stop()
    texts = [r.log.read_text(errors="replace") if r else "" for r in runs]
    views = [View(t) for t in texts]
    pairs, wrong = judge(views, a.room_only or bool(ends), a.room, a.first)
    if ends and not wrong:
        wrong = judge_duel(views, 0 if a.fight and "18=" in a.rules else ends)  # the time may end it first
        print(f"{views[0].matches} matches, deaths by client {views[0].ended}, "
              f"results (slot, kills, deaths, suicides) {views[0].results}")
    wrong += [f"console {i + 1} crashed (exit {r.exit_code})" if r else f"console {i + 1} did not start"
              for i, r in enumerate(runs, a.first - 1) if not r or r.status == "crash"]
    if len(runs) > CROWD:
        print(crowd(views, pairs, texts))
    for x in pairs if len(runs) <= CROWD else ():
        print(f"console {x['viewer']} sees {x['hero']}: late {x['late']} ms, off {x['off']:.2f}, "
              f"worst {x['worst']:.2f}, still {x['still']:.0%} of {x['ran']} looks")
    rates = [traffic(t) for t in texts]
    for i, r in enumerate(rates, a.first - 1):
        if r:
            print(f"console {i + 1}: {r[0]:.1f} kB/s out, {r[1]:.1f} in, {r[2]:.0f} datagrams/s out, {r[3]:.0f} in")
    (a.out / "online.json").write_text(json.dumps(
        {"players": a.players, "map": a.map, "mode": a.mode, "link": a.link, "pairs": pairs, "traffic": rates, "wrong": wrong},
        indent=1) + "\n")
    print("\n".join(wrong) if wrong else "ok", f"({a.out})")
    return 1 if wrong else 0


if __name__ == "__main__":
    raise SystemExit(main())
