#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Runs a built game hidden and muted for under a minute, and puts its pictures on one sheet.

    python3 port/tools/game_checks/hidden_run.py run --exe <openrac-GAME> --data <data> --levels <levels>
        --out DIR [--press 420:4000:4,560:8:4] [--press2 ...] [--every 100 | --shots 300,420,900] [--frames 1500]
        [--size 1280x720] [--aspect 16:9] [--card FOLDER] [--set KEY=VALUE ...] [--env NAME=VALUE ...]
        [-- more of the game's own options]
    python3 port/tools/game_checks/hidden_run.py sheet DIR      the sheet of a folder of pictures again

OUT gets run.log (what the game printed), run.json (the outcome), shots/ (a picture a kept frame) and
sheet.png. Frames are the window's, counted from the start, as OPENRAC_PRESS and OPENRAC_SHOT count
them (docs/port/DEBUGGING.md). A card folder is copied into OUT first, so the game never writes to
the one given; without one the run starts on an empty card.

The run has its own settings file, controls folder and card. It is stopped at --seconds (55, at most
60) by its process number. It does not start while a game someone plays (one with no
OPENRAC_HIDDEN) is open on this computer. Exit status 0 when the game reached its last frame.

A script of its own menu walk calls run() with its presses and reads Result.shots by frame.
"""

from __future__ import annotations

import argparse
import ipaddress
import json
import os
import re
import shutil
import subprocess
import sys
import time
from collections.abc import Callable
from dataclasses import dataclass, field
from pathlib import Path

MOST_SECONDS = 60.0
# Where online play looks when a run names no server: nothing answers there.
NO_SERVER = "127.0.0.1:1"
# The log lines a failed run's outcome repeats.
LAST_LINES = 30


@dataclass
class Result:
    """A run's outcome: ok, stopped (at the time limit), crash (a signal or an error code) or ended (on its own,
    before its last frame)."""

    status: str
    exit_code: int | None
    seconds: float
    last_frame: int
    log: Path
    shots: dict[int, Path] = field(default_factory=dict)
    sheet: Path | None = None


def local_server(address: str) -> str:
    """ADDRESS when it is of this computer or its local network. Online play signs in at the server it is
    given and, without one, at the public hub, so no tool may start a game with any other address."""
    host, _, port = address.rpartition(":")
    try:
        ip = ipaddress.IPv4Address("127.0.0.1" if host == "localhost" else host)
    except ValueError:
        ip = None
    if ip is None or not port.isdigit() or not (ip.is_loopback or ip in ipaddress.IPv4Network("192.168.0.0/16")):
        raise SystemExit(f"a run may only ask a server on this computer or its network, not {address!r}")
    return address


def desktop_env() -> dict[str, str]:
    """The names a Linux desktop session's programs find its display by, for a run started over ssh.
    The caller's own win; empty on other systems."""
    if not sys.platform.startswith("linux"):
        return {}
    runtime = Path(f"/run/user/{os.getuid()}")
    found = {"XDG_RUNTIME_DIR": str(runtime)}
    wayland = sorted(p.name for p in runtime.glob("wayland-*") if p.suffix != ".lock") if runtime.is_dir() else []
    if wayland:
        found["WAYLAND_DISPLAY"] = wayland[0]
    xauth = sorted(runtime.glob("xauth_*")) if runtime.is_dir() else []
    if xauth:
        found["XAUTHORITY"] = str(xauth[0])
    return {k: os.environ.get(k, v) for k, v in found.items()}


def ps(*options: str) -> str:
    """What ps prints with these options."""
    listed = subprocess.run(["ps", *options], capture_output=True, check=False).stdout
    return listed.decode(errors="replace")


