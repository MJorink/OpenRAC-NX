#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Online matches of many real clients, spread over several computers, and what every console showed.

The server runs on one computer (Linux). Each client computer runs a part of this script that starts
its clients, each behind its own bad connection (badlink.py), and writes down bytes, processor time
and memory. The computer that runs `run` then fetches the logs and compares every console with every
player (nettrace.py).

    netmany.py run --machines M.json --players N --out DIR [--line lan] [--scenario random] [--seed 1]
                    [--bots N] [--mode siege|ctf|deathmatch] [--late SECONDS] [--again] [--host-leaves SECONDS] [--start-timeout SECONDS]
    netmany.py table DIR... (one column per folder of runs: median and spread of each number)

--players counts real clients. The host adds --bots to them. --late delays the last client's JOIN
within --seconds (leave time to load and play). It waits in FIND until the host's first match
probe plus --late. The host must log admission within five seconds of the requested time.
--start-timeout bounds the wait for everyone to be ready. A timeout fails the run.
--again plays for --seconds, scores a flag, then plays a short second match.
--host-leaves ends the host's process in the last match. The table measures the first match.

M.json (each computer may have "prefix", words put before its commands, such as a systemd-run that gives
the match its share of a busy computer): {"server": {"ssh": "user@host" or "", "ip": "192.168.1.2", "dir": "/abs/work", "jar": "...",
"java": "java", "tools": "..."}, "clients": [{"name": "a", "ssh": "", "dir": "/abs/work", "exe": "...", "data": "...",
"tools": "/abs/rac3 tools folder", "count": 8}, ...]}. The first client computer has the host.

Lines (round trip, loss, jitter): lan; ms40; ms90 (2 %, 15 ms); ms180 (5 %, 40 ms); onebad (the last
player of each computer on a very bad line, the others on lan); noudp. A Mac has one loopback
address, so its clients share one connection and `onebad` leaves them on lan.

