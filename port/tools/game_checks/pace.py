#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Checks that a game runs at the same speed whatever its frame rate, and reports its frame times.

    python3 port/tools/game_checks/pace.py --game rac4-ntsc --exe <openrac-GAME> --data <data> --levels <levels>
        [--level N | --env OPENRAC_RAC4_NEXT=60:4] [--press ...] [--rates original,60,unlimited]
        [--from 900] [--frames 1500] [--out build/pace]

One hidden, muted run (hidden_run.py) in real time at each frame rate, with the same presses, each
writing the frame dump (docs/port/DEBUGGING.md, "The frame dump") and the trace. From the frame
--from on, once the level is up:

- the game's ticks a second must be the disc's (60 for NTSC-U and the 60 Hz PAL games) within 2 %,
  at every rate;
- the hero must stand at the same place on the same tick as in the first run, within 0.05 units (a
  game whose random numbers do not follow the tick can differ: --drift N);
- a rate above the tick's must draw frames between the ticks.

Run it on a computer with nothing else to do: one that cannot keep up runs the game slowly, and the
check fails as it should.

The report (OUT/report.md) has each run's frames a second and its frame time: the median, the 99th
percentile, the worst, the frames over 1.5 times the median, and the game's own time a tick. The
times are this computer's, and say nothing about another. Exit status 0 when the checks pass.
"""

from __future__ import annotations

import argparse
import json
import math
import statistics
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import hidden_run  # noqa: E402

RATES = ("original", "60", "unlimited")
TOLERANCE = 0.02     # of the ticks a second
DRIFT = 0.05         # units between the heroes of two runs
WALK = "60:0:120:128:0"  # after --from: forward for two seconds


def read_lines(path: Path) -> list[dict]:
    """The JSON lines of a file; one cut short by the run's end is left out."""
    out: list[dict] = []
    if path.exists():
        for line in path.read_text(errors="replace").splitlines():
            try:
                out.append(json.loads(line))
            except json.JSONDecodeError:
                break
    return out


def percentile(values: list[float], part: float) -> float:
    """The value PART of the way through the sorted values (nearest rank)."""
    ordered = sorted(values)
    return ordered[min(len(ordered) - 1, max(0, math.ceil(part * len(ordered)) - 1))]


def measure(frames: list[dict], first: int) -> dict | None:
    """The pace of a frame dump from tick FIRST on, or None when too little of it is left."""
    kept = [f for f in frames if f.get("tick", -1) >= first]
    ticks = [f for f in kept if f.get("kind") == "tick"]
    if len(ticks) < 30 or ticks[-1]["t"] <= ticks[0]["t"]:
        return None
    seconds = ticks[-1]["t"] - ticks[0]["t"]
    times = [f["frame_ms"] for f in kept]
    middle = statistics.median(times)
    game = [f["game_ms"] for f in ticks if f.get("game_ms") is not None]
    return {
        "ticks_a_second": (ticks[-1]["tick"] - ticks[0]["tick"]) / seconds,
        "frames_a_second": (len([f for f in kept if ticks[0]["t"] <= f["t"] <= ticks[-1]["t"]]) - 1) / seconds,
        "between": sum(f.get("kind") == "between" for f in kept),
        "median_ms": middle, "p99_ms": percentile(times, 0.99), "worst_ms": max(times),
        "slow": sum(t > 1.5 * middle for t in times), "frames": len(times),
        "game_ms": statistics.median(game) if game else None,
    }


def hero_places(trace: list[dict]) -> dict[int, list[float]]:
    """The hero's place by window frame; a frame that kept the last picture is left out."""
    return {t["f"]: t["hp"] for t in trace if t.get("hp") and None not in t["hp"] and not t.get("k")}


def drift(a: dict[int, list[float]], b: dict[int, list[float]], first: int) -> tuple[float, int] | None:
    """The farthest the two runs' heroes are apart on one frame from FIRST on, and that frame."""
    apart = [(math.dist(a[f], b[f]), f) for f in a if f >= first and f in b]
    return max(apart, default=None)


