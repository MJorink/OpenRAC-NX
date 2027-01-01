#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Plays every level and every mission of Deadlocked with a seeded player and lists what broke.

    python3 port/tools/game_checks/rac4/sweep.py run --exe <openrac-rac4-ntsc> --data <data> --levels <levels>
        --out DIR [--seed 1] [--passes safe,mortal] [--only 1,4:3,21-35] [--jobs 4] [--through "slot.sh"]
        [--headless | --software] [--again]
    python3 port/tools/game_checks/rac4/sweep.py one ... --case LEVEL[:MISSION]:PASS:SEED   one run again
    python3 port/tools/game_checks/rac4/sweep.py report DIR --exe <openrac-rac4-ntsc>       the tables again

One hidden, muted run (hidden_run.py) a mission and pass, each about 75 seconds of the game's time.
OPENRAC_RAC4_NEXT starts the mission; the player's pad is worked out from the seed, the level, the
mission and the pass alone (pad()), so the same case is the same pad: he walks, looks round, jumps,
shoots, changes weapons, gives the bots orders, and opens the pause menu and its pages. In `safe` his
health is filled up each tick; in `mortal` it is not, and he is put under the level now and then, so
he dies and starts again. A `trip` goes through five levels in one run. A multiplayer
map is a match of LOCAL PLAY, started through the menus with two to four pads. OPENRAC_STUCK ends a run that hangs with the place it hangs in.

Of each run is kept: how it ended, the crash report, the log's warnings, the memory it held second by
second, the pictures that are nearly one colour while the game is played, and a sheet. OUT/table.txt
has a line a level with a letter a mission, OUT/faults.tsv the crashes and hangs, those with the same
calls in one row with the case that repeats them, OUT/lines.tsv the log's warnings by how many runs
had them, OUT/looks.tsv the runs worth a look: memory that grows, flat pictures, a level never
reached, a hero who never moved, a run that ended early.

--headless draws nothing (OPENRAC_NO_RENDER): crashes and hangs only, for a computer without a
graphics card. --software draws the kept pictures alone, on the processor: the same with a sheet, and what
crashes while drawing. --through is a command each run is started through, for a queue several people share.
Runs that OUT has already are not played again, unless --again; those the system
ended for want of memory (k) are. A game takes about 1.6 GB: choose --jobs by that. Exit status 0 without a fault.
"""

from __future__ import annotations

import argparse
import bisect
import json
import random
import re
import shlex
import shutil
import subprocess
import sys
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(1, str(Path(__file__).resolve().parents[2] / "regress"))
import hidden_run  # noqa: E402
from routes import mask  # noqa: E402

PASSES = ("safe", "mortal", "trip")
NEXT_FRAME = 60        # when the boot program is told to go to the level
FIRST_PRESS = 200      # the load is under way: presses during it are part of the check
MENU_PRESS = 700       # the title is up
FRAMES = 4800          # a run's length: the load and about 75 seconds
STUCK = 20             # seconds without a frame that make a hang
SHOT_EVERY = 240
PAUSE_ROWS = 7         # WEAPONS, CHALLENGES, PLANETS, EQUIPMENT, HELP, OPTIONS, EXTRAS
MATCH_ROWS = 5         # CAMERA, LEFT/RIGHT, UP/DOWN, SPEED, VIBRATION; then QUIT
LEAVING_ROWS = (1, 2, 5)  # pages with a row that leaves the level: only looked through
UNDER = -2000.0        # a height no level reaches down to
SPLIT = 20             # a split-screen copy runs under its level's own number, this much less
AGAIN = 1000           # when a mission of the first level is asked for again: a new game's first entry is its lesson
FIRST_LEVELS = (1, 21)
FIRST_MAP = 41         # the multiplayer maps from here on, SPLIT more for a split screen
MATCH_FRAMES = 8400    # a match's length: the menus, STAGING, the load and about 75 seconds
MATCH_PLAY = 3300      # his pad starts to play here: the map is loading
TRIP = 5               # levels a trip goes through
STAY = 1100            # frames in each, its load among them
PLAY = 0               # the game's mode while a level is played
FLAT = 0.985           # the part of a picture in one colour that makes it flat
GROWTH_MB = 250        # memory gained over the second half of a run
SETTINGS = {"window_size": "854x480"}
# What a processor draws in good time: the game's own picture, small.
SOFTWARE = {"window_size": "640x360", "msaa": "1", "anisotropy": "1", "enhanced_graphics": "0", "texture_pack": "0"}

# The rows in use of each level's list of challenges (the disc's level index, 0x20 bytes a row, a first word of -1
# in an empty one), which is what OPENRAC_RAC4_NEXT's mission counts: the game reads no mission data for an
# empty row (func_004636C8) and stops (func_L00_006965E0). The co-op copies have the same lists.
MISSIONS = {
    1: (*range(7), *range(8, 27), 28, 34, *range(36, 42), 43, 44), 2: range(7), 4: (0, 1, 2, 3, 5, 6),
    5: (*range(7), 8, 9, 10), 6: range(7), 7: range(6), 8: range(6), 10: range(5), 11: range(4),
    13: (0, 1, 2, 3, 5, 6), 14: range(4), 15: range(4)}

# How a run ended, as the table shows it.
LETTERS = {"ok": ".", "crash": "C", "hang": "H", "slow": "s", "ended": "e", "killed": "k"}


@dataclass(frozen=True)
class Case:
    """One run: a level, its mission (-1 none), the pass and the seed."""

    level: int
    mission: int
    way: str
    seed: int

    @property
    def name(self) -> str:
        """The run's folder and how the reports call it."""
        mission = "" if self.mission < 0 else f"-m{self.mission:02}"
        return f"l{self.level:02}{mission}-{self.way}-s{self.seed}"

    @property
    def text(self) -> str:
        """What --case takes."""
        mission = "" if self.mission < 0 else f"{self.mission}:"
        return f"{self.level}:{mission}{self.way}:{self.seed}"


