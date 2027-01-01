#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Records and replays routes on a Switch and reports their frame times (docs/port/SWITCH_BENCH.md).

  bench build [--game G]                   the deko3d NRO, in the devkitA64 container
  bench record NAME --level N [--game G]   the player plays; ends with L+R+Minus
  bench run NAME [--clocks C] [--repeat N] [--env K=V ...] [--label TEXT]
  bench verify NAME [--clocks C]           replays and compares the hero's path (not a timing run)
  bench report RUN [RUN ...]               saved runs again, side by side
  bench clocks show|restore|C              C: stock, raised or CPU/GPU/MEMORY in MHz
  bench clean                              takes env.txt off the card (after a broken-off run)

G: rac1 (the default) or rac2; a route names its own game.
The console must be in sphaira (FTP and nxlink on); a run ends back there. SWITCH_IP overrides the
address. A run sets the clocks through horizon-oc's config, and puts the config back afterwards.
"""

import argparse
import datetime
import math
import os
import pathlib
import re
import socket
import subprocess
import sys
import time
import typing

ROOT = pathlib.Path(__file__).resolve().parents[3]
HERE = pathlib.Path(__file__).resolve().parent
ROUTES = HERE / "routes"
OUT = ROOT / "temp-logs" / "bench"
NRO = None  # another program than the game's own build (temp-logs/bench/tools/bench_nro.py)
IP = os.environ.get("SWITCH_IP", "192.168.100.162")
FTP_PORT = 5000
# devkitPro's image with a newer Python and clang: the stock one is too old to generate the games' C.
IMAGE = "openrac/devkita64-clang"


class Game(typing.NamedTuple):
    id: str      # openrac_game.id, as a route's first line has it
    folder: str  # its build folder in port/
    image: str   # the container it is built in
    press: str   # OPENRAC_PRESS up to control: past the splash screen, then Start through scenes

    def nro(self):
        return NRO or ROOT / "port" / self.folder / f"openrac-{self.id}.nro"


GAMES = {
    "rac1": Game("rac1-pal", "build-switch-dk", IMAGE, "100:4000:5,k60:8:5"),
    "rac2": Game("rac2-ntsc", "build-switch-rac2", IMAGE, "300:4000:10,k60:8:5"),
}
HOME = "/switch/openrac"
SD_BENCH = HOME + "/bench"
CLOCK_CONFIG = "/config/horizon-oc/config.ini"
CLOCK_BACKUP = OUT / "backup" / "horizon-oc-config.ini"
CLOCK_PENDING = OUT / "backup" / "PENDING"
# The program ids horizon-oc sees homebrew under on this console.
HOMEBREW_IDS = ("A111111111111111", "0100C9F0C09B2000")
CLOCKS = {"stock": (1020, 307, 1331), "raised": (1785, 768, 1600)}
RING = 262144


def say(text):
    print(text, flush=True)


# ---- The console ----

def ftp_url(path):
    return f"ftp://{IP}:{FTP_PORT}/sdmc:" + path.replace(" ", "%20")


def ftp_get(path):
    r = subprocess.run(["curl", "-s", "--connect-timeout", "5", ftp_url(path)], capture_output=True)
    return r.stdout if r.returncode == 0 else None


def ftp_put(data, path):
    subprocess.run(["curl", "-s", "--connect-timeout", "5", "--ftp-create-dirs", "-T", "-", ftp_url(path)],
                   input=data, check=True)
    if ftp_get(path) != data:
        sys.exit(f"{path} did not arrive whole")


def ftp_delete(path):
    subprocess.run(["curl", "-s", "--connect-timeout", "5", ftp_url("/"), "-Q", f"DELE sdmc:{path}"],
                   capture_output=True)


def port_open():
    try:
        with socket.create_connection((IP, FTP_PORT), timeout=2):
            return True
    except OSError:
        return False


def need_console():
    if not port_open():
        sys.exit(f"no FTP at {IP}:{FTP_PORT}: the console must be on, awake and in sphaira")


# ---- The clocks (horizon-oc) ----

def parse_clocks(text):
    if text in CLOCKS:
        return CLOCKS[text]
    m = re.fullmatch(r"(\d+)/(\d+)/(\d+)", text)
    if not m:
        sys.exit(f"clocks: stock, raised or CPU/GPU/MEMORY in MHz, not {text}")
    return tuple(int(x) for x in m.groups())


def with_clocks(config, clocks):
    """The config with the homebrew sections' rates replaced; every other line as it was."""
    out, skipping = [], False
    for line in config.splitlines():
        head = re.fullmatch(r"\s*\[(.+)\]\s*", line)
        if head:
            skipping = head.group(1).upper() in HOMEBREW_IDS
        if not skipping:
            out.append(line)
    text = "\n".join(out).rstrip("\n") + "\n"
    for title in HOMEBREW_IDS:
        text += f"\n[{title}]\n"
        for mode in ("handheld", "docked"):
            for name, mhz in zip(("cpu", "gpu", "mem"), clocks):
                text += f"{mode}_{name}={mhz}\n"
    return text