Scenarios: walk (netlab's two players running squares, to check this against netlab.py) and random
(run, jump, turn, fire and every weapon, wrench, back to a meeting place, seeded).
"""

from __future__ import annotations

import argparse
import bisect
import gzip
import json
import math
import os
import random
import re
import select
import shlex
import shutil
import signal
import socket
import statistics
import subprocess
import sys
import tarfile
import threading
import time
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

import menus  # noqa: E402
import netlab  # noqa: E402
import nettrace  # noqa: E402
import online  # noqa: E402

TICKS = 60
LINES = {"lan": "", "l40": "delay=15 jitter=10 loss=1", "l100": "delay=35 jitter=30 loss=3", "ms40": "delay=20", "ms90": "delay=45 loss=2 jitter=15", "ms180": "delay=90 loss=5 jitter=40",
         "slow": "delay=30 rate=96",
         "noudp": "noudp=1", "onebad": ""}
VERY_BAD = "delay=150 jitter=60 loss=10 burst=3"
# Mode order in mp_front_create.c.
MODES = ("siege", "ctf", "deathmatch")
ROOM_ENV = {"MAX_CONNECTIONS_PER_ADDRESS": "400", "MAX_GAMES_PER_IP": "400", "STATS_LOG_SECONDS": "5"}
FAMILIES = ("rac3-60-1", "rac3-pal-1", "rac3-ntsc-1")
SLOWEST = 58.0                 # ticks a second on every client
MEET = (354.0, 539.0, 201.0)   # on map 40, out of the turrets' reach (netlab.MEETS)
ARMS = (1, 2, 3, 4, 5, 6, 7, 9)


# ---- the player scripts ----

def script(rng: random.Random, start: int, seconds: int) -> str:
    """What one player does from frame START for SECONDS: entries of OPENRAC_PRESS."""
    out, at, end = [], start, start + seconds * TICKS
    while at < end:
        length = rng.randrange(20, 100)
        lx, ly = rng.choice([(128, 0), (255, 128), (128, 255), (0, 128), (218, 38), (38, 38), (218, 218), (38, 218),
                             (128, 128)])
        rx = rng.choice([128, 128, 128, 0, 255, 60, 200])
        out.append(f"{at}:0:{length}:{lx}:{ly}:{rx}:128")
        for _ in range(rng.randrange(0, 3)):
            button, hold = rng.choice([("cross", 8), ("cross", 8), ("circle", 6), ("circle", 30), ("r1", 20),
                                       ("square", 6), ("l1", 30)])
            out.append(f"{at + rng.randrange(0, length)}:{menus.BUTTONS[button]:x}:{hold}")
        at += length
    return ",".join(out)


def scripted(a_seed: int, number: int, seconds: int) -> tuple[list[str], str]:
    """The debug variables and presses of player NUMBER in the random scenario."""
    rng = random.Random(a_seed * 1000 + number)
    arms = list(ARMS)
    rng.shuffle(arms)
    warps = []
    for at in range(3, seconds + 20, 15):
        x, y = MEET[0] + rng.uniform(-9, 9), MEET[1] + rng.uniform(-9, 9)
        warps.append(f"*:{x:.1f},{y:.1f},{MEET[2]:.0f}@{at}")
    env = [f"OPENRAC_RAC3_MP_PROBE_ARM={','.join(map(str, arms))}/8",
           "OPENRAC_RAC3_MP_PROBE_WARP=" + "+".join(warps[:32])]
    return env, script(rng, 0, seconds)


def grouped(a_seed: int, number: int, seconds: int) -> tuple[list[str], str]:
    """All players stand in three rows for the first half, then fight where they stand."""
    half = seconds // 2
    x, y = MEET[0] + (number % 8 - 3.5) * 2.2, MEET[1] + (number // 8 - 1) * 2.6
    env = [f"OPENRAC_RAC3_MP_PROBE_ARM={','.join(map(str, ARMS))}/8",
           "OPENRAC_RAC3_MP_PROBE_WARP=" + "+".join(f"*:{x:.1f},{y:.1f},{MEET[2]:.0f}@{at}"
                                                     for at in range(3, seconds, 10))]
    return env, script(random.Random(a_seed * 1000 + number), half * TICKS, seconds - half)


def leaving(at: int) -> str:
    """Leaves the match by the pause menu, so that the client writes its counts: start, up to Quit,
    cross, and circle to the question (mp_pause_menu_update)."""
    return ",".join(f"{at + n * 60}:{menus.BUTTONS[button]:x}:6" for n, button in enumerate(("start", "up", "cross", "circle")))


def player_script(a: argparse.Namespace, number: int, delay: float) -> dict:
    """Options and a separate script from tick zero of each local match."""
    host = number == 0
    late = a.late if number == a.players - 1 else 0
    options, env = [], []
    if host:
        if a.bots:
            env.append(f"OPENRAC_RAC3_BOTS={a.bots}")
        if a.again:
            # CREATE GAME's saved options (mp_front_create.c). Map 40, one capture to win.
            options = ["game_new_mode = 1", "game_new_captures = 1", "game_new_bases = 0"]
            env.append(f"OPENRAC_RAC3_MP_PROBE_FLAGS=home@{a.seconds + 3}+back@{a.seconds + 20}")
        elif a.bots or a.late or a.host_leaves:
            options = ["game_new_kills = 0"]
        if a.mode and not a.again:
            options.extend(["game_new_map = 0", f"game_new_mode = {MODES.index(a.mode)}",
                            "game_new_vehicles = 1", "game_new_nodes = 1", "game_new_bases = 1",
                            "game_new_boots = 1", "game_new_teams = 0"])
            if a.room:
                options.append(f"game_new_room = {a.room}")

    length = a.seconds - late
    if a.again or a.scenario == "walk":
        presses = netlab.walk(0, length * TICKS, 1 + 2 * number)
    else:
        extra, presses = (grouped if a.scenario == "group" else scripted)(a.seed, number, length)
        env.extend(extra)
    matches = [presses]
    if a.again:
        length = max(30, a.host_leaves + 20)
        matches.append(script(random.Random(a.seed * 1000 + number), 0, length))
    if a.scenario != "walk" or a.again:
        matches[-1] += "," + leaving(length * TICKS + (900 if host else 300))
    return {"options": options, "env": env, "matches": matches, "frames": (length + a.tail) * TICKS,
            "late": late, "delay": delay}


def steps(presses: str, frames: int):
    """One --control step per tick. Overlapping button masks add and the last named stick wins."""
    starts = {}
    for entry in filter(None, presses.split(",")):
        frame, mask, length, *axes = entry.split(":")
        starts.setdefault(int(frame), []).append((int(frame) + int(length), int(mask, 16), list(map(int, axes))))
    held = []
    for frame in range(frames):
        held = [p for p in held if frame < p[0]]
        held.extend(starts.get(frame, ()))
        pad = {"cmd": "step", "buttons": 0}
        for _, mask, axes in held:
            pad["buttons"] |= mask
            if axes:
                pad["left"] = axes[:2]
            if len(axes) == 4:
                pad["right"] = axes[2:]
        yield pad


# ---- the server's computer ----

def proc_seconds(pid: int) -> tuple[float, int]:
    """Processor seconds and resident kB of PID."""
    if sys.platform == "darwin":
        out = subprocess.run(["ps", "-o", "time=,rss=", "-p", str(pid)], capture_output=True, text=True).stdout.split()
        if not out:
            return math.nan, 0
        parts = [float(p) for p in out[0].replace("-", ":").split(":")]
        total = 0.0
        for part in parts:
            total = total * 60 + part
        return total, int(out[1])
    try:
        fields = Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[1].split()
        status = Path(f"/proc/{pid}/status").read_text()
    except OSError:
        return math.nan, 0
    rss = next((int(line.split()[1]) for line in status.splitlines() if line.startswith("VmRSS:")), 0)
    return (int(fields[11]) + int(fields[12])) / os.sysconf("SC_CLK_TCK"), rss


def free_ports(ip: str) -> int:
    """A port of IP that, with the next and the seventh after it, nobody has, TCP and UDP. Another lab's
    server on the same computer is found only by asking on IP itself."""
    for _ in range(200):
        port = random.randrange(20000, 29990)
        held = []
        try:
            for offset in (0, 1, 7):
                for kind in (socket.SOCK_STREAM, socket.SOCK_DGRAM):
                    held.append(socket.socket(socket.AF_INET, kind))
                    held[-1].bind((ip, port + offset))
            return port
        except OSError:
            pass
        finally:
            for one in held:
                one.close()
    raise RuntimeError(f"no free ports on {ip}")


def serve(a: argparse.Namespace) -> int:
    """Runs the server until stdin ends, then writes its processor time once a second to DIR."""
    spec = json.loads(Path(a.spec).read_text())
    where = Path(spec["out"])
    where.mkdir(parents=True, exist_ok=True)
    jar = Path(spec["jar"])
    (where / ".env.defaults").write_text((jar.parent / ".env.defaults").read_text())
    port = free_ports(spec["ip"])
    env = {**os.environ, "HOST": spec["ip"], "API_PORT": "0", "ADMIN_WEB_PORT": "0", **ROOM_ENV,
           # The jar's own defaults name the live hub: a lab's server never gets that address.
           "HUB_ADDRESS": f"127.0.0.1:{port + 7}", "LAN_ANNOUNCE": "false",
           "FAMILY_PARTY_SIZES": ",".join(f"{f}:{spec['room']}" for f in FAMILIES), **spec.get("env", {})}
    with (where / "server.log").open("w") as log:
        server = subprocess.Popen([spec["java"], "-Xmx2g", "-jar", str(jar), "--mode", "all", "--port", str(port),
                                   "--hub-port", str(port + 7), "--http-port", str(port + 1), "--ui-directory",
                                   str(where / "ui"), "--debugging", "true"], cwd=where, env=env, stdout=log,
                                  stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
    samples = []
    ended = threading.Event()
    threading.Thread(target=lambda: (sys.stdin.read(), ended.set()), daemon=True).start()
    cert = where / "data" / "tls" / "server" / "public" / "cert.pem"
    try:
        deadline = time.monotonic() + 90
        while True:
            try:
                socket.create_connection((spec["ip"], port), 1).close()
                if cert.is_file():
                    break
            except OSError:
                pass
            if server.poll() is not None or time.monotonic() > deadline:
                print(json.dumps({"error": "server did not start"}), flush=True)
                return 1
            time.sleep(0.5)
        print(json.dumps({"port": port, "cert": cert.read_text(), "pid": server.pid}), flush=True)
        while not ended.is_set() and server.poll() is None:
            cpu, rss = proc_seconds(server.pid)
            samples.append([time.time(), cpu, rss, os.getloadavg()[0]])
            ended.wait(1)
        (where / "server.json").write_text(json.dumps({"samples": samples, "exit": server.poll()}))
    finally:
        if server.poll() is None:
            server.terminate()
            try:
                server.wait(15)
            except subprocess.TimeoutExpired:
                server.kill()
    print("stopped", flush=True)
    return 0


# ---- a client computer ----

def link(a: argparse.Namespace) -> int:
    """One bad connection with byte counts. `begin` on stdin starts the faults, `end` prints the counts."""
    import badlink

    class Counted(badlink.BadLink):
        bytes = {"up": 0, "down": 0, "tcp_up": 0, "tcp_down": 0}
        frames = {"up": 0, "down": 0}

        def _from_client(self, data, client):
            self.frames["up"] += 1
            self.bytes["up"] += len(data)
            super()._from_client(data, client)

        def _from_server(self, data, client):
            self.frames["down"] += 1
            self.bytes["down"] += len(data)
            super()._from_server(data, client)

        async def _pump(self, reader, writer, way):
            key = "tcp_up" if way is self.up else "tcp_down"
            original = reader.read

            async def read(n):
                data = await original(n)
                self.bytes[key] += len(data)
                return data

            reader.read = read
            await super()._pump(reader, writer, way)

    host, _, port = a.server.rpartition(":")
    relay = Counted((host, int(port)), a.faults, a.seed, a.address)
    relay.wait()
    relay.start()
    print("ready", flush=True)
    for line in sys.stdin:
        if line.strip() == "begin":
            relay.bytes = dict.fromkeys(relay.bytes, 0)
            relay.frames = dict.fromkeys(relay.frames, 0)
            relay.begin()
        elif line.strip() == "end":
            print(json.dumps({"bytes": relay.bytes, "datagrams": relay.frames, "lost": {
                "up": relay.up.counts["lost"], "down": relay.down.counts["lost"]}}), flush=True)
    relay.stop()
    return 0


ROOM = re.compile(r"rac3: room: (\d+) ready of (\d+) players: START (enabled|greyed)")
STAGING = re.compile(r"presence multiplayer stage=staging .*?players=(\d+)")
LISTED = re.compile(r"rac3: online: \d+ games listed, (\d+) kept")
LOAD_TIMEOUT = 120  # includes the probe's own 90 second limit waiting for heroes
TICK_PERIOD = 1.001 / TICKS


def roster(text: str, players: int) -> float:
    """Time of a frame showing the whole room on this console, or zero."""
    slots, frame, local = set(), None, False
    for m in nettrace.SEE.finditer(text):
        if frame != (m[1], m[2]):
            slots, frame, local = set(), (m[1], m[2]), False
        slots.add(m[4])
        local |= m[5] == "1"
        if len(slots) == players and local:
            return int(m[1]) / 1000
    return 0


class Console:
    """One client's pad. Only boot uses OPENRAC_PRESS. The log advances the rest of the walk."""

    def __init__(self, spec: dict, player: dict):
        self.spec, self.player = spec, player
        self.host = player["number"] == 0
        self.start = Path(spec["out"]) / "start"
        self.expected = spec["total"] - bool(spec["late"])
        self.screen = None
        self.listed = self.joining = False
        self.present = self.ready = 0
        self.enabled = self.second = False
        self.arrivals = []
        self.began = 0
        self.error = ""

    def observe(self, text: str) -> None:
        """Consume one tick of stderr. Only the host reports the START vote (mp_ui.c)."""
        if "mp screens:" in text:
            for page in screens(text):
                self.screen = page
                if page == 0x12:
                    self.expected = self.spec["total"]
                    self.present = self.ready = 0
                    self.enabled = False
        if not self.arrivals or self.second:
            for match in LISTED.finditer(text):
                self.listed = int(match[1]) > 0
            if "lobby request 1/0xf3" in text or "rac3: party " in text:
                self.joining = True
            if self.host:
                for match in ROOM.finditer(text):
                    self.ready, self.present = int(match[1]), int(match[2])
                    self.enabled = match[3] == "enabled"
            else:
                for match in STAGING.finditer(text):
                    self.present = int(match[1])
        if "probe see " not in text:
            return
        if not self.arrivals or (len(self.arrivals) == 1 and self.second and self.screen == 0x21):
            local = next((m for m in nettrace.SEE.finditer(text) if m[5] == "1"), None)
            if local:
                self.arrivals.append(int(local[1]) / 1000)
                if self.host and self.spec["late"] and len(self.arrivals) == 1:
                    self.start.write_text(f"{self.arrivals[0]}\n")
        if not self.second and not self.began and not self.player["late"]:
            self.began = roster(text, self.expected)

    def can_vote(self) -> bool:
        return (self.screen == 0x21 and self.present == self.expected
                and (not self.host or self.enabled and self.ready == self.expected))

    def leave_due(self, now: float) -> bool:
        leave = self.spec["host_leaves"]
        return bool(self.host and leave and len(self.arrivals) == len(self.player["matches"])
                    and now >= self.arrivals[-1] + leave)

    def wait(self, until, deadline: float, why: str):
        while time.time() < deadline:
            if until():
                return
            yield {"cmd": "step"}
        ready = f"{self.ready} ready, " if self.host else ""
        raise TimeoutError(f"{why} timed out ({ready}{self.present}/{self.expected} in staging)")

    def join(self, deadline: float):
        late = self.player["late"]
        if late:
            # The last computer can have other players, or just this one. Always use the
            # host's first probe, translated to this machine's clock by the coordinator.
            yield from self.wait(lambda: self.start.is_file() and self.start.read_text().endswith("\n"),
                                 deadline + LOAD_TIMEOUT, "host match start")
            target = float(self.start.read_text()) + late
            deadline = target + 5
            yield from self.wait(lambda: time.time() >= target, deadline, "late JOIN")
        while not self.joining and self.screen != 0x21:
            yield from self.wait(lambda: self.listed or self.joining, deadline, "FIND GAME listing")
            # A list refresh may have emptied FIND between selecting the row and CROSS.
            for pad in steps(online.presses("0:cross", 0), TICKS):
                if self.joining or self.screen == 0x21:
                    return
                yield pad

    def walk_until_results(self, deadline: float):
        """Walk on while the flag probe ends the match. The jumps bring the host back if it is shot
        at the other base."""
        while self.screen != 0x12 and time.time() < deadline:
            for pad in steps(netlab.walk(0, 60 * TICKS, 1), 60 * TICKS):
                if self.screen == 0x12 or time.time() >= deadline:
                    return
                yield pad

    def play(self):
        deadline = time.time() + self.spec["start_timeout"]
        yield from self.wait(lambda: self.screen == 0x19, deadline, "online hub")
        # Give the final login press time to lift. Open CREATE or FIND from the hub.
        menu = "0:down,20:down,40:cross,160:circle" if self.host else "0:down,20:cross"
        yield from steps(online.presses(menu, 120), 320 if self.host else 180)
        if not self.host:
            yield from self.join(deadline)
        for index, presses in enumerate(self.player["matches"]):
            if index:
                deadline = self.arrivals[0] + self.spec["seconds"] + self.spec["start_timeout"]
                if self.host:
                    yield from self.walk_until_results(deadline)
                yield from self.wait(lambda: self.screen == 0x12, deadline, "results")
                self.second = True
                yield from steps(online.presses("30:circle", 0), 60)
            if not self.player["late"] or index:
                # A new player clears READY in small rooms. Wait for the whole room before
                # voting. Only the host reports the game's ready count, including bots.
                yield from self.wait(lambda: self.screen == 0x21, deadline, "staging screen")
                yield from steps("", 30)  # let the staging page take the pad
                yield from self.wait(self.can_vote, deadline, "START" if self.host else "READY")
                yield from steps(online.presses("0:start" if self.host else "0:circle", 0), menus.HOLD)
            yield from self.wait(lambda: len(self.arrivals) > index, time.time() + LOAD_TIMEOUT, "local match")
            if index == 0 and self.spec["again"]:
                # Stop for the flag probe even if this computer is below 60 ticks/s.
                end = self.arrivals[0] + self.spec["seconds"] - self.player["late"]
                for pad in steps(presses, self.spec["seconds"] * TICKS):
                    if time.time() >= end or self.screen == 0x12:
                        break
                    yield pad
            else:
                yield from steps(presses, self.player["frames"])

    def drive(self, process: subprocess.Popen, path: Path) -> None:
        """--control holds between commands and uncaps vsync. Pace one acknowledged tick at a
        time at the game's 59.94 Hz. A slow renderer never accumulates commands to catch up on."""
        due = time.monotonic()
        deadline = due + self.spec["timeout"]
        pending = b""
        pads = self.play()
        with path.open("rb") as log:
            try:
                while True:
                    if b"\n" not in pending:
                        left = deadline - time.monotonic()
                        if not self.arrivals:
                            left = min(left, self.spec["start_timeout"])
                        if left <= 0 or not select.select([process.stdout], [], [], left)[0]:
                            self.error = "control channel timed out"
                            raise subprocess.TimeoutExpired(process.args, self.spec["timeout"])
                        block = process.stdout.read(8192)
                        if not block:
                            return
                        pending += block
                        continue
                    line, _, pending = pending.partition(b"\n")
                    if not line.startswith(b"@openrac-control "):
                        continue
                    if not json.loads(line.split(b" ", 1)[1])["ok"]:
                        self.error = "game refused a control command"
                        return
                    if len(self.arrivals) < len(self.player["matches"]) or not (self.began or self.player["late"]):
                        self.observe(log.read().decode(errors="replace"))
                    pad = next(pads, None)
                    if pad is None:
                        return
                    now = time.monotonic()
                    if now < due:
                        time.sleep(due - now)
                    due = max(due, now) + TICK_PERIOD
                    process.stdin.write(json.dumps(pad).encode() + b"\n")
                    process.stdin.flush()
            except TimeoutError as error:
                self.error = str(error)
            except (BrokenPipeError, ValueError):
                # A planned host departure (its pipe is closed) or a crash. The runner checks the
                # exit status.
                return


def clients(a: argparse.Namespace) -> int:
    """This computer's players of one match, from the SPEC the run wrote."""
    spec = json.loads(Path(a.spec).read_text())
    out = Path(spec["out"])
    out.mkdir(parents=True, exist_ok=True)
    server_dir = out / "server"
    (server_dir / "data" / "tls" / "server" / "public").mkdir(parents=True, exist_ok=True)
    (server_dir / "data" / "tls" / "server" / "public" / "cert.pem").write_text(spec["cert"])
    (server_dir / ".env.defaults").write_text(spec["env_defaults"])
    links, processes = {}, {}
    shared = sys.platform == "darwin"
    for index, player in enumerate(spec["players"]):
        key = "mac" if shared else player["name"]
        if key not in links:
            address = "127.0.0.1" if shared else f"127.0.0.{2 + index}"
            faults = "" if shared and spec["line"] == "onebad" else player["faults"]
            process = subprocess.Popen(
                [sys.executable, str(HERE / "netmany.py"), "link", "--server", f"{spec['ip']}:{spec['port']}",
                 "--address", address, "--seed", str(spec["seed"] + player["number"]), "--faults", faults],
                stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
            if process.stdout.readline().strip() != "ready":
                raise RuntimeError(f"no connection for {player['name']}")
            links[key] = (process, address)
    settings = dict(out=out, window_size="320x180", aspect="16:9", shots=False,
                    timeout=spec["timeout"], ask_rules=False, version="pal", exe=Path(spec["exe"]),
                    data=Path(spec["data"]))
    base = ["OPENRAC_NO_RENDER=1", "OPENRAC_SOFTWARE_GL=1", "SDL_VIDEODRIVER=offscreen",
            "OPENRAC_RAC3_MP_PROBE=1,corr", *spec.get("env", [])]

    consoles = {p["name"]: Console(spec, p) for p in spec["players"]}

    def one(player: dict) -> dict:
        name = player["name"]
        _, address = links["mac" if shared else name]
        # Even the late player logs in now, so boot time never comes out of --late.
        time.sleep(player["delay"])
        env = base + player["env"]
        if player["number"] in spec["draw"]:
            # A picture every few seconds, beside the log; the other players draw nothing.
            env = [e for e in env if e != "OPENRAC_NO_RENDER=1"]
            at = spec["draw"].index(player["number"])
            env += [f"OPENRAC_FREECAM={view}" for view in spec["view"][at:at + 1] if view != "-"]
            env += [f"OPENRAC_SHOT={spec['shot_every'] * TICKS}:{out / name}-"]
        own = argparse.Namespace(**settings, frames=spec["timeout"] * TICKS, env=env,
                                 options=player["options"])
        if player["number"] in spec["draw"]:
            own.window_size = "960x540"
        return online.play(name, "", own, spec["port"], address=address,
                           started=lambda p: processes.__setitem__(name, p), drive=consoles[name].drive)

    result = {"machine": spec["machine"], "players": {}, "samples": []}
    early = [c for c in consoles.values() if not c.player["late"]]
    host = consoles.get("p00")
    began_time = None
    ended = False
    killed = set()
    with ThreadPoolExecutor(len(consoles)) as pool:
        runs = {p["name"]: pool.submit(one, p) for p in spec["players"]}
        while not all(r.done() for r in runs.values()) or (killed and began_time and not ended):
            time.sleep(1)
            now = time.time()
            sample = {"t": now, "load": os.getloadavg()[0], "cpu": {}, "rss": {}}
            for name, process in list(processes.items()):
                if process.poll() is None:
                    sample["cpu"][name], sample["rss"][name] = proc_seconds(process.pid)
            result["samples"].append(sample)
            if not began_time:
                if early and all(c.began for c in early):
                    began_time = max(c.began for c in early)
                elif not early and (out / "start").is_file():
                    stamp = (out / "start").read_text()
                    if stamp.endswith("\n"):
                        began_time = float(stamp)
                if began_time:
                    for process, _ in links.values():
                        process.stdin.write("begin\n")
                        process.stdin.flush()
            if host and not killed and host.leave_due(now) and processes["p00"].poll() is None:
                processes["p00"].send_signal(signal.SIGTERM)
                # glibc 2.41 and later wait at exit for the thread that reads the controls.
                processes["p00"].stdin.close()
                killed.add("p00")
            if began_time and not ended and now - began_time >= spec["seconds"]:
                ended = True
                result["links"] = {}
                for key, (process, _) in links.items():
                    process.stdin.write("end\n")
                    process.stdin.flush()
                    result["links"][key] = json.loads(process.stdout.readline())
        result["exit"] = {n: r.result()["code"] for n, r in runs.items()}
    result["began"], result["ended"] = began_time, began_time + spec["seconds"] if began_time and ended else None
    result["killed"] = sorted(killed)
    result["errors"] = {n: c.error for n, c in consoles.items() if c.error}
    for process, _ in links.values():
        process.stdin.close()
        process.wait(10)
    (out / "machine.json").write_text(json.dumps(result))
    print("done", flush=True)
    return 0


# ---- the run ----

def sh(machine: dict, command: str, check: bool = True, **kwargs) -> subprocess.CompletedProcess:
    args = ["ssh", "-o", "BatchMode=yes", machine["ssh"], command] if machine.get("ssh") else ["bash", "-c", command]
    return subprocess.run(args, check=check, capture_output=True, text=True, **kwargs)


def put(machine: dict, text: str, path: str) -> None:
    args = ["ssh", "-o", "BatchMode=yes", machine["ssh"], f"cat > {shlex.quote(path)}"] if machine.get("ssh") \
        else ["bash", "-c", f"cat > {shlex.quote(path)}"]
    subprocess.run(args, input=text, check=True, text=True)


def remote_clock(machine: dict) -> float:
    """MACHINE's wall clock minus this computer's, in seconds, from the quickest of a few asks."""
    if not machine.get("ssh"):
        return 0.0
    code = "import sys,time\nfor _ in sys.stdin: print(repr(time.time()), flush=True)"
    ask = subprocess.Popen(["ssh", "-o", "BatchMode=yes", machine["ssh"], f"python3 -u -c {shlex.quote(code)}"],
                           stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    best = (math.inf, 0.0)
    for _ in range(40):
        before = time.time()
        ask.stdin.write("\n")
        ask.stdin.flush()
        there = float(ask.stdout.readline())
        after = time.time()
        best = min(best, (after - before, there - (before + after) / 2))
    ask.stdin.close()
    ask.wait(10)
    return best[1]


def forward_start(plans: list, clocks: dict) -> None:
    """Give a remote late player the host's match time, even on a machine with other players."""
    first, src, spec = plans[0]
    last, dst, _ = plans[-1]
    if len(plans) == 1 or not spec["late"]:
        return
    limit = spec["start_timeout"] + LOAD_TIMEOUT
    stamp = sh(first, f"for i in $(seq {limit}); do if test -s {src}/start; then "
                      f"cat {src}/start; break; fi; sleep 1; done").stdout
    if stamp:
        there = float(stamp) - clocks[first["name"]] + clocks[last["name"]]
        put(last, f"{there}\n", f"{dst}/start")


def collect(machine: dict, folder: str, where: Path) -> None:
    """Copies the logs of a run from FOLDER on MACHINE into WHERE (tar and ssh: Windows has no rsync)."""
    script = f"cd {shlex.quote(folder)} && find . -name run.log -o -name machine.json -o -name '*.png' | tar -czf - -T -"
    remote = ["ssh", "-o", "BatchMode=yes", machine["ssh"]] if machine.get("ssh") else ["sh", "-c"]
    with subprocess.Popen([*remote, script], stdout=subprocess.PIPE) as sending:
        with tarfile.open(fileobj=sending.stdout, mode="r|gz") as logs:
            logs.extractall(where, filter="data")
        sending.stdout.read()
    if sending.returncode:
        raise SystemExit(f"{machine['name']}: the logs could not be copied")


def run(a: argparse.Namespace) -> int:
    machines = json.loads(a.machines.read_text())
    out = a.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    stamp = time.strftime("%H%M%S")
    name = f"{a.tag}-{a.line}-{a.players}p-s{a.seed}-{stamp}"
    server = machines["server"]
    client_machines = machines["clients"]
    shares = [int(n) for n in a.split.split(",")] if a.split else spread(a.players, client_machines)
    if len(shares) != len(client_machines) or min(shares) < 0 or sum(shares) != a.players:
        raise SystemExit(f"split {shares} does not give {a.players} players on {len(client_machines)} computers")
    total = a.players + a.bots
    room = a.room or max(8, total)
    server_env = {"MAX_BOTS": str(a.bots)} if a.bots else {}
    server_env.update(e.split("=", 1) for e in a.server_env)
    sdir = f"{server['dir']}/{name}"
    sh(server, f"mkdir -p {sdir}")
    put(server, json.dumps({"out": sdir, "ip": server["ip"], "jar": server["jar"], "java": server.get("java", "java"),
                            "room": room, "env": server_env}), f"{sdir}/spec.json")
    command = f"exec {server.get('prefix', '')} nice -n 5 python3 {server['tools']}/netmany.py serve {sdir}/spec.json"
    args = ["ssh", "-o", "BatchMode=yes", server["ssh"], command] if server.get("ssh") else ["bash", "-c", command]
    serving = subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    info = json.loads(serving.stdout.readline())
    if "error" in info:
        raise RuntimeError(info["error"])
    defaults = sh(server, f"cat {sdir}/.env.defaults").stdout
    clocks = {m["name"]: remote_clock(m) for m in client_machines}
    server_clock = remote_clock(server)
    number, plans = 0, []
    for machine, share in zip(client_machines, shares):
        if not share:
            continue
        players = []
        for i in range(share):
            faults = VERY_BAD if a.line == "onebad" and i == share - 1 and number else LINES[a.line]
            players.append({"name": f"p{number:02}", "number": number, "faults": faults,
                            **player_script(a, number, i * a.stagger)})
            number += 1
        cdir = f"{machine['dir']}/{name}-{machine['name']}"
        plans.append((machine, cdir, {
            "machine": machine["name"], "out": cdir, "exe": machine["exe"], "data": machine["data"],
            "ip": server["ip"], "port": info["port"], "cert": info["cert"], "env_defaults": defaults,
            "players": players, "total": total, "seed": a.seed, "scenario": a.scenario, "line": a.line,
            "seconds": a.seconds, "env": a.env, "late": a.late, "again": a.again, "host_leaves": a.host_leaves,
            "start_timeout": a.start_timeout, "draw": a.draw, "shot_every": a.shot_every, "view": a.view,
            "timeout": (a.start_timeout + LOAD_TIMEOUT) * (1 + a.again)
                       + 3 * (a.seconds + a.tail + (max(30, a.host_leaves + 20) if a.again else 0))}))

    def go(plan) -> str:
        machine, cdir, spec = plan
        sh(machine, f"mkdir -p {cdir}")
        put(machine, json.dumps(spec), f"{cdir}/spec.json")
        python = machine.get("python", "python3")
        done = sh(machine, f"cd {cdir} && {machine.get('prefix', '')} nice -n {machine.get('nice', 5)} timeout {spec['timeout'] + 120} {python} "
                           f"{machine['tools']}/netmany.py clients {cdir}/spec.json", check=False)
        (out / f"{name}-{machine['name']}.out").write_text(done.stdout + done.stderr)
        return machine["name"]

    began = time.time()
    try:
        with ThreadPoolExecutor(len(plans)) as pool:
            runs = [pool.submit(go, plan) for plan in plans]
            forward_start(plans, clocks)
            for job in runs:
                job.result()
    finally:
        serving.stdin.close()
        serving.wait(60)
    here = out / name
    here.mkdir(exist_ok=True)
    for machine, cdir, _ in plans:
        where = here / machine["name"]
        where.mkdir(exist_ok=True)
        collect(machine, cdir, where)
        sh(machine, f"rm -r {cdir}")
    server_json = sh(server, f"cat {sdir}/server.json", check=False).stdout
    (here / "server.json").write_text(server_json or "{}")
    (here / "server.log").write_text(sh(server, f"cat {sdir}/server.log", check=False).stdout)
    sh(server, f"rm -r {sdir}")
    meta = {"name": name, "tag": a.tag, "players": a.players, "split": shares, "line": a.line, "scenario": a.scenario,
            "seed": a.seed, "seconds": a.seconds, "room": room, "server": server["ip"], "clocks": clocks, "server_clock": server_clock,
            "bots": a.bots, "mode": a.mode, "late": a.late, "again": a.again, "host_leaves": a.host_leaves, "start_timeout": a.start_timeout,
            "require_extensions": a.require_extensions, "env": a.env, "server_env": server_env, "jar": server["jar"],
            "exes": {m["name"]: m["exe"] for m, _, _ in plans}, "started": began, "wall": round(time.time() - began),
            "time": time.strftime("%F %T")}
    (here / "meta.json").write_text(json.dumps(meta, indent=1))
    result = analyse(here, a.procs)
    print(summary(result))
    if not a.keep_logs:
        for log in here.glob("*/*/run.log"):
            with log.open("rb") as plain, gzip.open(f"{log}.gz", "wb", compresslevel=1) as packed:
                shutil.copyfileobj(plain, packed)
            log.unlink()
    return 0 if result["ok"] else 1


def spread(players: int, machines: list[dict]) -> list[int]:
    """PLAYERS over the computers, one at a time where there is room (each has `count`, its most)."""
    shares = [0] * len(machines)
    while sum(shares) < players:
        free = [i for i, m in enumerate(machines) if shares[i] < m["count"]]
        if not free:
            raise SystemExit(f"the computers carry {sum(m['count'] for m in machines)} players, not {players}")
        i = min(free, key=lambda i: (shares[i] / machines[i]["count"], i))
        shares[i] += 1
    return shares


# ---- the analysis ----

SCREENS = re.compile(r"rac3: mp screens: current (\d+) popup -?\d+ ids((?: (?:0x[\da-f]+|0))+)")


def screens(text: str):
    """The current page of each stack, ignoring pages underneath it and popups above it."""
    for m in SCREENS.finditer(text):
        ids = m[2].split()
        if int(m[1]) < len(ids):
            yield int(ids[int(m[1])], 0)


def events(lines, offset_ms: float = 0) -> dict:
    """Date the room messages by the last local probe frame."""
    out = {"bots": [], "results": False, "staging": False, "second": 0, "claims": {}, "leaves": 0,
           "warnings": 0, "movement": {}}
    now = 0
    for line in lines:
        if "probe see " in line:
            if " own=1 " in line and (m := nettrace.SEE.search(line)):
                now = int(int(m[1]) - offset_ms)
                out.setdefault("first", now)
                if out["staging"] and not out["second"]:
                    out["second"] = now
            continue
        if "[error] ==== the program stopped:" in line:
            out["crash"] = True
        if "rac3: " not in line:
            continue
        if "mp screens:" in line and now:
            for page in screens(line):
                if page == 0x12:
                    out["results"] = True
                if page == 0x21 and out["results"]:
                    out["staging"] = True
        elif m := re.search(r"rac3: party \S+ gen=\d+ session=(\d+) client=(\d+) host=(\d+)", line):
            out.setdefault("session", int(m[1]))
            out.setdefault("client", int(m[2]))
            out.setdefault("host", int(m[3]))
        elif m := re.search(r"rac3: bot (\d+) starts", line):
            out["bots"].append(int(m[1]))
        elif m := re.search(r"rac3: late join client=(\d+) ", line):
            out.setdefault("joins", {})[int(m[1])] = now
        elif "rac3: late join has the match," in line and "snapshot=2" in line:
            out["late"] = True
        elif "rac3: room open again," in line and out["results"]:
            out["reopened"] = True
        elif m := re.search(r"rac3: host session=(\d+) client=\d+ previous=(\d+) epoch=(\d+)", line):
            out.setdefault("election", (int(m[1]), int(m[2]), int(m[3])))
            out.setdefault("changed", now)
        elif "election" in out and (m := re.search(r"rac3: match host=(\d+) started=1 ", line)):
            out["hosting"] = int(m[1])
        elif m := nettrace.MOVEMENT.search(line):
            out["movement"] = dict(zip(("received", "repaired", "lost", "doubles"), map(int, m.groups())))
        elif m := nettrace.CLAIM.search(line):
            out["claims"][m[1]] = out["claims"].get(m[1], 0) + 1
        elif "rac3: member leave" in line:
            out["leaves"] += 1
        elif "[warning] rac3: refused" in line:
            out["warnings"] += 1
    return out


def load(path: Path, offset_ms: float):
    own, others = nettrace.read(path)
    for tracks in (own, others):
        for track in tracks.values():
            track.ms = [int(ms - offset_ms) for ms in track.ms]
    with path.open(errors="replace") as lines:
        return own, others, events(lines, offset_ms)


def pair(job) -> dict:
    real, shown = job
    view = nettrace.compare(real, shown)
    return view.__dict__


def middle(values: list[float], share: float = 0.5) -> float:
    values = [v for v in values if not math.isnan(v)]
    return nettrace.percentile(values, share) if values else math.nan


def check_matches(meta, traces, start, end, problems):
    """Check each live roster separately. A slot seen before a transition cannot prove a return."""
    total = meta["players"] + meta.get("bots", 0)
    again, leave = meta.get("again"), meta.get("host_leaves")
    notes = {name: e for name, (_, _, e) in traces.items()}
    host = notes.get("p00", {})
    stats = {}
    ticks = {}

    def check(label, names, begin, finish, count, rates=True, away=frozenset()):
        # Compare simultaneous slots, including the bots, on each console near the end.
        rosters, owners = {}, set()
        for name in names:
            own, others, _ = traces[name]
            local = {s: t.between(begin, finish) for s, t in own.items()}
            local = {s: t for s, t in local.items() if t.ms}
            if len(local) != 1:
                problems.append(f"{label}: {name} has {len(local)} local players")
                continue
            slot, track = next(iter(local.items()))
            owners.add(slot)
            if rates:
                ticks[name if label == "first" else f"{name} {label}"] = nettrace.ticks(track)
            # Every hero in one frame has exactly the same probe timestamp.
            if track.ms[-1] < finish - 1000 or track.ms[-1] - track.ms[0] < 1000:
                problems.append(f"{label}: {name} stopped early or played under one second")
            at = track.ms[-1]
            rosters[name] = {slot} | {s for s, t in others.items() if s not in away
                                      and bisect.bisect_left(t.ms, at) < bisect.bisect_right(t.ms, at)}
            if label == "after_leave" and count > 1 and not any(
                    len(set(others[s].between(begin, finish).pos)) > 1 for s in rosters[name] - {slot}):
                problems.append(f"{name}: no other player moved after the election")
        stats[label + "_seen_min"] = min(map(len, rosters.values()), default=0)
        if len(owners) != len(names):
            problems.append(f"{label}: {len(owners)} distinct local slots for {len(names)} clients")
        for name, slots in rosters.items():
            if len(slots) != count or not owners <= slots or slots != next(iter(rosters.values())):
                problems.append(f"{label}: {name} saw slots {sorted(slots)}, expected the same {count} everywhere")

    bots = meta.get("bots", 0)
    if bots:
        stats["bots_started"] = len(host.get("bots", []))
        if sorted(set(host.get("bots", []))) != list(range(1, bots + 1)):
            problems.append(f"host bot starts {host.get('bots', [])}, expected {bots}")
    if meta.get("late"):
        name = f"p{meta['players'] - 1:02}"
        guest = notes.get(name, {})
        joined = host.get("joins", {}).get(guest.get("client"))
        delay = (joined - host["first"]) / 1000 if joined and "first" in host else math.nan
        stats["joined_s"] = delay
        if not guest.get("late") or math.isnan(delay) or abs(delay - meta["late"]) > 5:
            problems.append(f"{name}: expected late JOIN at {meta['late']} s and both snapshots, got {delay:g} s")
        if joined:
            check("before_join", notes.keys() - {name}, start, joined - 500, total - 1, False)

    last = host.get("second" if again else "first", 0)
    departure = last + (leave or 0) * 1000
    check("first", notes, start, departure - 1 if leave and not again else end, total)
    if again:
        for key in ("results", "staging", "second"):
            missing = [n for n, e in notes.items() if not e[key]]
            stats[key] = len(notes) - len(missing)
            if missing:
                problems.append(f"no {key} after the previous step on {missing}")
        if not host.get("reopened"):
            problems.append("host never reopened the room after results")
        if last:
            check("second", notes, last, departure - 1 if leave else last + 15000, total)
    if leave:
        survivors = notes.keys() - {"p00"}
        elections = {notes[n].get("election") for n in survivors}
        if len(elections) != 1 or None in elections:
            problems.append(f"survivors disagree or never elected a host: {elections}")
        else:
            new, old, epoch = elections.pop()
            stats["new_host"] = new
            if new == old or old != host.get("session") or not any(
                    notes[n].get("session") == new == notes[n].get("hosting") for n in survivors):
                problems.append(f"unexpected host change {old} to {new} at epoch {epoch}")
            changed = [notes[n]["changed"] for n in survivors]
            # The server gives a host that vanished about 15 s to come back.
            if min(changed) < departure - 1000 or max(changed) > departure + 20000:
                problems.append("host change outside the planned departure")
            finish = max(changed) + 7000
            # Its seat waits for two minutes, and its hero stands there for the others until then.
            seat = {s for s, t in traces["p00"][0].items() if t.between(last, departure).ms}
            check("after_leave", survivors, max(changed) + 1000, finish if again else max(finish, end),
                  len(survivors), away=seat)
    return stats, ticks


def analyse(here: Path, procs: int = 6) -> dict:
    meta = json.loads((here / "meta.json").read_text())
    server = json.loads((here / "server.json").read_text())
    machines = {p.parent.name: json.loads(p.read_text()) for p in here.glob("*/machine.json")}
    problems = []
    logs, offsets = {}, {}
    killed = False
    for m, info in machines.items():
        for player, error in info.get("errors", {}).items():
            problems.append(f"{player} ({m}): {error}")
        for player, code in info["exit"].items():
            log = here / m / player / "run.log"
            if not log.is_file():
                problems.append(f"{player} ({m}): missing log")
                continue
            logs[player] = log
            offsets[player] = meta["clocks"][m] * 1000
            intended = player == "p00" and meta.get("host_leaves") and player in info.get("killed", [])
            killed |= bool(intended)
            if code != 0 and not (intended and code == -signal.SIGTERM):
                problems.append(f"{player} ({m}): exit {code}")
        if not info["began"]:
            problems.append(f"{m}: never saw the starting roster")
        elif not info.get("ended"):
            problems.append(f"{m}: measurement ended early")
    if meta.get("host_leaves") and not killed:
        problems.append("host departure was not triggered")
    if len(logs) != meta["players"]:
        problems.append(f"{len(logs)} logs for {meta['players']} players")
    with ProcessPoolExecutor(procs) as pool:
        traces = dict(zip(logs, pool.map(load, logs.values(), [offsets[n] for n in logs])))
    began = [info["began"] - meta["clocks"][m] for m, info in machines.items() if info["began"]]
    start_ms = max(began) * 1000 if began else 0
    end_ms = start_ms + meta["seconds"] * 1000
    match_stats, ticks = check_matches(meta, traces, start_ms, end_ms, problems)
    real = {name: (slot, part) for name, (own, _, _) in traces.items()
            for slot, track in own.items() if (part := track.between(start_ms, end_ms)).ms}
    jobs, keys = [], []
    for viewer, (_, others, _) in traces.items():
        for other, (slot, track) in real.items():
            if other != viewer:
                keys.append((viewer, other))
                jobs.append((track, others.get(slot, nettrace.Track()).between(start_ms, end_ms)))
    with ProcessPoolExecutor(procs) as pool:
        views = dict(zip(keys, pool.map(pair, jobs, chunksize=1)))
    judged = [v for v in views.values() if not math.isnan(v["delay"])]
    # One value a player: how the others see them, the middle of the viewers.
    players = {}
    for (viewer, other), view in views.items():
        if not math.isnan(view["delay"]):
            players.setdefault(other, []).append(view)
    per_player = {}
    for key in ("delay", "delay_p90", "error_p50", "error_p95", "stopped", "jumps"):
        values = [middle([v[key] for v in seen_by]) for seen_by in players.values()]
        per_player[f"player_{key}_median"] = middle(values)
        per_player[f"player_{key}_p90"] = middle(values, 0.9)
    movement = {name: e["movement"] for name, (_, _, e) in traces.items()}
    missing = sum(1 for (viewer, other) in keys if not views[viewer, other]["seconds"])
    claims, leaves, warnings = {}, 0, 0
    for name, (_, _, e) in traces.items():
        if e.get("crash"):
            problems.append(f"{name}: crash report in client log")
        for why, count in e["claims"].items():
            claims[why] = claims.get(why, 0) + count
        leaves += e["leaves"]
        warnings += e["warnings"]
    host = "p00" if "p00" in logs else None
    world = {}
    if host:
        for name, log in logs.items():
            if name != host:
                world[name] = nettrace.world(logs[host], log, 600, offsets[host], offsets[name])
    # Bytes and datagrams per player, per second, inside the window.
    traffic = {"up": [], "down": [], "dg_up": [], "dg_down": [], "tcp_up": [], "tcp_down": []}
    for m, info in machines.items():
        shared = "mac" in info.get("links", {}) and len(info["links"]) == 1
        for counts in info.get("links", {}).values():
            n = len(info["exit"]) if shared else 1
            seconds = meta["seconds"]
            for _ in range(n):
                for key, source, field in (("up", "bytes", "up"), ("down", "bytes", "down"), ("dg_up", "datagrams", "up"),
                                           ("dg_down", "datagrams", "down"), ("tcp_up", "bytes", "tcp_up"),
                                           ("tcp_down", "bytes", "tcp_down")):
                    traffic[key].append(counts[source][field] / n / seconds)
    cpu, rss, loads = {}, {}, {}
    for m, info in machines.items():
        if not info["began"]:
            continue
        window = [s for s in info["samples"] if s["rss"] and info["began"] <= s["t"] <= info["began"] + meta["seconds"]]
        if len(window) > 2:
            first, last = window[0], window[-1]
            shares = [(last["cpu"][n] - first["cpu"][n]) / (last["t"] - first["t"]) * 100
                      for n in last["cpu"] if n in first["cpu"]]
            cpu[m] = round(statistics.mean(shares), 1) if shares else None
            rss[m] = round(statistics.mean(max(s["rss"].get(n, 0) for s in window) for n in last["rss"]) / 1024)
            loads[m] = round(max(s["load"] for s in window), 1)
    server_cpu = server_rss = math.nan
    if server.get("samples"):
        ahead = meta["server_clock"]
        window = [s for s in server["samples"] if start_ms / 1000 <= s[0] - ahead <= end_ms / 1000]
        if len(window) > 2:
            server_cpu = (window[-1][1] - window[0][1]) / (window[-1][0] - window[0][0]) * 100
            server_rss = max(s[2] for s in window) / 1024
    served = (here / "server.log").read_text(errors="replace") if (here / "server.log").is_file() else ""
    if not served.strip() or server.get("exit", "missing") is not None:
        problems.append(f"empty server log or server exited early ({server.get('exit', 'missing')})")
    for message in ("Relay refused", "Relay drop (invalid)"):
        if message in served:
            problems.append(f"server: {message} {served.count(message)} times")
    granted = sorted({int(x, 16) for x in re.findall(r"Secure UDP session=\S+ extensions=(0x[0-9a-fA-F]+)", served)})
    need = int(meta.get("require_extensions", "0"), 0)
    if need and (not granted or any(g & need != need for g in granted)):
        problems.append(f"the server granted {[hex(g) for g in granted]}, not {need:#x} to every session")
    stats = {
        **match_stats,
        **per_player,
        "extensions": " ".join(hex(g) for g in granted),
        "delay_ms": middle([v["delay"] for v in judged]),
        "delay_p95_ms": middle([v["delay_p95"] for v in judged]),
        "error_p50_units": middle([v["error_p50"] for v in judged]),
        "error_p95_units": middle([v["error_p95"] for v in judged]),
        "error_mean_units": middle([v["error_mean"] for v in judged]),
        "jumps_min": middle([v["jumps"] for v in judged]),
        "jumps_min_worst": middle([v["jumps"] for v in judged], 0.95),
        "stopped_ms_min": middle([v["stopped"] for v in judged]),
        "stopped_ms_min_worst": middle([v["stopped"] for v in judged], 0.95),
        "judged_pairs": len(judged),
        "pairs": len(keys),
        "unseen_pairs": missing,
        "ticks_s": middle([t.rate for t in ticks.values()]),
        "ticks_s_worst": min((t.rate for t in ticks.values() if not math.isnan(t.rate)), default=math.nan),
        "tick_gap_ms": max((t.gap for t in ticks.values()), default=math.nan),
        # The client prints these only when a player leaves: without such a line nothing was counted.
        "lost_pct": 100 * sum(m.get("lost", 0) for m in movement.values())
        / max(sum(m.get("received", 0) for m in movement.values()), 1) if any(movement.values()) else math.nan,
        "repaired": sum(m.get("repaired", 0) for m in movement.values()) if any(movement.values()) else math.nan,
        "doubles": sum(m.get("doubles", 0) for m in movement.values()) if any(movement.values()) else math.nan,
        "up_kbit_s": middle(traffic["up"]) * 8 / 1000,
        "down_kbit_s": middle(traffic["down"]) * 8 / 1000,
        "datagrams_up_s": middle(traffic["dg_up"]),
        "datagrams_down_s": middle(traffic["dg_down"]),
        "tcp_up_kbit_s": middle(traffic["tcp_up"]) * 8 / 1000,
        "tcp_down_kbit_s": middle(traffic["tcp_down"]) * 8 / 1000,
        "room_down_kbit_s": sum(traffic["down"]) * 8 / 1000,
        "room_up_kbit_s": sum(traffic["up"]) * 8 / 1000,
        "room_down_datagrams_s": sum(traffic["dg_down"]),
        "room_up_datagrams_s": sum(traffic["dg_up"]),
        "server_cpu_pct": server_cpu,
        "server_rss_mb": server_rss,
        "claims": claims,
        "member_leaves": leaves,
        "refused_relays": warnings,
        "world_missing_looks": max((w["missing"] for w in world.values()), default=0),
        "world_health_looks": max((w["health"] for w in world.values()), default=0),
        "world_two_masters_looks": max((w["two_masters"] for w in world.values()), default=0),
    }
    if not judged:
        problems.append("no pair could be compared")
    if missing:
        problems.append(f"{missing} of {len(keys)} pairs never showed the other player moving")
    slow = [f"{name} {t.rate:.2f}" for name, t in ticks.items() if math.isnan(t.rate) or t.rate < SLOWEST]
    overloaded = bool(slow)
    if slow:
        problems.append(f"below {SLOWEST:g} ticks/s or missing: " + ", ".join(slow))
    result = {"meta": meta, "stats": stats, "client_cpu_pct": cpu, "client_rss_mb": rss, "load": loads,
              "ticks": {n: t.__dict__ for n, t in ticks.items()}, "movement": movement, "problems": problems,
              "overloaded": overloaded, "ok": not problems}
    (here / "result.json").write_text(json.dumps(result, indent=1))
    return result


def summary(result: dict) -> str:
    meta, stats = result["meta"], result["stats"]
    lines = [f"{meta['name']}: {meta['players']} players {meta['split']}, line {meta['line']}, {meta['seconds']} s, "
             f"{meta.get('bots', 0)} bots, late {meta.get('late', 0)} s, again {meta.get('again', False)}, "
             f"host leaves {meta.get('host_leaves', 0)} s: {'PASS' if result['ok'] else 'FAIL'}"]
    lines.append("  " + ", ".join(f"{k} {v:.4g}" if isinstance(v, float) else f"{k} {v}" for k, v in stats.items()))
    lines.append(f"  client cpu % {result['client_cpu_pct']} rss MB {result['client_rss_mb']} load {result['load']}")
    lines += [f"  ! {p}" for p in result["problems"]]
    return "\n".join(lines)


ROWS = ("player_delay_median", "player_delay_p90", "player_delay_p90_median", "player_delay_p90_p90",
        "player_error_p50_median", "player_error_p50_p90", "player_error_p95_median", "player_error_p95_p90",
        "player_stopped_median", "player_stopped_p90", "player_jumps_median", "player_jumps_p90", "ticks_s",
        "ticks_s_worst", "lost_pct", "repaired", "doubles", "up_kbit_s", "down_kbit_s", "datagrams_up_s",
        "datagrams_down_s", "room_down_kbit_s", "server_cpu_pct", "unseen_pairs", "world_missing_looks",
        "world_health_looks", "member_leaves")


def table(a: argparse.Namespace) -> int:
    """One column for each folder: the median (and the spread) of its runs that were not overloaded."""
    columns = []
    for folder in a.dirs:
        results = [json.loads(p.read_text()) for p in sorted(Path(folder).glob("**/result.json"))]
        kept = [r for r in results if not r["overloaded"]]
        columns.append((Path(folder).name, kept, len(results) - len(kept)))
    print("| number | " + " | ".join(f"{n} ({len(k)} runs{f', {t} thrown away' if t else ''})" for n, k, t in columns) + " |")
    print("|---|" + "---|" * len(columns))
    for row in ROWS:
        cells = []
        for _, kept, _ in columns:
            values = [r["stats"][row] for r in kept if not math.isnan(r["stats"][row])]
            cells.append(f"{statistics.median(values):.3g} ({min(values):.3g}-{max(values):.3g})" if values else "-")
        print(f"| {row} | " + " | ".join(cells) + " |")
    return 0


def main(argv: list[str]) -> int:
    top = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = top.add_subparsers(dest="command", required=True)
    p = commands.add_parser("serve")
    p.add_argument("spec")
    p = commands.add_parser("clients")
    p.add_argument("spec")
    p = commands.add_parser("link")
    p.add_argument("--server", required=True)
    p.add_argument("--address", default="127.0.0.2")
    p.add_argument("--seed", type=int, default=1)
    p.add_argument("--faults", default="")
    p = commands.add_parser("run")
    p.add_argument("--machines", type=Path, required=True)
    p.add_argument("--players", type=int, required=True)
    p.add_argument("--split", help="players on each computer, as 8,8,4")
    p.add_argument("--room", type=int, default=0, help="the server's room size (the players, at least 8)")
    p.add_argument("--line", choices=tuple(LINES), default="lan")
    p.add_argument("--scenario", choices=("random", "walk", "group"), default="random")
    p.add_argument("--seed", type=int, default=1)
    p.add_argument("--seconds", type=int, default=60)
    p.add_argument("--tail", type=int, default=30, help="seconds the clients keep playing after the window")
    p.add_argument("--start-timeout", type=int, default=210, help="seconds to boot, join and ready the room")
    p.add_argument("--stagger", type=float, default=0.3, help="seconds between two clients' starts on a computer")
    p.add_argument("--mode", choices=MODES, help="match on map 40 (default uses CREATE GAME)")
    p.add_argument("--bots", type=int, choices=range(24), default=0, help="game bots in addition to --players")
    p.add_argument("--late", type=int, default=0, help="seconds into the first match for the last client's JOIN")
    p.add_argument("--again", action="store_true", help="score, play again and start a second match")
    p.add_argument("--host-leaves", type=int, default=0, help="end the host this many seconds into the last match")
    p.add_argument("--env", action="append", default=[], metavar="NAME=VALUE")
    p.add_argument("--server-env", action="append", default=[], metavar="NAME=VALUE")
    p.add_argument("--require-extensions", default="0", help="bits every session's datagrams must have (server log)")
    p.add_argument("--tag", default="before")
    p.add_argument("--out", type=Path, default=Path("build/rac3-netmany"))
    p.add_argument("--procs", type=int, default=6)
    p.add_argument("--keep-logs", action="store_true")
    p.add_argument("--draw", type=lambda s: [int(n) for n in s.split(",")], default=[], metavar="N,N",
                   help="these players draw, and save pictures (their computer needs a graphics card)")
    p.add_argument("--view", action="append", default=[], metavar="X,Y,Z,DX,DY,DZ",
                   help="the free camera of the --draw players, in their order; - for the player's own view")
    p.add_argument("--shot-every", type=int, default=5, metavar="SECONDS", help="between two pictures of --draw")
    p = commands.add_parser("analyse")
    p.add_argument("dir", type=Path)
    p = commands.add_parser("table")
    p.add_argument("dirs", nargs="+")
    a = top.parse_args(argv)
    if a.command == "analyse":
        result = analyse(a.dir)
        print(summary(result))
        return 0 if result["ok"] else 1
    if a.command == "run":
        total = a.players + a.bots
        if a.players < 1 or not 2 <= total <= 24 or a.room and not total <= a.room <= 24:
            top.error("need a host and room for 2 to 24 players including bots")
        if a.players == 1 and (a.late or a.host_leaves or a.again):
            top.error("late join, host departure and rematch need another client")
        if a.again and a.mode not in (None, "ctf"):
            top.error("the rematch script needs Capture the Flag")
        if a.start_timeout <= 0:
            top.error("--start-timeout must be positive")
        if a.seconds <= 0 or a.late < 0 or a.host_leaves < 0:
            top.error("match length must be positive and delays non-negative")
        if a.late and not 3 <= a.late < a.seconds:
            top.error("JOIN needs 3 <= --late < --seconds")
        if a.host_leaves and not a.again and not a.late < a.host_leaves < a.seconds:
            top.error("the host must leave after any late JOIN and before --seconds")
    return {"serve": serve, "clients": clients, "link": link, "run": run, "table": table}[a.command](a)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
