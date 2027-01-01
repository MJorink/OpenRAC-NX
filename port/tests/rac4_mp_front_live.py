#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Deadlocked's online screens against a real OpenRAC server on this computer, without the game.

rac4_mp_front_live.py PROGRAM JAR [--java JAVA] [--only NAME ...] [--log FILE]
Runs the server's jar (hub, game server and API in one process, loopback ports, fresh folders) and
several PROGRAMs (tests/rac4_mp_front_live_test.c), does what players do on the screens and checks
what the screens are given. Two players sign in with keys made here from fixed bytes, which are
nobody's; the first owns the server. Needs Python's cryptography for their signatures."""
from __future__ import annotations

import argparse
import hashlib
import hmac
import json
import os
import re
import shlex
import socket
import ssl
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path
from typing import TYPE_CHECKING

if TYPE_CHECKING:
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

HERE = Path(__file__).resolve()
sys.path.insert(1, str(HERE.parents[1] / "tools/game_checks/rac3"))
from menus import LocalServer  # noqa: E402

# A player: the seeds' byte of the lasting key and of the installation's, the name, and the work of
# the two records (24 zero bits of SHA-256), found once.
PLAYERS = {"Bob": (2, 12, 43363012, 7407148), "Cora": (3, 13, 41200384, 25994036)}
PASSWORD = "secret"
MENUS = {"schema": 3, "name": "Test server", "revision": 1, "text": {"motd": "Conquest night"}, "show": "night",
         "screens": [{"id": "night", "title": "CONQUEST NIGHT", "on": ["online"], "items": [
             {"kind": "text", "label": "Starts at 20:00 UTC"},
             {"kind": "button", "label": "I AM IN", "action": "server:vote"}]}],
         "server": {"notices": {"vote": "Thanks, your vote counts."}}}


def numbers() -> dict[str, int]:
    """The commands and screens of mpui/front/contract.h, by name."""
    text = (HERE.parents[1] / "mpui/front/contract.h").read_text()
    out = {}
    for body in re.findall(r"enum\s*\w*\s*\{(.*?)\}", re.sub(r"/\*.*?\*/", "", text, flags=re.S), re.S):
        value = 0
        for item in filter(None, (x.strip() for x in body.split(","))):
            name, _, given = item.partition("=")
            value = eval(given, {}, out) if given else value  # noqa: S307: the header's own sums
            out[name.strip().removeprefix("OPENRAC_FRONT_")] = value
            value += 1
    return out


N = numbers()


class Key:
    """A player's keys and the records that name them."""

    def __init__(self, name: str):
        # Guest-only loopback tests use the console without a signing library.
        from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

        root, device, start, claim = PLAYERS[name]
        self.root, self.device = (Ed25519PrivateKey.from_private_bytes(bytes([b]) * 32) for b in (root, device))
        self.root_id, self.device_id = (k.public_key().public_bytes_raw().hex() for k in (self.root, self.device))
        self.start = self.record(self.root, f"1:start:{self.root_id}:{self.device_id}:{start}")
        self.claim = self.record(self.device, f"2:claim:{self.device_id}:{name.encode().hex()}:{claim}")

    def record(self, by: Ed25519PrivateKey, body: str) -> str:
        text = f"openrac-id-v1:{self.root_id}:{body}"
        assert hashlib.sha256(text.encode()).digest()[:3] == b"\0\0\0"
        return f"{text}:{by.sign(text.encode()).hex()}"

    def proof(self, challenge: str, install: bytes) -> str:
        scoped = hmac.new(install, challenge.split(":")[2].encode(), hashlib.sha256).hexdigest()
        head = f"{self.root_id}:{self.device_id}:{scoped}:0"
        text = f"openrac-login-v1:{challenge}:{head}:{hashlib.sha256(self.start.encode()).hexdigest()}"
        return f"{head}:{self.device.sign(text.encode()).hex()}:{self.start}"