def read_case(text: str) -> Case:
    """LEVEL[:MISSION]:PASS:SEED."""
    parts = text.split(":")
    if len(parts) not in (3, 4) or parts[-2] not in PASSES:
        raise argparse.ArgumentTypeError(f"{text}: expected LEVEL[:MISSION]:PASS:SEED")
    return Case(int(parts[0]), int(parts[1]) if len(parts) == 4 else -1, parts[-2], int(parts[-1]))


def missions(levels: Path) -> dict[int, list[int]]:
    """Each level the export has and its missions (none: the level has no list). The loading flights (95 and
    up) are worlds, not levels."""
    numbers = sorted(int(folder.name[6:]) for folder in levels.glob("level_*"))
    return {n: list(MISSIONS.get(n - SPLIT if 20 < n < 40 else n, ())) for n in numbers if n < 90}


def chosen(text: str, all_levels: dict[int, list[int]]) -> list[tuple[int, int]]:
    """The (level, mission) pairs TEXT names: `4`, `4:3`, `21-35`, with commas; empty for all."""
    pairs = [(level, m) for level, ms in all_levels.items() for m in (ms or [-1])]
    if not text:
        return pairs
    wanted = []
    for part in text.split(","):
        level, _, mission = part.partition(":")
        first, _, last = level.partition("-")
        wanted += [p for p in pairs if int(first) <= p[0] <= int(last or first) and mission in ("", str(p[1]))]
    return list(dict.fromkeys(wanted))