def set_clocks(clocks):
    if not CLOCK_PENDING.exists():  # else the card holds a bench's config, the backup the player's
        now = ftp_get(CLOCK_CONFIG)
        if not now or b"[values]" not in now:
            sys.exit(f"cannot read {CLOCK_CONFIG}")
        CLOCK_BACKUP.parent.mkdir(parents=True, exist_ok=True)
        CLOCK_BACKUP.write_bytes(now)
        CLOCK_PENDING.write_text("the card's horizon-oc config is a bench's: bench clocks restore\n")
    put_clock_config(with_clocks(CLOCK_BACKUP.read_text(), clocks).encode())


def put_clock_config(data):
    """Written beside the config and renamed onto it: horizon-oc reads it again when its time changes,
    and could otherwise read half of it and keep that (the time has steps of 2 s)."""
    if ftp_get(CLOCK_CONFIG) == data:
        return
    ftp_put(data, CLOCK_CONFIG + ".bench")
    subprocess.run(["curl", "-s", "--connect-timeout", "5", ftp_url("/"), "-Q", f"DELE sdmc:{CLOCK_CONFIG}",
                    "-Q", f"RNFR sdmc:{CLOCK_CONFIG}.bench", "-Q", f"RNTO sdmc:{CLOCK_CONFIG}"],
                   capture_output=True)
    if ftp_get(CLOCK_CONFIG) != data:
        ftp_put(data, CLOCK_CONFIG)
    time.sleep(3)


def restore_clocks():
    if CLOCK_PENDING.exists():
        put_clock_config(CLOCK_BACKUP.read_bytes())
        CLOCK_PENDING.unlink()


# ---- A run ----

SETTINGS = {}  # --set: lines of bench-settings.ini changed for this call


def bench_settings():
    lines = (HERE / "bench-settings.ini").read_text().splitlines()
    for key, value in SETTINGS.items():
        at = [i for i, line in enumerate(lines) if line.split(" = ")[0] == key]
        if not at:
            sys.exit(f"--set {key}: not in bench-settings.ini")
        lines[at[0]] = f"{key} = {value}"
    return ("\n".join(lines) + "\n").encode()


def launch(game, env, args):
    settings = bench_settings()
    nro = game.nro()
    if not nro.exists():
        sys.exit(f"{nro} is missing: bench build")
    ftp_put("".join(f"{k}={v}\n" for k, v in env.items()).encode(), HOME + "/env.txt")
    ftp_put(settings, SD_BENCH + "/settings.ini")
    r = subprocess.run(
        ["docker", "run", "--rm", "--network", "host", "-v", f"{nro.parent}:/nro:ro", IMAGE,
         "/opt/devkitpro/tools/bin/nxlink", "-a", IP, "-p", "openrac/openrac-test.nro",
         "--args", " ".join(args), f"/nro/{nro.name}"], capture_output=True, text=True)
    if r.returncode != 0:
        sys.exit("nxlink: " + (r.stdout + r.stderr)[-400:])


def wait_end(limit):
    """Waits until sphaira has gone and come back; False when it did not in `limit` seconds."""
    start = time.time()
    while port_open():
        if time.time() - start > 60:
            sys.exit("the program did not start (sphaira still answers after 60 s)")
        time.sleep(1)
    while time.time() - start < limit:
        time.sleep(3)
        if port_open():
            time.sleep(2)
            return True
    return False