def judge(results: dict[str, dict], tick_rate: float, most_drift: float) -> list[str]:
    """What is wrong with the runs, by rate: {"status", "pace", "drift"}."""
    problems = []
    for rate, r in results.items():
        if r["status"] != "ok":
            problems.append(f"{rate}: the run ended as {r['status']}")
        pace = r["pace"]
        if pace is None:
            problems.append(f"{rate}: too few ticks to measure")
            continue
        if abs(pace["ticks_a_second"] / tick_rate - 1) > TOLERANCE:
            problems.append(f"{rate}: {pace['ticks_a_second']:.2f} ticks a second, not {tick_rate:g}")
        faster = rate == "unlimited" or (rate.isdigit() and int(rate) > tick_rate)
        if faster and pace["between"] == 0:
            problems.append(f"{rate}: no frame was drawn between ticks")
        if r["drift"] is not None and r["drift"][0] > most_drift:
            problems.append(f"{rate}: the hero is {r['drift'][0]:.2f} units off at frame {r['drift'][1]}")
    return problems


def table(results: dict[str, dict], problems: list[str], game: str) -> str:
    """The report."""
    lines = [f"# {game}: pace and frame times", "",
             "| Frame rate | Ticks/s | Frames/s | Between | Median ms | 99 % ms | Worst ms | Slow frames | Game ms | Hero off |",
             "| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |"]
    for rate, r in results.items():
        p = r["pace"]
        if p is None:
            lines.append(f"| {rate} | {r['status']} |" + " |" * 8)
            continue
        off = "-" if r["drift"] is None else f"{r['drift'][0]:.3f}"
        own = "-" if p["game_ms"] is None else f"{p['game_ms']:.2f}"
        lines.append(f"| {rate} | {p['ticks_a_second']:.2f} | {p['frames_a_second']:.1f} | {p['between']} | "
                     f"{p['median_ms']:.2f} | {p['p99_ms']:.2f} | {p['worst_ms']:.2f} | {p['slow']} of {p['frames']} | "
                     f"{own} | {off} |")
    lines += ["", *(f"- {p}" for p in problems)] if problems else ["", "The game's speed is the same at every rate."]
    return "\n".join(lines) + "\n"


def main(argv: list[str] | None = None) -> int:
    """Runs the game at each rate and writes the report."""
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--game", default="rac4-ntsc")
    p.add_argument("--exe", type=Path, required=True)
    p.add_argument("--data", type=Path, required=True)
    p.add_argument("--levels", type=Path)
    p.add_argument("--level", type=int)
    p.add_argument("--rates", default=",".join(RATES))
    p.add_argument("--from", dest="first", type=int, default=900)
    p.add_argument("--frames", type=int, default=1500)
    p.add_argument("--press", default=None, help="OPENRAC_PRESS's text (default: forward from --from + 60 on)")
    p.add_argument("--tick-rate", type=float, default=60.0)
    p.add_argument("--drift", type=float, default=DRIFT)
    p.add_argument("--card", type=Path)
    p.add_argument("--env", type=hidden_run.pair, action="append", default=[], metavar="NAME=VALUE")
    p.add_argument("--set", type=hidden_run.pair, action="append", default=[], metavar="KEY=VALUE")
    p.add_argument("--out", type=Path, default=Path("build/pace"))
    a = p.parse_args(argv)
    press = a.press
    if press is None:
        at, rest = WALK.split(":", 1)
        press = f"{a.first + int(at)}:{rest}"
    results: dict[str, dict] = {}
    places = None
    for rate in a.rates.split(","):
        out = a.out / rate
        out.mkdir(parents=True, exist_ok=True)
        dump = out / "frames.jsonl"
        dump.unlink(missing_ok=True)
        # In real time: the hidden run's own OPENRAC_UNCAPPED would draw one frame a tick, and a window that
        # is never focused holds its frames to the tick.
        env: dict[str, str | None] = {"OPENRAC_UNCAPPED": None, "OPENRAC_FOCUSED_PACING": "1",
                                      "OPENRAC_DEBUG_DUMP": str(dump.resolve()), **dict(a.env)}
        args = []
        if a.level is not None:
            args = ["--level", str(a.level)]
            env["OPENRAC_DIRECT"] = "1"
        # One picture, of the last frame.
        run = hidden_run.run(a.exe, a.data, a.levels, out, press=press, frames=a.frames, shots=[a.frames - 2],
                             env=env, args=args, card=a.card,
                             settings={"frame_rate": rate, "vsync": "off"} | dict(a.set))
        here = hero_places(read_lines(out / "trace.jsonl"))
        results[rate] = {"status": run.status, "pace": measure(read_lines(dump), a.first),
                         "drift": None if places is None else drift(places, here, a.first)}
        places = places or here or None
    problems = judge(results, a.tick_rate, a.drift)
    text = table(results, problems, a.game)
    (a.out / "report.md").write_text(text)
    (a.out / "report.json").write_text(json.dumps(results, indent=1) + "\n")
    print(text, end="")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