def mac_player() -> int | None:
    """someone_plays() without /proc (macOS), where ps shows the environment of the user's own
    programs. A game's file is openrac-rac..., or Ratchet... in its application bundle."""
    for line in ps("-axo", "pid=,comm=").splitlines():
        pid, _, path = line.strip().partition(" ")
        name = Path(path.strip()).name
        if not name.startswith("openrac-rac") and not (name.startswith("Ratchet") and ".app/Contents/MacOS/" in path):
            continue
        command = ps("-Eww", "-o", "command=", "-p", pid)
        if command and " OPENRAC_HIDDEN=" not in command:
            return int(pid)
    return None


def windows_player() -> int | None:
    """The first game with a visible main window. Background test clients have none."""
    powershell = Path(os.environ["SystemRoot"]) / "System32/WindowsPowerShell/v1.0/powershell.exe"
    script = ("Get-Process -Name 'openrac-rac*' -ErrorAction SilentlyContinue | "
              "Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1 -ExpandProperty Id")
    result = subprocess.run([str(powershell), "-NoProfile", "-NonInteractive", "-Command", script],
                            capture_output=True, check=True, creationflags=subprocess.CREATE_NO_WINDOW)
    return int(result.stdout.strip()) if result.stdout.strip() else None


def someone_plays(proc: Path = Path("/proc")) -> int | None:
    """The process number of a game open without OPENRAC_HIDDEN, or None."""
    if not proc.is_dir():
        return windows_player() if sys.platform == 'win32' else mac_player()
    for folder in proc.iterdir():
        if not folder.name.isdigit():
            continue
        try:
            program = (folder / "cmdline").read_bytes().split(b"\0")[0].decode(errors="replace")
            if not Path(program).name.startswith("openrac-rac"):
                continue
            if b"OPENRAC_HIDDEN=" not in (folder / "environ").read_bytes():
                return int(folder.name)
        except OSError:
            continue  # ended meanwhile, or another user's
    return None


def spacing(wanted: list[int]) -> int:
    """The largest step whose multiples hold every wanted frame."""
    step = 0
    for frame in wanted:
        a, b = step, frame
        while b:
            a, b = b, a % b
        step = a
    return max(step, 1)


def shots_in(folder: Path) -> dict[int, Path]:
    """The pictures of a shots folder by window frame."""
    found = {}
    for path in folder.glob("f*.png"):
        if path.stem[1:].isdigit():
            found[int(path.stem[1:])] = path
    return dict(sorted(found.items()))