def clock_requests(clocks):
    """The game's own requests for the same clocks: horizon-oc now and then leaves its config unapplied.
    The game asks for no GPU clock between 460 and 768 MHz handheld; there horizon-oc is alone."""
    if clocks == CLOCKS["raised"]:
        return {"OPENRAC_SWITCH_CLOCK_PROFILE": "raised", "OPENRAC_SWITCH_CLOCK_KEEP": "1"}
    env = {"OPENRAC_SWITCH_CPU_MHZ": str(clocks[0]), "OPENRAC_SWITCH_MEM_MHZ": str(clocks[2]),
           "OPENRAC_SWITCH_CLOCK_KEEP": "1"}
    if clocks[1] <= 460:
        env["OPENRAC_SWITCH_GPU_MHZ"] = str(clocks[1])
    return env


def play(game, env, args, clocks, limit):
    """A run, made again (twice at most) when its clocks were wrong."""
    for left in (2, 1, 0):
        log = play_once(game, env, args, clocks, limit)
        if "NOT the expected" not in log:
            return log
        found = [l for l in log.splitlines() if "switch clocks (expected" in l][-1:]
        say("wrong clocks, the run ended itself: " + "".join(found)[:120] + ("; again" if left else ""))
    sys.exit("the clocks were wrong three times")


def play_once(game, env, args, clocks, limit):
    """One run; the game's log. The card is put back as it was, also when the run fails."""
    need_console()
    started = time.time()
    old = ftp_get(HOME + "/test-logs/LATEST.txt")
    base = {
        "OPENRAC_DIRECT": "1",
        "OPENRAC_PRESS": game.press,
        "OPENRAC_AUDIO_TICKED": "1",
        "OPENRAC_FRAME_GRAPH": "1",
        "OPENRAC_PACING_RING": str(RING),
        "OPENRAC_SWITCH_CLOCK_EXPECT": "/".join(str(c) for c in clocks),
        **clock_requests(clocks),
    }
    ended = False
    try:
        set_clocks(clocks)
        launch(game, {**base, **env}, args)
        ended = wait_end(limit)
    finally:
        if ended or port_open():
            ftp_delete(HOME + "/env.txt")
            restore_clocks()
    if not ended:
        sys.exit(f"no answer {limit} s after the start: a crash, or the console sleeps. Bring it back to "
                 "sphaira, then: bench clean")
    new = ftp_get(HOME + "/test-logs/LATEST.txt")
    if not new or new == old:
        sys.exit("the run left no log folder: it ended before its log was opened, or crashed")
    name = new.decode().strip()
    # The live log: the run's folder lacks it, as the game still holds it open when it copies.
    log = ftp_get(f"{HOME}/openrac-{game.id}.log")
    if log is None:
        sys.exit("no log on the card")
    log = log.decode(errors="replace")
    say(f"run {name}: {time.time() - started:.0f} s")
    return log


def game_args(level):
    return ["--data", f"sdmc:{HOME}/data", "--settings", f"sdmc:{SD_BENCH}/settings.ini", "--window",
            "--no-mods", "--no-card", "--skip-movies", "--level", str(level)]


# ---- Routes ----

def route_path(name):
    return ROUTES / f"{name}.play"


def read_route(name):
    path = route_path(name)
    if not path.exists():
        sys.exit(f"no route {name}; there are: {', '.join(p.stem for p in sorted(ROUTES.glob('*.play'))) or 'none'}")
    text = path.read_text()
    _, _, id, level = text.splitlines()[0].split()
    game = next((g for g in GAMES.values() if g.id == id), None) or sys.exit(f"route {name}: no game {id}")
    end = int(re.search(r"^e (\d+)$", text, re.M).group(1))
    return text, game, int(level), end


def points(text):
    return {int(f): (float(x), float(y), float(z))
            for f, x, y, z in re.findall(r"^p (\d+) (\S+) (\S+) (\S+)$", text, re.M)}


