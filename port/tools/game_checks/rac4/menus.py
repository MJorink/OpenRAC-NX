#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Walks Deadlocked's menus by script and checks every page, on a 4:3, a 16:9, a 21:9 and a 32:9 picture.

Each route is one hidden, muted run of under a minute (hidden_run.py) on a memory card folder of
its own, never the player's. The port writes what the interface printed every frame
(OPENRAC_RAC4_MENU_LOG, port/game/rac4-ntsc/host/walk.c). Each step of a route is a press, then a
wait; at the end of the wait the page must:

- print the strings the step expects, none of them "(null)";
- respond: what it prints, or its picture, changed after the press (unless the step says not);
- be in the state the step names (the level, the game's mode);
- run: the frames still come;
- lie right: no string past its panel or the window, none over another, no page on black (layout.py).

    python3 port/tools/game_checks/rac4/menus.py --exe <openrac-rac4-ntsc> --data <data> --levels <levels>
        [--out build/rac4-menus] [--only ROUTE,...] [--aspects 4:3,16:9,21:9,32:9] [--card FOLDER] [--list]

OUT/ASPECT/ROUTE has the run's log, the picture at the end of every step and a sheet of them;
OUT/report.md and report.json hold every step's result. The strings a route prints must be the same
at every aspect. Exit status 0 when every step passes.

The rows of each page are the game's own code's (rac4-decomp: the title 0x004A1E70, New Game and
Load 0x004A2158, the pause menu 0x004B5FF0, its Options 0x004B6378, the settings 0x004BA958, the
save and load page 0x004CB440), the strings the disc's English ones. The waits, and the frame the
title is up at, are first guesses: the game had not been started when this was written.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import sys
from dataclasses import dataclass, field
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(1, str(Path(__file__).resolve().parents[2] / "regress"))
sys.path.insert(2, str(Path(__file__).resolve().parent))
import hidden_run  # noqa: E402
import layout  # noqa: E402
import routes as regress_routes  # noqa: E402

HOLD = 4          # frames a button is held
WINDOW = 8        # the frames before a check whose strings it reads (a blinking page skips some)
GRID = 20         # every wait is a multiple of this, so one picture spacing holds every check
# Each aspect's window: small, so its pictures are written as fast as they come.
SIZES = {"4:3": "960x720", "16:9": "1280x720", "21:9": "1680x720", "32:9": "2560x720"}
# The game's modes (0x0021DDB4): play and the pause menu.
PLAY, PAUSE = "0", "3"
# Sarathos: every row of its pause menu is on (DreadZone Station keeps two off until its first
# challenge is won).
LEVEL = 4
# The screens of OPENRAC_RAC4_FRONT_DEMO.
ONLINE = ("online", "servers", "find", "create", "lobby", "staging", "loading", "results", "friends", "clan", "stats",
          "settings", "rules", "rules-long", "rules-changed", "rules-failed", "rules-first")


@dataclass
class Step:
    """A press (or none), then `wait` frames; then the checks."""

    name: str
    press: str | None = None
    wait: int = 60
    expect: list[str] = field(default_factory=list)   # strings the page must print (substrings)
    changes: bool = True                              # what is shown must differ from before the press
    absent: list[str] = field(default_factory=list)   # strings the page must no longer print
    empty: bool = False                               # a page that may print nothing
    state: dict[str, str] = field(default_factory=dict)  # fields of the log's line that must hold


@dataclass
class Route:
    """One run of the game: its steps, the frames before the first, and the level it starts in."""

    name: str
    steps: list[Step]
    boot_wait: int = 600
    level: int | None = None  # None: from the boot screens to the title
    saved: bool = False       # needs a card with a saved game (--card)
    env: dict[str, str] = field(default_factory=dict)


def downs(count: int) -> list[Step]:
    """COUNT presses of down, one row each."""
    return [Step(f"down {i + 1}", "down", 40) for i in range(count)]


def routes() -> list[Route]:
    """Every route through the menus."""
    rows = ["SINGLE PLAYER", "COOPERATIVE PLAY", "MULTIPLAYER", "GAME SETTINGS"]
    # The boot screens lead into the main menu by themselves.
    title = [Step("main menu", None, 120, expect=rows, changes=False)]
    pause_rows = ["WEAPONS", "CHALLENGES", "PLANETS", "EQUIPMENT", "HELP", "OPTIONS", "EXTRAS"]
    paused = [Step("the level", None, 20, changes=False, empty=True, state={"level": str(LEVEL), "mode": PLAY}),
              Step("pause", "start", 80, expect=pause_rows, state={"mode": PAUSE})]
    menus = [*title, *downs(2), Step("open MULTIPLAYER", "cross", 900, expect=["ONLINE PLAY", "EDIT PROFILES"])]
    option_rows = ["CONTROL OPTIONS", "GAME SETTINGS", "SAVE", "LOAD", "QUIT"]
    options = [*paused, *downs(5), Step("open OPTIONS", "cross", 80, expect=option_rows, absent=["EQUIPMENT"])]
    settings = ["SOUND:", "SUBTITLES:", "MUSIC VOLUME:", "EFFECTS VOLUME:", "DIALOGUE VOLUME:", "HELP TEXT:"]

    def page(name: str, row: int, expect: list[str], wait: int = 100) -> Route:
        """A page of the pause menu, opened and closed again."""
        return Route(f"pause-{name}", [*paused, *downs(row), Step(f"open {name}", "cross", wait, expect=expect),
                                       Step("back", "triangle", 80, expect=pause_rows)], level=LEVEL)

    def online(screen: str) -> Route:
        """A screen of the port's online front end, over a made-up server; its strings are not in the log."""
        steps = [*menus, Step("open ONLINE PLAY", "cross", 300, empty=True)]
        # The list of servers comes first; the page itself follows the choice of one.
        if screen == "online":
            steps.append(Step("choose the server", "cross", 200, empty=True))
        return Route(f"online-{screen}", steps,
                     env={"OPENRAC_RAC4_FRONT_DEMO": screen})

    return [
        *(online(s) for s in ONLINE),
        Route("title", [*title, *downs(4), Step("up", "up", 40),
                        Step("left", "left", 40, changes=False), Step("right", "right", 40, changes=False),
                        Step("triangle leads nowhere", "triangle", 100, expect=rows, changes=False)]),
        Route("title-settings", [*title, *downs(3), Step("open GAME SETTINGS", "cross", 100, expect=settings),
                                 *setting_steps(),
                                 Step("back", "triangle", 100, expect=rows)]),
        Route("title-language", [*title, *downs(4), Step("open LANGUAGE", "cross", 100, expect=["ENGLISH", "FRENCH"]),
                                 *downs(1), Step("choose French", "cross", 120),
                                 ]),
        # On an empty card the cursor is on New Game; a new game leads into the first level's scene.
        Route("new-game", [*title, Step("open SINGLE PLAYER", "cross", 160, expect=["NEW GAME", "LOAD"]),
                           Step("down to LOAD", "down", 40), Step("up to NEW GAME", "up", 40),
                           Step("start a new game", "cross", 1200, empty=True, absent=["NEW GAME"])]),
        Route("load-empty", [*title, Step("open SINGLE PLAYER", "cross", 160, expect=["NEW GAME", "LOAD"]),
                             Step("down to LOAD", "down", 40), Step("open LOAD", "cross", 160),
                             Step("back", "triangle", 100)]),
        Route("load-saved", [*title, Step("open SINGLE PLAYER on LOAD", "cross", 160, expect=["NEW GAME", "LOAD"]),
                             Step("open LOAD", "cross", 160, expect=["LOAD"]),
                             Step("load the first slot", "cross", 1200, empty=True, state={"mode": PLAY})], saved=True),
        Route("coop", [*title, *downs(1), Step("open COOPERATIVE PLAY", "cross", 160),
                       Step("back", "triangle", 100, expect=rows)]),
        Route("multiplayer-profiles", [*menus, *downs(2),
                                       Step("open EDIT PROFILES", "cross", 100, expect=["CREATE NEW PROFILE"]),
                                       Step("create a profile", "cross", 160, expect=["USERNAME", "CAM. SPEED"]),
                                       Step("back", "triangle", 160)]),
        Route("multiplayer-local", [*menus, *downs(1),
                                    Step("open LOCAL PLAY", "cross", 160, expect=["GAME TYPE", "WEAPON OPTIONS"]),
                                    *downs(10), Step("to STAGING", "circle", 200, expect=["STAGING", "Press"]),
                                    Step("the next skin", "right", 80)]),
        Route("multiplayer-weapons", [*menus, *downs(1),
                                      Step("open LOCAL PLAY", "cross", 160, expect=["GAME TYPE", "WEAPON OPTIONS"]),
                                      Step("up to the last row", "up", 40), Step("up", "up", 40),
                                      Step("open WEAPON OPTIONS", "cross", 160, expect=["DUAL VIPERS", "ACCEPT"]),
                                      *downs(3), Step("back", "triangle", 120, expect=["GAME TYPE"])]),
        Route("pause", [*paused, *downs(7), Step("up", "up", 40),
                        Step("resume", "start", 60, absent=["EQUIPMENT"], empty=True, state={"mode": PLAY})],
              level=LEVEL),
        page("weapons", 0, ["WEAPONS", "LEVEL:"]),
        page("challenges", 1, ["CHALLENGES"]),
        page("planets", 2, ["GALACTIC MAP"], 160),
        page("equipment", 3, ["EQUIPMENT"]),
        page("help", 4, ["HELP LOG", "MOVES"]),
        page("extras", 6, ["CHEATS", "SKINS", "SKILL POINTS", "STATS", "MEDIA"]),
        Route("options", [*options, *downs(5), Step("back", "triangle", 80, expect=pause_rows)], level=LEVEL),
        Route("options-controls", [*options, Step("open CONTROL OPTIONS", "cross", 100,
                                                  expect=["CAMERA MODE:", "ROTATION SPEED:"]),
                                   *downs(3), Step("back", "triangle", 80, expect=option_rows)], level=LEVEL),
        Route("options-settings", [*options, *downs(1), Step("open GAME SETTINGS", "cross", 100, expect=settings),
                                   *setting_steps(),
                                   Step("back", "triangle", 80, expect=option_rows)], level=LEVEL),
        Route("options-save", [*options, *downs(2), Step("open SAVE", "cross", 200, expect=["SAVE", "EMPTY"]),
                               Step("save in the first slot", "cross", 400),
                               Step("back", "triangle", 100)], level=LEVEL),
        Route("options-load", [*options, *downs(3), Step("open LOAD", "cross", 200, expect=["LOAD"]),
                               Step("back", "triangle", 100, expect=option_rows)], level=LEVEL),
        Route("options-quit", [*options, *downs(4), Step("open QUIT", "cross", 80, expect=["QUIT TO TITLE SCREEN?"]),
                               Step("no", "triangle", 80, expect=option_rows, absent=["QUIT TO TITLE SCREEN?"])],
              level=LEVEL),
        Route("quick-select", [paused[0], Step("open the quick select", "triangle", 60, empty=True),
                               Step("close it", "triangle", 60, empty=True, state={"mode": PLAY})], level=LEVEL),
    ]


def setting_steps() -> list[Step]:
    """The settings page: sound and subtitles, a volume, and the port's own Video page."""
    # The page opens on SUBTITLES.
    return [Step("subtitles", "cross", 40), Step("subtitles again", "cross", 40),
            Step("to SOUND", "up", 40), Step("sound to mono", "cross", 40, expect=["MONO"]),
            Step("sound to stereo", "cross", 40, expect=["STEREO"]), Step("to SUBTITLES", "down", 40),
            Step("to MUSIC VOLUME", "down", 40), Step("music down", "left", 40), Step("music up", "right", 40),
            Step("to EFFECTS VOLUME", "down", 40), Step("to DIALOGUE VOLUME", "down", 40),
            Step("to VIDEO", "down", 40), Step("open the Video page", "cross", 60, absent=["MUSIC VOLUME:"]),
            Step("down the Video page", "down", 40),
            Step("back to the game's rows", "triangle", 60, expect=["MUSIC VOLUME:"])]


def timeline(route: Route) -> tuple[str, list[tuple[Step, int]]]:
    """OPENRAC_PRESS for ROUTE, and each step with the frame it is checked at."""
    at = route.boot_wait
    presses, checks = [], []
    for s in route.steps:
        if s.wait % GRID or s.wait <= 2 * HOLD:
            raise ValueError(f"{route.name}: {s.name} waits {s.wait} frames, not a multiple of {GRID}")
        if s.press:
            # Not in the frame the step before is checked in.
            presses.append(f"{at + HOLD}:{regress_routes.mask(s.press):x}:{HOLD}")
        at += s.wait
        checks.append((s, at))
    return ",".join(presses), checks


def read_log(path: Path) -> dict[int, dict]:
    """The menu log by frame: its state fields and the texts printed."""
    out: dict[int, dict] = {}
    if not path.exists():
        return out
    for line in path.read_text(errors="replace").splitlines():
        first, *rest = line.split("\t")
        if not first.isdigit():
            continue
        state, texts = {}, []
        for part in rest:
            place, bar, text = part.partition("|")
            if bar and "," in place:
                texts.append(text)
            elif "=" in part:
                key, _, value = part.partition("=")
                state[key] = value
        out[int(first)] = {"state": state, "texts": texts}
    return out


def texts_at(log: dict[int, dict], frame: int) -> list[str]:
    """The strings of the WINDOW frames up to FRAME, each once, in the order printed."""
    return list(dict.fromkeys(t for f in range(frame - WINDOW + 1, frame + 1) for t in log.get(f, {}).get("texts", [])))


def picture_hash(path: Path | None) -> str | None:
    """The SHA-1 of a picture, or None."""
    return hashlib.sha1(path.read_bytes()).hexdigest() if path and path.exists() else None


def check(route: Route, log: dict[int, dict], shots: dict[int, Path], status: str) -> list[dict]:
    """Each step's result, from the run's log and pictures."""
    last = max(log, default=-1)
    before: tuple[list[str], str | None] | None = None
    results = []
    for s, frame in timeline(route)[1]:
        problems = []
        texts = texts_at(log, frame)
        shown = (texts, picture_hash(shots.get(frame)))
        if last < frame:
            problems.append(f"no frame {frame}: the run ended at {last} ({status})")
        else:
            if not texts and not s.empty:
                problems.append("nothing printed")
            if any("(null)" in t for t in texts):
                problems.append("(null) printed")
            whole = "\n".join(texts)
            problems += [f"{e!r} not printed" for e in s.expect if e not in whole]
            # A string that left the page is judged on the last frame alone.
            now = "\n".join(log.get(frame, {}).get("texts", []))
            problems += [f"{e!r} still printed" for e in s.absent if e in now]
            state = log.get(frame, {}).get("state", {})
            problems += [f"{k} is {state.get(k)}, not {v}" for k, v in s.state.items() if state.get(k) != v]
            if s.changes and s.press and before == shown:
                problems.append(f"no change after {s.press}")
        before = shown
        results.append({"step": s.name, "frame": frame, "texts": texts, "problems": problems})
    if status != "ok" and results and not any(r["problems"] for r in results):
        results[-1]["problems"].append(f"the run: {status}")
    return results


def run_route(route: Route, exe: Path, data: Path, levels: Path | None, out: Path, aspect: str,
              card: Path | None) -> list[dict]:
    """Plays ROUTE once at ASPECT into OUT and checks it."""
    press, checks = timeline(route)
    out.mkdir(parents=True, exist_ok=True)
    log = out / "menu.log"
    log.unlink(missing_ok=True)
    env: dict[str, str | None] = {"OPENRAC_RAC4_MENU_LOG": str(log),
                                 "OPENRAC_RAC4_LOAD_SECONDS": "2",
                                 "OPENRAC_DUMP_DRAWS": f"0-{checks[-1][1]}/{GRID}"}
    env |= route.env
    if route.level is not None:
        env["OPENRAC_RAC4_NEXT"] = f"60:{route.level}"
    result = hidden_run.run(exe, data, levels, out, press=press, shots=[frame for _, frame in checks],
                            frames=checks[-1][1] + 10, card=card if route.saved else None, env=env,
                            settings={"window_size": SIZES[aspect], "aspect": aspect})
    steps = check(route, read_log(log), result.shots, result.status)
    w, h = SIZES[aspect].split("x")
    add_layout(steps, layout.check_run(out, int(w) / int(h), layout.read_allowed(),
                                       {frame for _, frame in checks}))
    return steps


def add_layout(steps: list[dict], faults: list[dict]) -> None:
    """Adds what layout.py found to the first step after the frame it was seen in."""
    for f in faults:
        if f["allowed"]:
            continue
        step = next((s for s in steps if s["frame"] >= f["frames"][0]), steps[-1])
        name = f" {layout.shown(f['text'])}" if f["text"] else ""
        step["problems"].append(f"{f['check']}{name} {f['what']} (frame {f['frames'][0]})")


def compare_aspects(by_aspect: dict[str, list[dict]]) -> list[str]:
    """What a route printed differently at one aspect than at the first."""
    aspects = list(by_aspect)
    out = []
    for aspect in aspects[1:]:
        for a, b in zip(by_aspect[aspects[0]], by_aspect[aspect]):
            if a["texts"] != b["texts"]:
                differ = sorted(set(a["texts"]) ^ set(b["texts"])) or ["their order"]
                out.append(f"{a['step']}: {aspect} prints other strings than {aspects[0]} ({', '.join(differ[:4])})")
    return out


def report(results: dict[str, dict[str, list[dict]]], out: Path) -> int:
    """Writes report.md and report.json; returns how many steps failed."""
    lines = ["# Deadlocked's menus", "", "| Route | Aspect | Step | Frame | Result |", "| --- | --- | --- | --- | --- |"]
    failed = 0
    for name, by_aspect in results.items():
        for aspect, steps in by_aspect.items():
            for r in steps:
                failed += bool(r["problems"])
                lines.append(f"| {name} | {aspect} | {r['step']} | {r['frame']} | {'; '.join(r['problems']) or 'ok'} |")
        for problem in compare_aspects(by_aspect):
            failed += 1
            lines.append(f"| {name} | all | {problem} | | differs |")
    out.mkdir(parents=True, exist_ok=True)
    (out / "report.md").write_text("\n".join(lines) + "\n")
    (out / "report.json").write_text(json.dumps(results, indent=1) + "\n")
    return failed


def main(argv: list[str] | None = None) -> int:
    """Plays the routes asked for and writes the report."""
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--exe", type=Path)
    p.add_argument("--data", type=Path)
    p.add_argument("--levels", type=Path)
    p.add_argument("--out", type=Path, default=Path("build/rac4-menus"))
    p.add_argument("--only", default="")
    p.add_argument("--aspects", default=",".join(SIZES))
    p.add_argument("--card", type=Path, help="a card folder with a saved game, copied for the routes that load one")
    p.add_argument("--list", action="store_true")
    a = p.parse_args(argv)
    every = routes()
    if a.list:
        for r in every:
            print(f"{r.name:18} {len(r.steps):3} steps, {timeline(r)[1][-1][1]:5} frames"
                  + (f", level {r.level}" if r.level else "") + (", needs --card" if r.saved else ""))
        return 0
    if a.exe is None or a.data is None:
        p.error("--exe and --data are needed")
    aspects = a.aspects.split(",")
    only = [n for n in a.only.split(",") if n]
    unknown = [n for n in only if n not in {r.name for r in every}] + [n for n in aspects if n not in SIZES]
    if unknown:
        p.error(f"not known: {', '.join(unknown)}")
    results: dict[str, dict[str, list[dict]]] = {}
    for route in every:
        if only and route.name not in only:
            continue
        if route.saved and a.card is None:
            print(f"{route.name}: left out, it needs --card")
            continue
        results[route.name] = {}
        for aspect in aspects:
            steps = run_route(route, a.exe, a.data, a.levels, a.out / aspect.replace(":", "x") / route.name, aspect,
                              a.card)
            results[route.name][aspect] = steps
            bad = [r for r in steps if r["problems"]]
            print(f"{route.name} {aspect}: {len(steps) - len(bad)} of {len(steps)} steps pass", flush=True)
            for r in bad:
                print(f"  {r['step']}: {'; '.join(r['problems'])}", flush=True)
    failed = report(results, a.out)
    print(f"{failed} failures; {a.out / 'report.md'}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