def make_sheet(shots: dict[int, Path], out: Path, columns: int = 4, width: int = 480) -> Path | None:
    """One picture of all the shots in rows, each with its frame number over it. Needs Pillow."""
    if not shots:
        return None
    from PIL import Image, ImageDraw

    pictures = []
    for frame, path in shots.items():
        try:
            image = Image.open(path).convert("RGB")
        except OSError:
            continue  # cut short by the run's end
        pictures.append((frame, image.resize((width, max(1, image.height * width // image.width)))))
    if not pictures:
        return None
    label = 16
    height = max(p.height for _, p in pictures) + label
    rows = (len(pictures) + columns - 1) // columns
    sheet = Image.new("RGB", (min(columns, len(pictures)) * width, rows * height), (32, 32, 32))
    draw = ImageDraw.Draw(sheet)
    for i, (frame, picture) in enumerate(pictures):
        x, y = i % columns * width, i // columns * height
        draw.text((x + 4, y + 2), str(frame), fill=(255, 255, 255))
        sheet.paste(picture, (x, y + label))
    sheet.save(out)
    return out


def ended_in(process: subprocess.Popen, seconds: float, watch: Callable[[int], None] | None) -> bool:
    """Waits for PROCESS to end, SECONDS at most, with WATCH called on the way; whether it did."""
    until = time.monotonic() + seconds
    while (left := until - time.monotonic()) > 0:
        try:
            process.wait(timeout=min(left, 1.0) if watch else left)
            return True
        except subprocess.TimeoutExpired:
            if watch:
                watch(process.pid)
    return False


def nobody_plays() -> None:
    """Ends the script when a game someone plays is open."""
    player = someone_plays()
    if player is not None:
        raise SystemExit(f"a game is open (process {player}): no hidden run while someone plays")


def run(exe: Path, data: Path, levels: Path | None, out: Path, *, press: str = "", frames: int = 1500,
        shots: list[int] | None = None, every: int = 100, start: int = 0, seconds: float = 55.0,
        settings: dict[str, str] | None = None, card: Path | None = None, env: dict[str, str | None] | None = None,
        args: list[str] | None = None, movies: bool = False, alone: bool = True,
        most: float = MOST_SECONDS, watch: Callable[[int], None] | None = None) -> Result:
    """Plays one hidden run into OUT. shots: the frames to keep; without it every `every`th from
    `start` on. press: OPENRAC_PRESS's text. movies: play them, as they are skipped otherwise.
    alone: False for one of several runs at once, whose caller has called nobody_plays() itself.
    most: the longest this run may last, for the online matches, which take longer to begin.
    watch: called about once a second with the game's process number while it runs."""
    if alone:
        nobody_plays()
    out = out.resolve()
    for name in ("shots", "card", "controls"):
        if (out / name).exists():
            shutil.rmtree(out / name)  # an earlier run's, made below
    (out / "shots").mkdir(parents=True)
    (out / "controls").mkdir()
    if card is not None:
        shutil.copytree(card, out / "card")
    else:
        (out / "card").mkdir()
    # The plain pace of the game's tick, so a frame number always means the same moment.
    chosen = {"window_size": "1280x720", "aspect": "16:9", "frame_rate": "original"} | (settings or {})
    (out / "settings.ini").write_text("".join(f"{k} = {v}\n" for k, v in chosen.items()))

    if shots:
        frames = max(frames, max(shots) + 2)
        every, start = spacing(shots), min(shots)
    environment = {k: v for k, v in os.environ.items() if not k.startswith("OPENRAC_")}
    environment.update(desktop_env())
    environment.update({"SDL_AUDIO_DRIVER": "dummy", "SDL_AUDIODRIVER": "dummy", "OPENRAC_HIDDEN": "1",
                        "OPENRAC_UNCAPPED": "1", "OPENRAC_AUDIO_TICKED": "1",
                        "OPENRAC_TRACE": str(out / "trace.jsonl"),
                        "OPENRAC_SHOT": f"{every}:{out / 'shots' / 'f'}", "OPENRAC_SHOT_FROM": str(start)})
    if press:
        environment["OPENRAC_PRESS"] = press
    environment.update(env or {})
    environment["OPENRAC_SERVER"] = local_server(environment.get("OPENRAC_SERVER") or NO_SERVER)
    # A name given as None is left out: OPENRAC_UNCAPPED, for a run in real time.
    environment = {k: v for k, v in environment.items() if v is not None}

    command = [str(exe), "--data", str(data)]
    if levels is not None:
        command += ["--levels", str(levels)]
    command += ["--window", *([] if movies else ["--skip-movies"]), "--settings", str(out / "settings.ini"), "--controls",
                str(out / "controls"), "--cards", str(out / "card"), "--frames", str(frames), *(args or [])]
    (out / "trace.jsonl").unlink(missing_ok=True)
    started = time.monotonic()
    stopped = False
    with (out / "run.log").open("w") as log:
        process = subprocess.Popen(command, env=environment, stdout=log, stderr=subprocess.STDOUT, cwd=out,
                                   creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        try:
            stopped = not ended_in(process, min(seconds, most), watch)
        finally:
            if process.poll() is None:  # also when this script is stopped
                process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
            code = process.returncode
    took = round(time.monotonic() - started, 1)

    taken = shots_in(out / "shots")
    if shots:
        for frame in [f for f in taken if f not in shots]:
            taken.pop(frame).unlink()
    last = last_frame(out / "trace.jsonl")
    if stopped:
        status = "stopped"
    elif code != 0:
        status = "crash"
    else:
        status = "ok" if last >= frames - 2 or (taken and max(taken) >= frames - every) else "ended"
    result = Result(status, code, took, last, out / "run.log", taken, make_sheet(taken, out / "sheet.png"))
    (out / "run.json").write_text(json.dumps({
        "status": status, "exit": code, "seconds": took, "frames": frames, "last_frame": last, "press": press,
        "shots": list(taken), "command": command}, indent=1) + "\n")
    return result


def last_frame(trace: Path) -> int:
    """The window frame of a trace's last whole line, or -1."""
    last = -1
    if trace.exists():
        with trace.open() as lines:
            for line in lines:
                try:
                    last = json.loads(line).get("f", last)
                except json.JSONDecodeError:
                    break
    return last


def pair(text: str) -> tuple[str, str]:
    """NAME=VALUE as its two parts."""
    name, equals, value = text.partition("=")
    if not equals:
        raise argparse.ArgumentTypeError(f"{text}: expected NAME=VALUE")
    return name, value


def main(argv: list[str] | None = None) -> int:
    """Runs a game and prints its outcome, or makes a sheet."""
    argv = list(sys.argv[1:] if argv is None else argv)
    more: list[str] = []
    if "--" in argv:
        cut = argv.index("--")
        argv, more = argv[:cut], argv[cut + 1:]
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = p.add_subparsers(dest="command", required=True)
    r = commands.add_parser("run", help="play one hidden run")
    r.add_argument("--exe", type=Path, required=True)
    r.add_argument("--data", type=Path, required=True)
    r.add_argument("--levels", type=Path)
    r.add_argument("--out", type=Path, required=True)
    r.add_argument("--press", default="")
    for port in (2, 3, 4):
        r.add_argument(f"--press{port}", default="", help=f"the same for local player {port}")
    r.add_argument("--frames", type=int, default=1500)
    r.add_argument("--movies", action="store_true", help="play the movies (skipped otherwise)")
    r.add_argument("--shots", type=lambda t: [int(n) for n in t.split(",")])
    r.add_argument("--every", type=int, default=100)
    r.add_argument("--start", type=int, default=0)
    r.add_argument("--seconds", type=float, default=55.0)
    r.add_argument("--size", default="1280x720")
    r.add_argument("--aspect", default="16:9")
    r.add_argument("--card", type=Path)
    r.add_argument("--set", type=pair, action="append", default=[], metavar="KEY=VALUE")
    r.add_argument("--env", type=pair, action="append", default=[], metavar="NAME=VALUE")
    s = commands.add_parser("sheet", help="the sheet of a run's pictures again")
    s.add_argument("dir", type=Path)
    s.add_argument("--columns", type=int, default=4)
    s.add_argument("--width", type=int, default=480)
    a = p.parse_args(argv)
    if a.command == "sheet":
        made = make_sheet(shots_in(a.dir / "shots"), a.dir / "sheet.png", a.columns, a.width)
        print(made or "no pictures")
        return 0 if made else 1
    others = {f"OPENRAC_PRESS{port}": text for port in (2, 3, 4) if (text := getattr(a, f"press{port}"))}
    result = run(a.exe, a.data, a.levels, a.out, press=a.press, frames=a.frames, shots=a.shots, every=a.every,
                 start=a.start, seconds=a.seconds, card=a.card, env=others | dict(a.env), args=more, movies=a.movies,
                 settings={"window_size": a.size, "aspect": a.aspect} | dict(a.set))
    print(f"{result.status}: exit {result.exit_code}, {result.seconds} s, last frame {result.last_frame}, "
          f"{len(result.shots)} pictures; {result.sheet or 'no sheet'}")
    if result.status != "ok":
        print("\n".join(result.log.read_text(errors="replace").splitlines()[-LAST_LINES:]))
    return 0 if result.status == "ok" else 1


if __name__ == "__main__":
    sys.exit(main())