def register(port: int, key: Key) -> None:
    """Gives the hub a player's records, as the launcher does."""
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    context.check_hostname, context.verify_mode = False, ssl.CERT_NONE

    def text(value: str) -> bytes:
        return struct.pack(">h", len(value) or -1) + value.encode()

    for request in ("apply:" + key.start, "apply:" + key.claim):
        with context.wrap_socket(socket.create_connection(("127.0.0.1", port), 10)) as s:
            def send(body: bytes) -> None:
                s.sendall(struct.pack(">i", len(body)) + body)

            def take(size: int) -> bytes:
                data = b""
                while len(data) < size:
                    data += s.recv(size - len(data)) or sys.exit("the hub closed the connection")
                return data

            send(b"\0" + text("launcher") + text("Launcher") + b"\x08")
            send(b"\x0d\x08" + text(request) + text(""))
            while (body := take(struct.unpack(">i", take(4))[0]))[:2] != b"\x0d\x09":
                assert body[0] != 4, f"the hub refused {request[:40]}: {body!r}"
            assert body[4:7] == b"ok:", body


class Console:
    """One PROGRAM."""

    def __init__(self, program: Path, home: Path, name: str, address: str, number: int):
        self.name = name
        home.mkdir()
        env = {**os.environ, "OPENRAC_LIVE_HOME": str(home), "OPENRAC_SERVER": address}
        if name in PLAYERS:
            install = hashlib.sha256(name.encode()).hexdigest()[:32]
            env["OPENRAC_LIVE_SIGN"] = f"{shlex.quote(sys.executable)} {shlex.quote(str(HERE))} sign {name} {install}"
        else:
            env["OPENRAC_LIVE_GUEST"] = f"{number:064x}"
        self.errors = (home / "errors.log").open("w")
        self.run = subprocess.Popen([program, name], env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                    stderr=self.errors, text=True, bufsize=1)
        # The driver reads the pipe as bytes on Windows too.
        self.run.stdin.reconfigure(newline="\n")
        self.said = home / "errors.log"

    def tell(self, line: str) -> None:
        self.run.stdin.write(line + "\n")

    def do(self, kind: str, number: int = 0, value: int = 0, key: str | int = 0, name: str = "-", text: str = "") -> None:
        self.tell(f"do {N['DO_' + kind]} {number} {value} {key} {name} {text}")

    def show(self) -> dict:
        self.tell("show")
        while True:
            line = self.run.stdout.readline()
            if not line:
                raise RuntimeError(f"{self.name} ended: {self.said.read_text()[-3000:]}")
            if line.startswith('{"notice_title"'):
                return json.loads(line, strict=False)

    def until(self, what: str, test, seconds: float = 15, turn=None) -> dict:
        """Waits until the screens show it."""
        end = time.monotonic() + seconds
        while True:
            state = self.show()
            if test(state):
                return state
            if time.monotonic() > end:
                short = {k: v for k, v in state.items() if v not in ("", [], 0)}
                raise AssertionError(f"{self.name}: no {what} in {seconds:g} s: {json.dumps(short)[:3500]}")
            if turn:
                turn(state)
            time.sleep(0.1)

    def person(self, name: str) -> dict:
        state = self.until(name, lambda s: any(p["name"].endswith(name) for p in s["people"]))
        return next(p for p in state["people"] if p["name"].endswith(name))

    def close(self) -> None:
        self.run.stdin.close()
        try:
            self.run.wait(10)
        except subprocess.TimeoutExpired:
            self.run.kill()
            self.run.wait()
        self.errors.close()
        text = self.said.read_text()
        assert self.run.returncode == 0 and "ERROR: AddressSanitizer" not in text and "runtime error" not in text, text[-3000:]