def trim(text):
    """The recording up to its exit chord (L+R+Minus), its length in an `e` line."""
    lines, last = [], 0
    for line in text.splitlines():
        word = line.split()
        if not word:
            continue
        if word[0] == "f":  # before control OPENRAC_PRESS plays, in every run alike
            continue
        if word[0] == "c":
            held = ~int(word[2], 16)
            if held & 0x400 and held & 0x800:  # L1 and R1 together: the chord begins
                rest = text[text.index(line):].splitlines()[:40]
                if any(l.split()[:1] == ["c"] and ~int(l.split()[2], 16) & 0xC01 == 0xC01 for l in rest):
                    break
        if word[0] in "cp":
            last = int(word[1])
        lines.append(line)
    # The header is written once a level runs: put it first.
    head = [l for l in lines if l.startswith("openrac-play")]
    if not head or last < 60:
        sys.exit("the recording holds no play after control")
    lines = head + [l for l in lines if not l.startswith("openrac-play")] + [f"e {last}"]
    return "\n".join(lines) + "\n", last


# ---- The report ----

def percentile(values, p):
    s = sorted(values)
    return s[min(len(s) - 1, int(math.ceil(p / 100 * len(s))) - 1)] if s else float("nan")


def analyse(log):
    control = re.search(r"control at frame (\d+)", log)
    if not control:
        sys.exit("the player never got control in this run")
    control = int(control.group(1))
    swaps, behind, lost, rate = [], [], 0, 60
    for line in re.findall(r"^(?:tick|drawn|deferred|deferred-drawn|lost-[a-z-]+|swap),.*$", log, re.M):
        kind, tick, hz, at, due, a, b, c, _ = line.split(",")
        tick = int(tick) - control
        if tick < 60:  # the first second after control still settles
            continue
        rate = int(hz) or rate
        if kind == "swap":
            swaps.append((tick, int(at) / 1000, int(b) / 1000, int(c) / 1000))
        elif kind == "tick":
            behind.append(int(a) / 1000)
        elif kind.startswith("lost"):
            lost += 1
    if len(swaps) < 100:
        sys.exit("no pacing ring in this run's log")
    steps = [(b[0], b[1] - a[1]) for a, b in zip(swaps, swaps[1:])]
    ms = [s for _, s in steps]
    due = 1000 / rate
    span = (swaps[-1][1] - swaps[0][1]) / 1000
    mean = sum(ms) / len(ms)
    r = {
        "rate": rate, "swaps": len(swaps), "seconds": span, "fps": len(ms) / span,
        "sd": math.sqrt(sum((m - mean) ** 2 for m in ms) / len(ms)),
        "even": 100 * sum(abs(m - due) <= 1 for m in ms) / len(ms),
        "p95": percentile(ms, 95), "p99": percentile(ms, 99), "max": max(ms),
        "over 1.25": sum(m > due * 1.25 for m in ms), "over 1.5": sum(m > due * 1.5 for m in ms),
        "over 2": sum(m > due * 2 for m in ms), "lost": lost,
        "tick avg": sum(behind) / len(behind), "tick p95": percentile(behind, 95),
        "record avg": sum(s[2] for s in swaps) / len(swaps), "record p95": percentile([s[2] for s in swaps], 95),
    }
    gpu = [float(x) for x in re.findall(r"dk timing \d+ frames: GPU command span top->end avg ([\d.]+)", log)]
    if gpu:
        r["gpu avg"], r["gpu worst window"] = sum(gpu) / len(gpu), max(gpu)
    # Where: five-second stretches with the most uneven swaps.
    stretch = {}
    for tick, m in steps:
        if m > due * 1.25:
            stretch.setdefault(tick // (rate * 5), []).append((m, tick))
    worst = sorted(stretch.items(), key=lambda kv: -sum(m - due for m, _ in kv[1]))[:5]
    r["where"] = [(k * rate * 5, len(v), max(v)) for k, v in worst]
    clocks = re.findall(r"switch clocks \([^)]*\): (CPU [^;]*); [^,]*, (docked|handheld)", log)
    r["clocks"] = sorted({f"{c} {mode}" for c, mode in clocks[1:] or clocks})
    return r


COLUMNS = (("fps", "{:.2f}"), ("sd", "{:.2f}"), ("even", "{:.1f}%"), ("p95", "{:.1f}"), ("p99", "{:.1f}"),
           ("max", "{:.1f}"), ("over 1.25", "{}"), ("over 1.5", "{}"), ("over 2", "{}"), ("lost", "{}"),
           ("tick avg", "{:.1f}"), ("tick p95", "{:.1f}"), ("record avg", "{:.1f}"), ("record p95", "{:.1f}"), ("gpu avg", "{:.1f}"),
           ("gpu worst window", "{:.1f}"))


def show(runs):
    """The runs side by side, then each one's worst stretches. Milliseconds."""
    for i, (name, r) in enumerate(runs):
        say(f"[{i + 1}] {name}: {r['swaps']} swaps in {r['seconds']:.0f} s, {r['rate']} Hz; {' | '.join(r['clocks'])}")
    for key, form in COLUMNS:
        if any(key in r for _, r in runs):
            say(f"  {key:17}" + "".join(f"{form.format(r[key]) if key in r else '-':>10}" for _, r in runs))
    for i, (_, r) in enumerate(runs):
        text = "; ".join(f"{t}: {n} (worst {m:.1f} at {at})" for t, n, (m, at) in r["where"])
        say(f"  [{i + 1}] uneven swaps by tick after control: {text or 'none'}")


def commit():
    def git(*a):
        return subprocess.run(["git", "-C", str(ROOT), *a], capture_output=True, text=True).stdout.strip()
    return git("rev-parse", "--short=9", "HEAD") + ("+" if git("status", "--porcelain", "-uno") else "")


def keep(name, clocks, label, log):
    stamp = datetime.datetime.now().strftime("%m%d-%H%M%S")
    folder = OUT / f"{stamp}-{name}-{'-'.join(map(str, clocks))}{'-' + label if label else ''}"
    folder.mkdir(parents=True)
    (folder / "run.log").write_text(log)
    return folder


def note(folder, r):
    table = OUT / "results.tsv"
    keys = [k for k, _ in COLUMNS]
    if not table.exists():
        table.write_text("run\tcommit\t" + "\t".join(keys) + "\n")
    with table.open("a") as f:
        f.write(f"{folder.name}\t{commit()}\t" + "\t".join(
            f"{r[k]:.2f}" if isinstance(r.get(k), float) else str(r.get(k, "")) for k in keys) + "\n")


# ---- The commands ----

def cmd_build(a):
    game = GAMES[a.game]
    nro = game.nro()
    r = subprocess.run(
        ["docker", "run", "--rm", "-u", f"{os.getuid()}:{os.getgid()}", "-e", "HOME=/tmp", "-v", f"{ROOT}:/src",
         "-w", "/src/port", game.image, "cmake", "--build", game.folder, "--target", f"openrac-{game.id}_nro",
         f"-j{os.cpu_count()}"], capture_output=True, text=True)
    (OUT / "build.log").parent.mkdir(parents=True, exist_ok=True)
    (OUT / "build.log").write_text(r.stdout + r.stderr)
    if r.returncode != 0:
        errors = [l for l in (r.stdout + r.stderr).splitlines() if "error" in l.lower()][:15]
        sys.exit("\n".join(errors) + f"\nbuild failed: {OUT / 'build.log'}")
    say(f"built {nro} ({datetime.datetime.fromtimestamp(nro.stat().st_mtime):%H:%M:%S})")


def cmd_record(a):
    if route_path(a.name).exists() and not a.again:
        sys.exit(f"{route_path(a.name)} exists: --again records it anew")
    clocks = parse_clocks(a.clocks)
    say(f"starting level {a.level}; play, then L+R+Minus ends the recording")
    log = play(GAMES[a.game], {"OPENRAC_RECORD": f"sdmc:{SD_BENCH}/record.play"}, game_args(a.level), clocks, 3600)
    raw = ftp_get(SD_BENCH + "/record.play")
    if not raw:
        sys.exit("no recording on the card")
    folder = keep(a.name, clocks, "record", log)
    (folder / "raw.play").write_bytes(raw)
    text, last = trim(raw.decode())
    ROUTES.mkdir(exist_ok=True)
    route_path(a.name).write_text(text)
    say(f"route {a.name}: {last} ticks after control ({last / 60:.0f} s at 60 Hz) -> {route_path(a.name)}")


def replay(a, extra, label):
    text, game, level, end = read_route(a.name)
    clocks = parse_clocks(a.clocks)
    need_console()
    ftp_put(text.encode(), SD_BENCH + "/replay.play")
    env = {"OPENRAC_REPLAY": f"sdmc:{SD_BENCH}/replay.play", "OPENRAC_CONTROL_FRAMES": str(end), **extra}
    log = play(game, env, game_args(level), clocks, end / 50 + 240)
    return text, clocks, keep(a.name, clocks, label, log), log


def cmd_run(a):
    extra = {"OPENRAC_DK_TIMING": "300", **dict(e.split("=", 1) for e in a.env)}
    runs = []
    for _ in range(a.repeat):
        _, _, folder, log = replay(a, extra, a.label)
        r = analyse(log)
        note(folder, r)
        runs.append((folder.name, r))
    show(runs)


def cmd_verify(a):
    extra = {"OPENRAC_RECORD": f"sdmc:{SD_BENCH}/verify.play", **dict(e.split("=", 1) for e in a.env)}
    text, _, folder, _ = replay(a, extra, "verify")
    raw = ftp_get(SD_BENCH + "/verify.play") or b""
    (folder / "verify.play").write_bytes(raw)
    was, now = points(text), points(raw.decode())
    if not was:
        sys.exit(f"route {a.name} has no path to compare (written by hand)")
    common = sorted(was.keys() & now.keys())
    off = [f for f in common if math.dist(was[f], now[f]) > 0.02]
    if len(common) < len(was) * 0.95:
        sys.exit(f"only {len(common)} of {len(was)} points were reached")
    if off:
        far = max(math.dist(was[f], now[f]) for f in off)
        sys.exit(f"the path DIFFERS from tick {off[0]} on: {len(off)} of {len(common)} points, up to {far:.1f} units")
    say(f"the path is identical: {len(common)} points")


def cmd_report(a):
    runs = []
    for name in a.runs:
        folder = pathlib.Path(name) if pathlib.Path(name).is_dir() else OUT / name
        runs.append((folder.name, analyse((folder / "run.log").read_text())))
    show(runs)


def cmd_clocks(a):
    need_console()
    if a.what == "restore":
        restore_clocks()
    elif a.what != "show":
        set_clocks(parse_clocks(a.what))
    say((ftp_get(CLOCK_CONFIG) or b"").decode().split("\n\n", 1)[-1])


def cmd_clean(_):
    need_console()
    ftp_delete(HOME + "/env.txt")
    restore_clocks()
    say("env.txt is off the card, the clock config is the player's")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="command", required=True)
    c = sub.add_parser("build")
    c.add_argument("--game", choices=GAMES, default="rac1")
    c.set_defaults(run=cmd_build)
    c = sub.add_parser("record")
    c.add_argument("name")
    c.add_argument("--level", type=int, required=True)
    c.add_argument("--game", choices=GAMES, default="rac1")
    c.add_argument("--clocks", default="raised")
    c.add_argument("--again", action="store_true")
    c.set_defaults(run=cmd_record)
    for name, run in (("run", cmd_run), ("verify", cmd_verify)):
        c = sub.add_parser(name)
        c.add_argument("name")
        c.add_argument("--clocks", default="raised")
        c.add_argument("--env", action="append", default=[], metavar="K=V")
        c.add_argument("--set", action="append", default=[], metavar="K=V")
        if name == "run":
            c.add_argument("--repeat", type=int, default=1)
            c.add_argument("--label", default="")
        c.set_defaults(run=run)
    c = sub.add_parser("report")
    c.add_argument("runs", nargs="+")
    c.set_defaults(run=cmd_report)
    c = sub.add_parser("clocks")
    c.add_argument("what")
    c.set_defaults(run=cmd_clocks)
    sub.add_parser("clean").set_defaults(run=cmd_clean)
    a = p.parse_args()
    SETTINGS.update(kv.split("=", 1) for kv in getattr(a, "set", []))
    a.run(a)


if __name__ == "__main__":
    main()