class Pad:
    """An OPENRAC_PRESS script being written: `at` is the frame reached."""

    def __init__(self, rng: random.Random, at: int):
        self.rng, self.at, self.entries = rng, at, []

    def tap(self, button: str, after: int, hold: int = 4) -> None:
        """Presses BUTTON, then waits until AFTER frames have gone by."""
        self.entries.append(f"{self.at}:{mask(button):x}:{hold}")
        self.at += after

    def walk(self) -> None:
        """One to three seconds in one direction, mostly ahead, with buttons on the way."""
        rng, length = self.rng, self.rng.randrange(50, 180)
        ahead = rng.choice((0, 0, 0, 20, 128, 255))
        aside = rng.choice((128, 128, 128, 30, 225, 0, 255))
        turn = rng.choice((128, 128, 60, 200, 0, 255))
        tilt = rng.choice((128, 128, 128, 90, 170))
        self.entries.append(f"{self.at}:0:{length}:{aside}:{ahead}:{turn}:{tilt}")
        end, now = self.at + length, self.at
        while (now := now + rng.randrange(8, 45)) < end - 8:
            button, hold = rng.choice(DOES)
            self.entries.append(f"{now}:{mask(button):x}:{hold}")
            now += hold
        self.at = end

    def weapon(self) -> None:
        """The quick select: held, another weapon pointed at with the stick, let go."""
        x, y = self.rng.choice(((0, 128), (255, 128), (128, 0), (128, 255), (30, 30), (225, 225)))
        self.entries.append(f"{self.at}:{mask('triangle'):x}:30")
        self.entries.append(f"{self.at + 12}:0:14:{x}:{y}:{x}:{y}")
        self.at += 40

    def pause(self, match: bool) -> None:
        """The pause menu (a MATCH's own, whose sixth row leaves it), down to one of its pages, about in it, and
        back out with Triangle alone (Start would open the menu again if something had closed it)."""
        row = self.rng.randrange(MATCH_ROWS if match else PAUSE_ROWS)
        self.at += 10
        self.tap("start", 50)
        for _ in range(row):
            self.tap("down", 12)
        self.tap("cross", 50)
        looks = ["up", "down", "left", "right", "r1", "l1"] + (["cross"] if row not in LEAVING_ROWS and not match else [])
        for _ in range(self.rng.randrange(3, 9)):
            self.tap(self.rng.choice(looks), self.rng.randrange(12, 30))
        for _ in range(4):
            self.tap("triangle", 24)

    def to_match(self, players: int, mode: int, place: int, player: int) -> None:
        """LOCAL PLAY from the title to the match's start: the MODEth game type, the PLACEth map of the list,
        PLAYERS players. Every pad's script counts the same frames; only PLAYER's own presses are written."""
        def tap(who: tuple[int, ...], button: str, after: int) -> None:
            before = len(self.entries)
            self.tap(button, after)
            if player not in who:
                del self.entries[before:]

        first, everyone = (0,), tuple(range(players))
        for button, after in (("start", 124), ("down", 44), ("down", 44), ("cross", 904), ("down", 44), ("cross", 164),
                              *[("right", 24)] * mode, ("down", 44), *[("right", 24)] * place, ("circle", 204)):
            tap(first, button, after)
        for other in everyone[1:]:
            tap((other,), "square", 34)
        for other in everyone[1:]:
            for _ in range(other):  # a colour of his own
                tap((other,), "right", 24)
            if other % 2:
                tap((other,), "down", 24)  # the other team, where there are teams
        tap(everyone, "cross", 64)
        tap(first, "cross", 34)

    def menus(self, end: int) -> None:
        """The front end: rows and pages at random, forward more than back."""
        self.tap("start", 120)
        while self.at < end:
            button = self.rng.choice(("cross",) * 4 + ("down",) * 4 + ("up", "left", "right", "triangle", "circle"))
            self.tap(button, self.rng.randrange(20, 90))


# What he does while he walks: a button and how long it is held. A jump alone and held, the wrench,
# shots short and long, the other hand's buttons, the bots' orders on the direction buttons.
DOES = (("cross", 4), ("cross", 24), ("square", 6), ("r1", 4), ("r1", 30), ("r1", 60), ("circle", 8), ("l1", 20),
        ("r2", 20), ("l2", 30), ("up", 5), ("down", 5), ("left", 5), ("right", 5), ("triangle", 4), ("cross", 4))


def trip(case: Case) -> list[tuple[int, int]]:
    """The levels a trip goes through, each with a mission: CASE's first, then others at random, one played
    alone after one in a split screen and the same level twice among them."""
    rng = random.Random(f"{case.name}/trip")
    levels = [case.level] + [rng.choice([*MISSIONS]) + SPLIT * (rng.random() < 0.3) for _ in range(TRIP - 1)]
    return [(level, rng.choice(MISSIONS[(level - 1) % SPLIT + 1])) for level in levels]


def match(case: Case) -> tuple[int, int, int]:
    """A map's match: the players (two; three or four on the split-screen copies), the game type's place in its
    list and the map's in its own, which the type shortens: which map came is in the result."""
    rng = random.Random(f"{case.name}/match")
    return (2 if case.level < FIRST_MAP + SPLIT else rng.choice((3, 4)), rng.randrange(5),
            (case.level - FIRST_MAP) % SPLIT)