class Stage:
    """A server and the consoles on it."""

    def __init__(self, a: argparse.Namespace, folder: Path, **settings: str):
        self.a, self.folder, self.consoles = a, folder, []
        ui = folder / "menus"
        ui.mkdir()
        (ui / "rac4.json").write_text(json.dumps(MENUS))
        self.keys = {name: Key(name) for name in PLAYERS}
        # No part of the server may look for another computer.
        os.environ.update({"HUB_ADDRESS": "127.0.0.1:1", "REGION_HOST": "127.0.0.1", "SERVER_NAME": "Test server",
                           "SERVER_DESCRIPTION": "For tests", "SERVER_OWNER_KEY": self.keys["Bob"].root_id,
                           "FAMILY_PARTY_SIZES": "rac3-60-1:24,rac4-60-1:24", "SERVER_PASSWORD": "",
                           "HOST_ELECTION_FAMILIES": "rac3-60-1,rac4-60-1", "REGION_REPORT_SECONDS": "1",
                           "MODERATION_DIR": str(folder / "moderation"), "SERVER_LOCKED": "false",
                           "MAX_CONNECTIONS_PER_ADDRESS": "200", **settings})
        self.server = LocalServer(a.jar, a.java, folder / "server", ui=ui)

    def __enter__(self) -> "Stage":
        self.server.start()
        for key in self.keys.values():
            register(self.server.port + 7, key)
        return self

    def __exit__(self, kind, value, trace) -> None:
        try:
            for console in self.consoles:
                if kind is None:
                    console.close()
                else:
                    console.run.kill()
                    console.run.wait()
        finally:
            self.server.stop()
            if self.a.log:
                text = (self.folder / "server/server.log").read_text()
                self.a.log.write_text("\n".join(x for x in text.splitlines() if "VERBOSE" not in x))

    def console(self, name: str, hub: bool = True) -> Console:
        address = f"127.0.0.1:{self.server.port + (7 if hub else 0)}"
        number = len(self.consoles) + 1
        self.consoles.append(Console(self.a.program.resolve(), self.folder / f"home{number}", name, address, number))
        return self.consoles[-1]

    def online(self, name: str, hub: bool = True) -> Console:
        """A console in the lobby, with the server's rules accepted."""
        console = self.console(name, hub)
        console.tell("online")
        in_lobby(console)
        return console


def accept(console: Console):
    """Takes the server's rules when they are shown."""
    taken = set()

    def turn(state: dict) -> None:
        if state["rules_id"] and state["rules_state"] == N["RULES_READY"] and state["rules_id"] not in taken:
            taken.add(state["rules_id"])
            console.do("ANSWER_RULES", state["rules_id"], 1)

    return turn


def in_lobby(console: Console) -> dict:
    return console.until("lobby", lambda s: s["phase"] == 6 and s["locked"] == 0 and s["rooms"], 25, accept(console))


def make_room(host: Console) -> str:
    host.do("CREATE_GAME")
    return host.until("room", lambda s: s["room"] and s["people"])["room"]


def join(console: Console, text: str = "", index: int = 0) -> None:
    state = console.until("open game", lambda s: len(s["games"]) > index)
    console.do("JOIN_GAME", key=state["games"][index]["key"], text=text)
    console.until("room", lambda s: s["room"])


def ready(consoles: list[Console]) -> None:
    for console in consoles:
        console.until("everybody", lambda s: len(s["people"]) >= len(consoles))


# ---- What the players do ----

def hub(a: argparse.Namespace, folder: Path) -> None:
    """The hub's list and sign-in, everybody's ping, the server's words and pages."""
    with Stage(a, folder) as stage:
        bob = stage.online("Bob")
        ann = stage.online("Ann")
        bob.do("OPENED", N["SERVERS"])
        state = bob.until("hub sign-in", lambda s: s["hub_account"] > 0 and s["account"] == s["hub_account"])
        print(f"  signed in at the hub and the server as account {state['account']}")
        assert ann.show()["account"] == 0 and ann.show()["hub_account"] == 0
        state = bob.until("listed server with its ping and two players",
                          lambda s: any(v["flags"] & N["SERVER_OFFICIAL"] and v["ping"] >= 0 and v["players"] == 2
                                        for v in s["servers"]))
        print("  servers:", [(v["name"], v["players"], v["capacity"], v["ping"], v["about"]) for v in state["servers"]])
        assert len(state["servers"]) == 1
        make_room(bob)
        join(ann)
        bob.until("Ann's ping", lambda s: any(p["name"] == "Guest Ann" and p["ping"] >= 0 for p in s["people"]))
        assert bob.show()["described"], "no pages came"
        assert "Conquest night" in bob.show()["motd"], bob.show()["motd"]
        bob.do("SERVER", value=0, name="vote")
        bob.until("the server's answer", lambda s: "your vote counts" in s["notice"])


def direct(a: argparse.Namespace, folder: Path) -> None:
    """The address is a game server's, not a hub's."""
    with Stage(a, folder) as stage:
        ann = stage.online("Ann", hub=False)
        assert ann.show()["hub"] == 4, ann.show()["hub"]
        assert len(ann.show()["servers"]) == 1


