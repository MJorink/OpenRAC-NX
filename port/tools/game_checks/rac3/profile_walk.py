#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Walk the real profile pages on a disposable local hub with an OPENRAC_PROFILE_CHECK build.

    python3 port/tools/game_checks/rac3/profile_walk.py --play-signed EXAMPLE --exe GAME \
        --data DATA --hub PORT [--version pal|ntsc]

Use the release play_signed example. The hub must serve a disposable local server.
The temporary home goes away after the walk. Discard the test hub's data as well.
"""

from __future__ import annotations

import argparse
import os
import re
import secrets
import subprocess
import tempfile
from dataclasses import replace
from pathlib import Path

import menus

PAGES = ("new profile", "name", "create", "code", "online", "profile", "log out", "confirm",
         "i have a profile", "enter code", "restore", "restored")


# Only accept the walk's fixed labels and bounded disc fields. Never echo game output.
VIEWS = {"server rules", "notice", "keyboard", "new profile", "your code", "restore", "log out",
         "your profile", "profile or popup", "login", "other menu", "online guest",
         "online waiting for profile", "online name mismatch", "online tag mismatch", "online"}
SCREENS = {0: "profiles", 2: "news", 11: "message", 20: "licence", 24: "online or local",
           25: "online", 36: "city picker"}


def disc_status(line: str) -> str | None:
    """The top disc page, including a popup over an otherwise unchanged profile box."""
    match = re.fullmatch(
        r"\[info\] profile disc \[screen=(-?\d{1,2}) accept=([01]) lobby=([01]) hub=([01]) "
        r"cities=(\d{1,2}) stats=(\d{1,2})\]", line)
    if not match:
        return None
    screen, press, connected, login, cities, pending = map(int, match.groups())
    page = SCREENS.get(screen, f"screen {screen}")
    if press:
        page += " (sent accept)"
    elif screen == 36:
        page += " (waiting for a selectable city)"
    lobby = "connected" if connected else "disconnected"
    hub = "signed in" if login else "signed out"
    stats = f"{pending} pending" if pending else "idle"
    return f"{page}, lobby {lobby}, hub {hub}, {cities} cities, stats {stats}"


def boot(version: str) -> str:
    """Stop pressing as soon as we choose the network. The profile owns the pad from there."""
    route = next(r for r in menus.routes(version) if r.name == "mp-hub")
    choice = next(n for n, step in enumerate(route.steps) if step.name == "login and city picker")
    return menus.press_spec(replace(route, steps=route.steps[:choice + 1]))[0]


def walk(a: argparse.Namespace, home: Path) -> bool:
    """Pass no saved identity, scripted login, screenshots or menu log to this run."""
    endpoint = menus.local_server(f"127.0.0.1:{a.hub}")
    env = {k: v for k, v in os.environ.items() if not k.startswith(("OPENRAC_", "SIGNED_"))}
    env.update({
        "SIGNED_HOME": str(home), "SIGNED_NAME": "", "SIGNED_HUB": str(a.hub),
        "SIGNED_GAME": str(a.exe.resolve()), "SIGNED_WALK": f"Q{secrets.randbelow(10**8):08d}",
        "OPENRAC_SERVER": endpoint, "OPENRAC_PRESS": boot(a.version), "OPENRAC_HIDDEN": "1",
        "SDL_AUDIO_DRIVER": "dummy", "SDL_AUDIODRIVER": "dummy",
    })
    for folder in ("card", "controls"):
        (home / folder).mkdir()
    command = [str(a.play_signed.resolve()), "--data", str(a.data.resolve()), "--cards", str(home / "card"),
               "--controls", str(home / "controls"), "--settings", str(home / "settings.ini"),
               "--no-mods", "--window", "--skip-movies"]
    reached = 0
    view = None
    disc = None
    timed_out = False
    career_timeouts = 0
    # play_signed owns the child and can stop it even if it stops producing frames.
    with subprocess.Popen(command, cwd=home, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          text=True, errors="replace") as process:
        for line in process.stdout:
            line = line.strip()
            if reached < len(PAGES) and line == f"[info] profile walk [{PAGES[reached]}]":
                print(PAGES[reached], flush=True)
                reached += 1
            elif line.startswith("[info] profile view [") and line.endswith("]"):
                label = line[len("[info] profile view ["):-1]
                if label in VIEWS:
                    view = label
            elif line.startswith("[info] profile disc ["):
                disc = disc_status(line) or disc
            elif line == "[warning] rac3: online: no answer to stats request 6":
                career_timeouts += 1
            elif line.startswith("play_signed: timed out waiting for "):
                timed_out = True
        result = process.wait()
    if result or reached != len(PAGES):
        where = PAGES[reached] if reached < len(PAGES) else "clean exit"
        reason = "timed out" if timed_out else "failed"
        print(f"Profile walk {reason} waiting for {where} (exit {result}).")
        if view:
            print(f"Last view was {view}.")
        elif reached:
            print(f"Last milestone was {PAGES[reached - 1]}. No view reported.")
        else:
            print("No profile page reported.")
        if disc:
            print(f"Last disc update was {disc}.")
        if career_timeouts:
            unit = "time" if career_timeouts == 1 else "times"
            print(f"Career data timed out {career_timeouts} {unit} during the walk.")
        return False
    return True


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--play-signed", type=Path, required=True)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--data", type=Path, required=True)
    parser.add_argument("--hub", type=int, required=True, help="port on 127.0.0.1")
    parser.add_argument("--version", choices=menus.TICKS, default="pal")
    args = parser.parse_args()
    if not 0 < args.hub <= 65535:
        parser.error("--hub needs a port from 1 to 65535")
    root = Path(".astra-tmp").resolve()
    root.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="profile-", dir=root) as folder:
        return 0 if walk(args, Path(folder)) else 1


if __name__ == "__main__":
    raise SystemExit(main())