def pad(case: Case, frames: int, player: int = 0) -> str:
    """OPENRAC_PRESS's text for CASE (OPENRAC_PRESS2's for player 1): the same for the same case."""
    rng = random.Random(f"{case.name}/{player}")
    if case.level == 0:
        script = Pad(rng, MENU_PRESS)
        script.menus(frames)
        return ",".join(script.entries)
    if case.level >= FIRST_MAP:
        script = Pad(rng, MENU_PRESS)
        script.to_match(*match(case), player)
        script.at = max(script.at, MATCH_PLAY) + 7 * player
    else:
        script = Pad(rng, FIRST_PRESS + 7 * player)
    pauses = [] if player else [rng.randrange(frames * n // 8, frames * (n + 1) // 8) for n in (2, 4, 6)]
    while script.at < frames:
        if pauses and script.at >= pauses[0]:
            pauses.pop(0)
            script.pause(case.level >= FIRST_MAP)
        elif rng.random() < 0.15:
            script.weapon()
        else:
            script.walk()
    return ",".join(script.entries)


def environment(case: Case, frames: int, drawn: str = "") -> dict[str, str]:
    """The names a run of CASE is started with, beside the hidden run's own. DRAWN: OPENRAC_NO_RENDER's value for a
    computer without a graphics card (`1` nothing is drawn, `shots` the kept pictures alone)."""
    rng = random.Random(f"{case.name}/env")
    env = {"OPENRAC_STUCK": str(STUCK), "OPENRAC_FOCUSED_PACING": "1",
           "OPENRAC_RAC4_LOAD_SECONDS": "2", "OPENRAC_PRESS": pad(case, frames)}
    if drawn:
        env |= {"OPENRAC_NO_RENDER": drawn, "OPENRAC_SOFTWARE_GL": "1", "SDL_VIDEODRIVER": "offscreen"}
    if case.level == 0:
        return env
    if case.level >= FIRST_MAP:
        players = match(case)[0]
    else:
        players = 2 if case.level > SPLIT else 1  # the split-screen copies
        there = f":{case.level}" + (f":{case.mission}" if case.mission >= 0 else "")
        env["OPENRAC_RAC4_NEXT"] = f"{NEXT_FRAME}{there}" + (f",{AGAIN}{there}" if case.level in FIRST_LEVELS else "")
        if case.way == "trip":
            stops = trip(case)
            players = 2 if any(level > SPLIT for level, _ in stops) else 1
            env["OPENRAC_RAC4_NEXT"] = ",".join(f"{NEXT_FRAME + STAY * i}:{level}:{mission}"
                                                for i, (level, mission) in enumerate(stops))
    for player in range(1, players):
        env[f"OPENRAC_PRESS{player + 1}"] = pad(case, frames, player)
    if rng.random() < 0.8:
        env["OPENRAC_SKIP_SCENES"] = "1"
    if case.way != "mortal":
        env |= {"OPENRAC_INVINCIBLE": "1", "OPENRAC_GIVE": "all,bolts:500000"}
    else:
        late = MATCH_PLAY if case.level >= FIRST_MAP else 0
        env["OPENRAC_TELEPORT"] = ",".join(f"{late + at}:100:100:{UNDER:.0f}" for at in (rng.randrange(900, 1500),
                                                                                         rng.randrange(2300, 3000)))
    return env


# --- What a run left behind -------------------------------------------------------------------

CALL = re.compile(r"^(\S*?)\(([^()]*)\+0x([0-9a-f]+)\) \[")
# One call ends in the handler's part of the report: the signal's way back into the program.
HANDLER = 8


def calls(report: str) -> list[tuple[str, int]]:
    """A crash report's backtrace as (file, offset in it), the newest first, without the handler's own."""
    found, inside = [], False
    for line in report.splitlines():
        if line.startswith("Backtrace"):
            inside = True
        elif inside:
            call = CALL.match(line)
            if not call:
                break
            found.append((Path(call[1]).name, int(call[3], 16)))
    for i, (file, _) in enumerate(found[:HANDLER]):
        if file.startswith("libc.so"):
            return found[i + 1:]
    return found


class Symbols:
    """A program's functions by address."""

    def __init__(self, listing: str):
        rows = []
        for line in listing.splitlines():
            address, _, rest = line.partition(" ")
            kind, _, name = rest.partition(" ")
            if address and kind in "tTwW" and name:
                rows.append((int(address, 16), name))
        rows.sort()
        self.at, self.names = [r[0] for r in rows], [r[1] for r in rows]

    @classmethod
    def of(cls, exe: Path) -> Symbols:
        """The functions of the program EXE."""
        return cls(subprocess.run(["nm", "-C", "--defined-only", str(exe)], capture_output=True, text=True,
                                  check=True).stdout)

    def name(self, offset: int) -> str:
        """The function OFFSET is in."""
        i = bisect.bisect_right(self.at, offset) - 1
        return self.names[i].partition("(")[0] if i >= 0 else "?"


def named(report: str, exe_name: str, symbols: Symbols) -> list[str]:
    """The names of a report's calls, one that calls itself once. A caller's offset is the call's end, which
    may be the next function's start."""
    names = []
    for i, (file, offset) in enumerate(calls(report)):
        name = symbols.name(offset - (i > 0)) if file == exe_name else file
        if not names or names[-1] != name:
            names.append(name)
    return names


def reason(report: str) -> str:
    """Why the report was written, without the addresses that differ from run to run."""
    line = next((l for l in report.splitlines() if l.startswith("Reason:")), "")
    return re.sub(r"0x[0-9A-Fa-f]{6,}", "0x..", line[7:].strip())


def game_line(crash: Path) -> str:
    """Where the game was, as the crash report says it."""
    lines = crash.read_text(errors="replace").splitlines() if crash.exists() else []
    return next((line[5:].strip() for line in lines if line.startswith("Game:")), "")


def fault_key(kind: str, why: str, names: list[str]) -> str:
    """What makes two crashes one fault: the first three calls (and the reason, without any calls)."""
    return f"{kind}: " + (" < ".join(names[:3]) or why)


NOISE = re.compile(r"^\s*\+\d+ us \[")
WORTH = re.compile(r"\[(warning|warn|error)\]|assert|unsupported|not found|no image|cannot|could not|missing|"
                   r"has no C|call to code|failed|invalid", re.I)


def worth_lines(log: str) -> Counter[str]:
    """The log's warnings, errors and complaints, numbers left out so that the same ones count together."""
    found: Counter[str] = Counter()
    for line in log.splitlines():
        if line.startswith("====") and "report" in line:
            break
        if not NOISE.match(line) and WORTH.search(line):
            line = re.sub(r"/\S*/", "", line.strip())
            line = re.sub(r"\b(0x)?[0-9a-f]*\d[0-9a-f]{4,}\b|\b\d+(\.\d+)?\b", "#", line)
            found[line[:220]] += 1
    return found


def followed(trace: Path, level: int) -> dict:
    """What a run's trace says: whether and when the level came, control, the frames in play, how far the
    hero got, the most he moved, and each frame's mode for the pictures."""
    out = {"reached": None, "came": None, "visited": [], "control": None, "left": None, "last": -1, "modes": {}, "moved": 0.0, "states": 0}
    modes: Counter[int] = Counter()
    of_frame: dict[int, int] = {}
    before, states = None, set()
    if trace.exists():
        for text in trace.open(errors="replace"):
            try:
                line = json.loads(text)
            except json.JSONDecodeError:
                break
            frame, out["last"] = line["f"], line["f"]
            if line.get("lv") is not None and line["lv"] not in out["visited"][-1:]:
                out["visited"].append(line["lv"])
            here = line.get("lv") in (level, level - SPLIT) or level >= FIRST_MAP and (line.get("lv") or 0) >= FIRST_MAP
            if here and out["reached"] is None:
                out["reached"], out["came"] = frame, line["lv"]
            if here and out["control"] is None and line.get("c") is not None:
                out["control"] = frame
            if not here and out["reached"] is not None and out["left"] is None:
                out["left"] = frame
            modes[line.get("m", -1)] += 1
            of_frame[frame] = line.get("m", -1) if here and line.get("c") is not None else -1
            place = line.get("hp")
            if place and None not in place:
                states.add(line.get("hs"))
                if before:
                    step = sum((a - b) ** 2 for a, b in zip(place, before)) ** 0.5
                    out["moved"] += step if step < 5 else 0  # farther is a new start, not a walk
                before = place
            else:
                before = None
    out |= {"modes": dict(modes), "moved": round(out["moved"], 1), "states": len(states), "of_frame": of_frame}
    return out


def one_colour(path: Path) -> float:
    """The part of a picture that is in its commonest colour (steps of 16)."""
    from PIL import Image

    try:
        small = Image.open(path).convert("RGB").resize((96, 54))
    except OSError:
        return 0.0
    counts = Counter((r >> 4, g >> 4, b >> 4) for r, g, b in small.getdata())
    return counts.most_common(1)[0][1] / (96 * 54)


def memory_growth(samples: list[int]) -> int:
    """Megabytes gained over the second half of a run: a level's own load is over by then."""
    if len(samples) < 8:
        return 0
    half = samples[len(samples) // 2:]
    quarter = max(1, len(half) // 4)
    return round(sum(half[-quarter:]) / quarter - sum(half[:quarter]) / quarter)


def resident(pid: int) -> int:
    """The megabytes a process holds, on Linux; 0 elsewhere."""
    try:
        for line in Path(f"/proc/{pid}/status").read_text().splitlines():
            if line.startswith("VmRSS:"):
                return int(line.split()[1]) >> 10
    except OSError:
        pass
    return 0


def out_of_memory(events: Path | None = None) -> int:
    """How many programs the system has ended for want of memory in this one's control group (Linux; else 0)."""
    try:
        if events is None:
            group = Path("/proc/self/cgroup").read_text().strip().rpartition(":")[2]
            events = Path("/sys/fs/cgroup" + group) / "memory.events"
        return sum(int(line.split()[1]) for line in events.read_text().splitlines() if line.startswith("oom_kill "))
    except OSError:
        return 0


def ran(log: str) -> int:
    """The frames a run that ended well says it drew."""
    said = re.findall(r"\] (\d+) frames, \d+ a second", log)
    return int(said[-1]) if said else 0


def outcome(status: str, code: int | None, crashed: bool, whole: bool, starved: bool = False) -> str:
    """hidden_run's status as the table's: a hang is the stuck check's exit, a run stopped while its frames
    still came is slow, one that left by itself before the whole of its frames ended. STARVED: the system ended a
    program for want of memory meanwhile, which with no crash report was this one: no fault of the game's."""
    if not crashed and not whole and (code in (-9, 137) and status != "stopped" or starved):
        return "killed"
    if code == 4:
        return "hang"
    if status == "crash" or crashed:
        return "crash"
    if whole:
        return "ok"
    return "slow" if status == "stopped" else status


def play(case: Case, a: argparse.Namespace) -> dict:
    """Plays CASE into its folder of OUT and keeps what the reports need."""
    out = a.out / case.name
    out.mkdir(parents=True, exist_ok=True)
    (out / "crash.txt").unlink(missing_ok=True)
    hidden_run.nobody_plays()  # the sweep is long: someone may have started one since
    memory: list[int] = []
    exe, starved = a.exe.resolve(), out_of_memory()
    frames = max(a.frames, MATCH_FRAMES if case.level >= FIRST_MAP else STAY * TRIP + 200 if case.way == "trip" else 0)
    result = hidden_run.run(
        exe, a.data.resolve(), a.levels.resolve(), out, frames=frames, every=SHOT_EVERY, start=SHOT_EVERY,
        seconds=a.seconds, most=a.seconds, alone=False, settings=SOFTWARE if a.software else SETTINGS,
        env=environment(case, frames, "1" if a.headless else "shots" if a.software else ""),
        args=shlex.split(a.game_args),
        watch=lambda pid: memory.append(resident(pid)))
    log = result.log.read_text(errors="replace")
    named_report = re.search(r"crash-[\d_-]+\.txt", log)
    report = a.data / "crashes" / named_report[0] if named_report else None
    if report and report.exists():
        shutil.copy(report, out / "crash.txt")
    way = followed(out / "trace.jsonl", case.level)
    of_frame = way.pop("of_frame")
    flat = [f for f, p in result.shots.items() if of_frame.get(f) == PLAY and one_colour(p) > FLAT]
    kept = {"case": case.text, "level": case.level, "mission": case.mission, "way": case.way, "seed": case.seed,
            "outcome": outcome(result.status, result.exit_code, (out / "crash.txt").exists(),
                               ran(log) >= frames, out_of_memory() > starved),
            "exit": result.exit_code, "game": game_line(out / "crash.txt"), "seconds": result.seconds,
            "memory": memory[::5], "most_mb": max(memory, default=0),
            "growth_mb": memory_growth(memory), "flat": flat, "lines": worth_lines(log), **way}
    # The sheet stays, the pictures only where one is to be looked at; the trace is long.
    if not flat:
        shutil.rmtree(out / "shots", ignore_errors=True)
    (out / "trace.jsonl").unlink(missing_ok=True)
    (out / "result.json").write_text(json.dumps(kept, indent=1) + "\n")
    return kept


# --- The reports ------------------------------------------------------------------------------


def looks(r: dict) -> list[str]:
    """Why a run without a crash is worth a look."""
    why = []
    if r["growth_mb"] > GROWTH_MB:
        why.append(f"memory +{r['growth_mb']} MB in the second half")
    if len(r["flat"]) >= 2:
        why.append("one colour while playing at " + ", ".join(map(str, r["flat"][:6])))
    if r["level"] and r["outcome"] in ("ok", "slow"):
        if r["reached"] is None:
            why.append("the level never came")
        elif r["control"] is None:
            why.append("never under control")
        elif r["moved"] < 2:
            why.append("the hero never moved")
    if r["outcome"] in ("ended", "slow"):
        why.append(f"{r['outcome']} at frame {r['last']}")
    return why


def table(results: list[dict]) -> str:
    """A line a level and pass, a letter a mission; the worst of a mission's runs."""
    order = "HCeks."
    cells: dict[tuple, str] = {}
    for r in results:
        key, letter = (r["level"], r["way"], r["mission"]), LETTERS.get(r["outcome"], "?")
        cells[key] = min(cells.get(key, "."), letter, key=order.index)
    lines = ["level pass    missions from 0 on (or the level's one run)      . ok  C crash  H hang  s slow  e ended  k killed, no memory"]
    for level, way in sorted({(k[0], k[1]) for k in cells}, key=lambda k: (k[0], PASSES.index(k[1]))):
        row = {m: c for (lv, w, m), c in cells.items() if (lv, w) == (level, way)}
        text = "".join(row.get(m, " ") for m in range(min(row), max(row) + 1))
        text = " ".join(text[i:i + 10] for i in range(0, len(text), 10))
        lines.append(f"{level:5} {way:7} {text}")
    return "\n".join(lines) + "\n"


def write_reports(out: Path, exe: Path) -> int:
    """The tables of every run in OUT; how many faults there are."""
    results, faults, symbols = [], {}, None
    for path in sorted(out.glob("*/result.json")):
        r = json.loads(path.read_text())
        results.append(r)
        if r["outcome"] not in ("crash", "hang"):
            continue
        crash = path.parent / "crash.txt"
        report = crash.read_text(errors="replace") if crash.exists() else ""
        symbols = symbols or Symbols.of(exe)
        names, why = named(report, exe.name, symbols), reason(report) or f"exit {r['exit']}, no report"
        fault = faults.setdefault(fault_key(r["outcome"], why, names), {"runs": [], "why": why, "names": names})
        fault["runs"].append(r)
    ranked = sorted(faults.items(), key=lambda f: -len(f[1]["runs"]))
    for _, fault in ranked:
        fault["runs"].sort(key=lambda r: r["last"])  # the soonest is the one to repeat
    with (out / "faults.tsv").open("w") as f:
        f.write("runs\tfault\treason\trepeat with\tgame\twhere\tcalls\n")
        for key, fault in ranked:
            runs = fault["runs"]
            where = " ".join(sorted({f"{r['level']}" + (f":{r['mission']}" if r["mission"] >= 0 else "") for r in runs}))
            f.write("\t".join((str(len(runs)), key, fault["why"], runs[0]["case"], runs[0].get("game", ""), where,
                               " < ".join(fault["names"][:12]))) + "\n")
    lines: dict[str, list[dict]] = {}
    for r in results:
        for line in r["lines"]:
            lines.setdefault(line, []).append(r)
    with (out / "lines.tsv").open("w") as f:
        f.write("runs\ttimes\tfirst case\tline\n")
        for line, runs in sorted(lines.items(), key=lambda x: -len(x[1])):
            f.write(f"{len(runs)}\t{sum(r['lines'][line] for r in runs)}\t{runs[0]['case']}\t{line}\n")
    with (out / "looks.tsv").open("w") as f:
        f.write("case\twhy\n")
        f.writelines(f"{r['case']}\t{'; '.join(why)}\n" for r in results if (why := looks(r)))
    counts = Counter(r["outcome"] for r in results)
    text = table(results) + "\n" + ", ".join(f"{n} {what}" for what, n in counts.most_common()) + "\n\n"
    text += "".join(f"{len(f['runs']):4}  {key}   [{f['why']}]   repeat: --case {f['runs'][0]['case']}\n" for key, f in ranked)
    (out / "table.txt").write_text(text)
    print(text)
    return len(faults)


def finished(result: Path) -> bool:
    """Whether a case has been played: one the system ended for want of memory has not."""
    return result.exists() and json.loads(result.read_text())["outcome"] != "killed"


def run_all(a: argparse.Namespace) -> int:
    """Every case of the sweep, --jobs at once, each a process of its own; then the reports."""
    hidden_run.nobody_plays()
    a.out.mkdir(parents=True, exist_ok=True)
    cases = [Case(level, mission, way, a.seed) for way in a.passes.split(",")
             for level, mission in chosen(a.only, missions(a.levels))]
    # A trip is by its first level, whatever the mission; the front end and the maps start none.
    cases = list(dict.fromkeys(Case(c.level, -1, c.way, c.seed) if c.way == "trip" else c for c in cases
                               if c.way != "trip" or 0 < c.level < FIRST_MAP))
    if not a.again:
        cases = [c for c in cases if not finished(a.out / c.name / "result.json")]
    given = ["--exe", a.exe, "--data", a.data, "--levels", a.levels, "--out", a.out, "--frames", a.frames,
             "--seconds", a.seconds, f"--game-args={a.game_args}",
             *(["--headless"] if a.headless else ["--software"] if a.software else [])]

    def start(case: Case) -> None:
        command = [*shlex.split(a.through), sys.executable, __file__, "one", *map(str, given), "--case", case.text]
        done = subprocess.run(command, capture_output=True, text=True, check=False)
        print((done.stdout.strip() or f"{case.text}: the run did not start: {done.stderr.strip()[-300:]}"), flush=True)

    with ThreadPoolExecutor(a.jobs) as pool:
        list(pool.map(start, cases))
    return write_reports(a.out, a.symbols or a.exe)


def main(argv: list[str] | None = None) -> int:
    """Sweeps, plays one case, or writes the reports."""
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = p.add_subparsers(dest="command", required=True)
    for name, what in (("run", "the whole sweep"), ("one", "one case")):
        c = commands.add_parser(name, help=what)
        for path in ("exe", "data", "levels", "out"):
            c.add_argument(f"--{path}", type=Path, required=True)
        c.add_argument("--frames", type=int, default=FRAMES)
        c.add_argument("--seconds", type=float, default=170.0)
        how = c.add_mutually_exclusive_group()
        how.add_argument("--headless", action="store_true", help="draw nothing")
        how.add_argument("--software", action="store_true", help="draw the kept pictures alone, without a graphics card")
        c.add_argument("--game-args", default="", help="more of the game's own options")
        if name == "one":
            c.add_argument("--case", type=read_case, required=True)
        else:
            c.add_argument("--symbols", type=Path, help="the program itself, where --exe is a script that starts it")
            c.add_argument("--seed", type=int, default=1)
            c.add_argument("--passes", default=",".join(PASSES[:2]), help="safe, mortal and trip, with commas")
            c.add_argument("--only", default="")
            c.add_argument("--jobs", type=int, default=4)
            c.add_argument("--through", default="")
            c.add_argument("--again", action="store_true")
    r = commands.add_parser("report", help="the tables of a sweep's folder again")
    r.add_argument("out", type=Path)
    r.add_argument("--exe", type=Path, required=True)
    a = p.parse_args(argv)
    if a.command == "report":
        return 1 if write_reports(a.out, a.exe) else 0
    if a.command == "run":
        return 1 if run_all(a) else 0
    kept = play(a.case, a)
    print(f"{a.case.text}: {kept['outcome']}, exit {kept['exit']}, {kept['seconds']} s, frame {kept['last']}, "
          f"level {kept['came']}, control at {kept['control']}, moved {kept['moved']}, {kept['most_mb']} MB", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