def locked(a: argparse.Namespace, folder: Path) -> None:
    """A server with a password: a wrong one, the right one."""
    with Stage(a, folder, SERVER_PASSWORD=PASSWORD, SERVER_LOCKED="true") as stage:
        ann = stage.console("Ann")
        ann.tell("online")
        state = ann.until("question", lambda s: s["notice_kind"] == N["NOTICE_PASSWORD"], 25, accept(ann))
        ann.do("CREATE_GAME")
        time.sleep(0.5)
        assert not ann.show()["room"], "a room behind the password"
        ann.do("ANSWER_NOTICE", state["notice_id"], 1, text="wrong")
        state = ann.until("second question", lambda s: s["notice_id"] > state["notice_id"]
                          and s["notice_kind"] == N["NOTICE_PASSWORD"])
        print("  after a wrong one:", state["notice"])
        ann.do("ANSWER_NOTICE", state["notice_id"], 1, text=PASSWORD)
        in_lobby(ann)
        make_room(ann)


def chat(a: argparse.Namespace, folder: Path) -> None:
    """Chat rooms and private messages."""
    with Stage(a, folder) as stage:
        ann, joe = stage.online("Ann"), stage.online("Joe")
        ann.tell("say hello room")
        joe.until("line", lambda s: any(x["text"] == "hello room" and x["name"] == "Guest Ann" for x in s["lines"]))
        rooms = joe.show()["rooms"]
        joe.do("ROOM", rooms[1]["id"])
        joe.until("other chat room", lambda s: s["rooms"][1]["here"])
        ann.until("Joe gone", lambda s: not any(p["name"] == "Guest Joe" for p in s["people"]))
        ann.tell("say only here")
        key = next(p["key"] for p in stage_people(ann, joe, rooms) if p["name"] == "Guest Joe")
        ann.do("WHISPER", key=key, text="psst")
        state = joe.until("private message", lambda s: any(x["text"] == "psst" and x["kind"] == N["LINE_WHISPER"]
                                                           for x in s["lines"]))
        assert not any(x["text"] == "only here" for x in state["lines"])
        ann.until("own copy", lambda s: any(x["text"] == "psst" and x["kind"] == N["LINE_WHISPER_SENT"]
                                            for x in s["lines"]))
        print(f"  {len(rooms)} rooms: {', '.join(r['name'] for r in rooms[:4])}, ...")


def stage_people(ann: Console, joe: Console, rooms: list[dict]) -> list[dict]:
    """Ann follows Joe into his chat room, so that she can choose him, and both go on there."""
    ann.do("ROOM", rooms[1]["id"])
    return ann.until("Joe", lambda s: any(p["name"] == "Guest Joe" for p in s["people"]))["people"]


def rooms(a: argparse.Namespace, folder: Path) -> None:
    """A game with a password, a second player on one console, an invitation, teams and skins."""
    with Stage(a, folder) as stage:
        bob, ann = stage.online("Bob"), stage.online("Ann")
        make_room(bob)
        person = bob.show()["people"][0]
        bob.do("TEAM", 0, 1)
        bob.do("SKIN", 0, 4)
        bob.until("new team and skin", lambda s: s["people"][0]["team"] == 1 and s["people"][0]["skin"] == 4)
        ann.tell("seats")
        join(ann)
        state = ann.until("both seats", lambda s: len(s["people"]) == 3)
        own = [p for p in state["people"] if p["session"] == state["session"]]
        assert len(own) == 2 and own[1]["flags"] & N["SECOND_SEAT"], own
        ann.do("TEAM", 1, 0)
        ann.do("SKIN", 1, 7)
        state = ann.until("second player's team and skin",
                          lambda s: s["people"][2]["team"] == 0 and s["people"][2]["skin"] == 7)
        assert state["people"][1]["skin"] != 7
        ann.do("READY")
        ann.until("both ready", lambda s: all(p["flags"] & N["READY"] for p in s["people"][1:]))
        joe = stage.online("Cora")
        bob.do("OPENED", N["FRIENDS"])
        time.sleep(1)
        bob.tell(f"invite {joe.show()['session']}")
        state = joe.until("invitation", lambda s: s["invitation_id"])
        print(f"  invited by {state['invited_by']}: {state['invitation']}")
        joe.do("ANSWER_INVITE", state["invitation_id"], 1)
        joe.until("room", lambda s: s["room"])
        bob.until("three consoles", lambda s: len(s["people"]) == 3)
        assert person["slot"] == 0


def coop(a: argparse.Namespace, folder: Path) -> None:
    """The campaign with others: hosting, the list, joining, the start, a late guest, a lost link, the end."""
    difficulty, access = 0, 2

    def there(count: int):
        return lambda s: s["coop"]["room"] and len(s["people"]) == count

    def plays(seats: int, begins: int = 1):
        return lambda s: s["coop"]["playing"] and s["coop"]["begins"] == begins and s["coop"]["seats"] == seats

    with Stage(a, folder) as stage:
        bob, ann, joe, cora = (stage.online(x) for x in ("Bob", "Ann", "Joe", "Cora"))
        for console in (bob, ann, joe, cora):
            console.tell(f"screen {N['COOP']}")
            assert console.show()["coop"]["offered"], "the server has no campaigns"
        cora.until("all four online", lambda s: s["online"] == 4 and s["open"] == 0, 5)
        # Friends only: the friend sees it as one to join, another finds the reason.
        bob.tell(f"friend {stage.keys['Cora'].root_id}")
        bob.do("COOP_HOST")
        code = bob.until("room", there(1))["room"]
        print("  room", code, bob.show()["coop"]["access"])
        games = cora.until("the friend's game", lambda s: s["coop"]["games"])["coop"]["games"]
        assert games[0]["reason"] == "" and games[0]["planet"] == 1, games
        ann.do("COOP_JOIN", text=code)
        said = ann.until("refusal", lambda s: s["notice_kind"] == N["NOTICE_ERROR"] and s["notice"])["notice"]
        print("  a stranger with the code is told:", said)
        ann.do("ANSWER_NOTICE", ann.show()["notice_id"], 1)
        cora.do("COOP_JOIN", key=games[0]["key"])
        cora.until("room", there(2))
        cora.do("LEAVE_GAME")
        bob.until("Cora gone", there(1))
        bob.do("LEAVE_GAME")
        bob.until("the menu", lambda s: not s["coop"]["room"])

        # Everybody: the list, the staging and what the host changes there.
        for _ in range(2):
            bob.do("COOP_STEP", access, 1)
        bob.do("COOP_HOST")
        bob.until("room", there(1))
        games = ann.until("open game", lambda s: s["coop"]["games"] and s["coop"]["games"][0]["host"] == "Bob")["coop"]["games"]
        assert ann.show()["open"] == 1, "the line over the list does not count its game"
        ann.do("COOP_JOIN", key=games[0]["key"])
        ann.until("room", there(2))
        state = bob.until("Ann", there(2))
        assert state["coop"]["host"] and not state["coop"]["can_start"] and state["coop"]["options"] == 1, state["coop"]
        ann.do("READY")
        bob.until("Ann ready", lambda s: s["coop"]["can_start"])
        bob.do("COOP_STEP", difficulty, 1)
        state = ann.until("new difficulty", lambda s: s["coop"]["difficulty"] == 2)
        assert state["coop"]["ready"] == 1 and not bob.show()["coop"]["can_start"]
        ann.do("READY")
        bob.until("Ann ready again", lambda s: s["coop"]["can_start"])
        ann.tell("say ready when you are")
        bob.until("chat", lambda s: any(x["text"] == "ready when you are" for x in s["lines"]))
        bob.do("START")
        ann.until("count", lambda s: s["coop"]["countdown"] > 0)
        for console in (bob, ann):
            console.until("the game", plays(3), 20)
        for console, other in ((bob, 1), (ann, 0)):
            console.until("the other's pads and memory", lambda s, n=other: s["coop"]["heard"][n] > 60
                          and s["coop"]["states"] == 1 << n and s["coop"]["here"] == 3)
        print("  Bob and Ann play:", ann.show()["coop"]["heard"], "pads heard by Ann")

        # Joe comes into the running game, from the list.
        games = joe.until("the running game", lambda s: s["coop"]["games"]
                          and s["coop"]["games"][0]["flags"] & N["GAME_STARTED"])
        game = games["coop"]["games"][0]
        assert game["players"] == 2 and not game["reason"], game
        joe.do("COOP_JOIN", key=game["key"])
        joe.until("the game", plays(7), 20)
        for console in (bob, ann):
            console.until("Joe's pads", lambda s: s["coop"]["heard"][2] > 30 and s["coop"]["here"] == 7)

        # Ann's link breaks: her seat waits for her, and her game goes on in it.
        ann.tell("break")
        bob.until("Ann away", lambda s: s["coop"]["here"] == 5 and s["coop"]["seated"] == 7, 20)
        ann.until("her seat again", lambda s: s["coop"]["here"] == 7 and s["coop"]["playing"], 30)
        before = bob.show()["coop"]["heard"][1]
        bob.until("Ann's pads again", lambda s: s["coop"]["heard"][1] > before + 30)
        assert ann.show()["coop"]["begins"] == 1

        # The host leaves: somebody else hosts, the others play on. Their end leads into the room.
        bob.tell("campaign 1")
        bob.until("the menu", lambda s: not s["coop"]["room"] and not s["coop"]["playing"])
        state = ann.until("Bob gone", lambda s: s["coop"]["seated"] == 6 and s["coop"]["here"] == 6)
        assert state["coop"]["playing"]
        for console in (ann, joe):
            console.tell("campaign 3")
        state = ann.until("room", there(2))
        joe.until("room", there(2))
        hosts = [c for c in (ann, joe) if c.show()["coop"]["host"]]
        assert len(hosts) == 1, "one host"
        guest = joe if hosts[0] is ann else ann
        guest.do("READY")
        hosts[0].until("ready", lambda s: s["coop"]["can_start"])
        hosts[0].do("START")
        for console, begins in ((ann, 2), (joe, 2)):
            console.until("a second game", plays(6, begins), 20)
        print("  a late guest, a lost link, a new host and a second game")


def full(a: argparse.Namespace, folder: Path) -> None:
    """A room of 24 consoles: the server's seats, the staging room, the start."""
    with Stage(a, folder) as stage:
        host = stage.online("P1")
        make_room(host)
        others = [stage.online(f"P{n}", hub=False) for n in range(2, 25)]
        assert host.show()["games"] == [] and others[0].until("open game", lambda s: s["games"])["games"][0]["most"] == 24
        for console in others:
            join(console)
        for console in (host, others[-1]):
            state = console.until("everybody", lambda s: len(s["people"]) == 24, 30)
            assert sorted(p["slot"] for p in state["people"]) == list(range(24))
            assert len({p["name"] for p in state["people"]}) == 24
        late = stage.online("Late", hub=False)
        state = late.until("full game", lambda s: s["games"] and s["games"][0]["players"] == 24)
        assert state["games"][0]["flags"] & N["GAME_FULL"], state["games"]
        host.do("START")
        others[-1].until("start", lambda s: s["stage"] == N["STAGE_LOADING"])
        time.sleep(a.match)
        host.tell("end 0 0 " + " ".join(str(n) for n in range(1, 25)))
        host.until("signed result", lambda s: s["receipts"] == 1)
        print("  24 in the room, started and ended with a signed result")


def staff(a: argparse.Namespace, folder: Path) -> None:
    """A report, and every act of the staff."""
    with Stage(a, folder) as stage:
        bob, joe, ann = stage.online("Bob"), stage.online("Joe"), stage.online("Ann")
        ready([bob, joe, ann])
        joe.tell("say something bad")
        ann.until("line", lambda s: any(x["text"] == "something bad" for x in s["lines"]))
        assert ann.show()["reasons"], "no reasons for a report"
        ann.do("REPORT", 1, 0, ann.person("Joe")["key"], text="He said it twice")
        ann.until("thanks", lambda s: "admins" in s["notice"])
        print("  reported:", ann.show()["notice"])

        def ask(what: int):
            last = [0.0]

            def turn(_state: dict) -> None:
                if time.monotonic() - last[0] > 1:
                    last[0] = time.monotonic()
                    bob.tell(f"staff {what}")
            return turn

        state = bob.until("report", lambda s: s["reports"], 15, ask(1))
        print("  the owner reads:", state["reports"][0])
        bob.tell(f"review {state['reports'][0]['id']}")
        person = bob.person("Joe")
        want = sum(N["POWER_" + x] for x in ("KICK", "MUTE_CHAT", "MUTE_VOICE", "BAN"))
        assert person["powers"] & want == want, person
        time.sleep(1)
        bob.do("ADMIN", N["POWER_MUTE_CHAT"], 60, person["key"], text="Harassment")
        state = joe.until("told of the mute", lambda s: s["sanctions"])
        print("  muted:", state["notice"].replace("\n", " / "))
        joe.do("ANSWER_NOTICE", state["notice_id"], 1)
        joe.tell("say still talking")
        time.sleep(1)
        assert not any(x["text"] == "still talking" for x in ann.show()["lines"])
        state = bob.until("sanction in the list", lambda s: s["bans"], 15, ask(3))
        bob.tell(f"lift {state['bans'][0]['id']}")
        time.sleep(1.5)
        joe.tell("say talking again")
        ann.until("line", lambda s: any(x["text"] == "talking again" for x in s["lines"]))
        bob.do("ADMIN", N["POWER_MUTE_VOICE"], 60, bob.person("Joe")["key"], text="Harassment")
        time.sleep(1)
        bob.tell("broadcast Restart in five minutes")
        ann.do("ANSWER_NOTICE", ann.show()["notice_id"], 1)
        state = ann.until("broadcast", lambda s: "Restart in five" in s["notice"])
        ann.do("ANSWER_NOTICE", state["notice_id"], 1)

        # In a room: another team, then out of it.
        make_room(bob)
        join(ann)
        join(joe)
        before = joe.show()["me"]["team"]
        time.sleep(1)
        bob.do("ADMIN", N["POWER_TEAM"], 0, bob.person("Joe")["key"], text="Teams")
        joe.until("other team", lambda s: s["me"]["team"] != before)
        bob.do("ADMIN", N["POWER_KICK"], 0, bob.person("Ann")["key"], text="Cheating")
        state = ann.until("out", lambda s: not s["room"])
        print("  kicked:", state["notice"].replace("\n", " / ") or "without a word")
        bob.do("ADMIN", N["POWER_BAN"], 60, bob.person("Joe")["key"], text="Cheating")
        state = joe.until("banned", lambda s: "banned" in s["notice"])
        print("  banned:", state["notice"].replace("\n", " / "))


def ladder(a: argparse.Namespace, folder: Path) -> None:
    """Two ranked players' match, its signed result, and their statistics and ranking."""
    with Stage(a, folder) as stage:
        bob, cora = stage.online("Bob"), stage.online("Cora")
        for console in (bob, cora):
            console.until("account", lambda s: s["account"] > 0 and s["hub_account"] > 0)
        make_room(bob)
        join(cora)
        ready([bob, cora])
        time.sleep(1)
        bob.do("START")
        cora.until("start", lambda s: s["stage"] == N["STAGE_LOADING"])
        time.sleep(a.match)
        bob.tell("end 0 0 6 2")
        for console in (bob, cora):
            console.until("signed result", lambda s: s["receipts"] == 1)
        for console in (bob, cora):
            console.do("OPENED", N["STATS"])
        state = bob.until("statistics", lambda s: s["facts"] and s["ranks"], 30,
                          lambda s: bob.do("REFRESH", N["STATS"]) if int(time.monotonic() * 10) % 20 == 0 else None)
        print("  facts:", [(f["label"], f["value"]) for f in state["facts"]][:12])
        print("  ranks:", state["ranks"], "of", [b["name"] for b in state["boards"]])
        assert any(r["name"].startswith("Bob") for r in state["ranks"])


TESTS = {f.__name__: f for f in (hub, direct, locked, chat, rooms, coop, full, staff, ladder)}


def main() -> int:
    if len(sys.argv) == 6 and sys.argv[1] == "sign":
        print(Key(sys.argv[2]).proof(sys.argv[5], sys.argv[3].encode()), end="")
        return 0
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("program", type=Path)
    p.add_argument("jar", type=Path)
    p.add_argument("--java", default="java")
    p.add_argument("--only", nargs="+", choices=TESTS, default=list(TESTS))
    p.add_argument("--log", type=Path, help="where the last server's log goes")
    p.add_argument("--match", type=float, default=25, help="how long the ranked match lasts, in seconds")
    a = p.parse_args()
    bad = 0
    for name in a.only:
        with tempfile.TemporaryDirectory() as folder:
            try:
                print(f"{name}: {(TESTS[name].__doc__ or '').strip()}", flush=True)
                TESTS[name](a, Path(folder))
                print(f"{name}: ok", flush=True)
            except (AssertionError, RuntimeError) as error:
                bad += 1
                print(f"{name}: FAILED: {error}", flush=True)
    return bad != 0


if __name__ == "__main__":
    sys.exit(main())
