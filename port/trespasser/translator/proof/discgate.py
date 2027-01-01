#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""The gate over a whole game: every function hostgen translated, against the disc's own instructions.

    python3 port/trespasser/translator/proof/discgate.py --gen GEN --source DECOMP --work DIR run            every function
    python3 port/trespasser/translator/proof/discgate.py ... run func_0044DE80 [more names]                  these
    python3 port/trespasser/translator/proof/discgate.py ... run --level 5                                   shared C, in level 5
    python3 port/trespasser/translator/proof/discgate.py ... show func_0044DE80                              what a run said of it
    python3 port/trespasser/translator/proof/discgate.py ... report                                          counts, and what differs
    python3 port/trespasser/translator/proof/discgate.py ... check                                           1 when a difference has no
                                                                                               row in the allow list

GEN is hostgen's output for the game (build/games/rac4-ntsc/gen), DECOMP the decompilation with the disc's
programs in baserom/us (its tools/levels.py dump), DIR a folder for the objects and the verdicts.
It runs on x86-64 Linux, headless, and nothing of it is part of the port.

discdiff.py checks a function by compiling a test program for it; here that program (tests/discdiff.cpp, which
says how two sides are compared) is built once and loads each function's C as a shared object. The port's own
runtime/guest.cpp is linked in, so what a level's program moved is found as the port finds it.

A function runs in the program its name says (the main image, or its level), or in another level's copy of it
with --level. Verdicts, a line each in DIR/verdicts.tsv:

    same       every trial agreed
    wrong      a result, a call or memory differs
    nan        the C had a NaN or an infinity where the PS2 has a number
    lane       only the fourth word of vectors whose other three agree: a lane the code leaves unset
    last       only last places of floats, or the sign of a zero, however it is run
    unrun      no trial says anything: the function never returned with random data, or needs hardware
    unbuilt    the case could not be built or loaded (a symbol nobody defines)

Sums are the host's in the first run (tools/interpreter's fp.h, host_adder): the port's floats are the host's on
purpose. A function that differs is run again another way (WAYS below), and its best verdict counts.

The allow list is checks/discgate.tsv beside hostgen.json: name, program, verdict, reason, how it was judged and what
may differ (parts_of's words). A difference in anything else is told, whatever the reason says; so is a row whose
function no longer has that verdict.
"""
from __future__ import annotations

import argparse
import bisect
import hashlib
import json
import multiprocessing
import os
import re
import struct
import subprocess
import sys
from collections import Counter, defaultdict
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor
from pathlib import Path
from typing import NamedTuple

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.proof import discdiff  # noqa: E402
from translator.csource import rac4_view  # noqa: E402
from translator.proof.discdiff import DEFINITION, INTERPRETER, PORT, REPO, narrow, parameters, rows  # noqa: E402
from translator.match.frontbin_copies_rac3 import formed_now  # noqa: E402

MAIN = -1
C_TYPES = {"f": "float", "w": "uint32_t", "q": "uint64_t", "d": "double", "v": "void", "o": "unsigned __int128",
           "x": "uint64_t", "y": "float", "z": "unsigned __int128", "B": "unsigned char", "b": "signed char", "H": "unsigned short", "h": "short"}
WORDS = {"q": 2, "d": 2, "o": 4, "x": 0, "y": 0, "z": 0}
UNREAD = {"f": "y", "o": "z"}
# What tests/discdiff.cpp has in place of the runtime's own.
REPLACED = ("openrac_guest_frame", "openrac_guest_static_site", "openrac_guest_string", "openrac_guest_function",
            "openrac_guest_call_regs", "openrac_guest_reach_first")
# The resident VU0 programs as the game's packet carries them: their address, where the packet has them, bytes.
MICRO = (0xB10, 0x0010F1F0, 148 * 8)
ADDRESSED = (0x09, 0x0F, *range(0x18, 0x40))  # the instructions whose lower half can be an address's: addiu, lui, loads, stores
CONSTANTS = (".lit", "core.lit", "core.rdata", ".vutext")  # sections no code writes
C_FLAGS = ("-std=gnu11", "-O1", "-w", "-fno-strict-aliasing", "-fwrapv", "-fsigned-char", "-ffp-contract=off", "-fPIC",
           "-DOPENRAC_HAS_DISC=1", "-fno-math-errno")


def kind(t: str) -> str:
    """A C type's kind, with 128-bit values and bytes and halfwords told apart."""
    if "*" not in t and "__int128" in t:
        return "o"
    if (small := narrow(t)) != " ":
        return small
    return discdiff.kind(t)


class Place(NamedTuple):
    """A function in a program."""

    overlay: int
    address: int
    size: int


class Program:
    """A program's memory: its segments, the encrypted blocks of the DNAS library as they run."""

    def __init__(self, path: Path, dnas=None):
        from elftools.elf.elffile import ELFFile

        self.segments, self.constants = [], []
        with path.open("rb") as f:
            for s in ELFFile(f).iter_sections():
                if s.name in CONSTANTS and s["sh_size"]:
                    self.constants.append((s["sh_addr"], s["sh_addr"] + s["sh_size"]))
            for s in ELFFile(f).iter_segments():
                if s["p_type"] == "PT_LOAD" and s["p_filesz"]:
                    data = s.data()
                    self.segments.append((s["p_vaddr"], decrypted(s["p_vaddr"], data, dnas) if dnas else data))

    def words(self, address: int, count: int) -> tuple[int, ...]:
        """Words at an address; none where the program has nothing."""
        for base, data in self.segments:
            if base <= address and address + 4 * count <= base + len(data):
                return struct.unpack_from(f"<{count}I", data, address - base)
        return ()

    def write(self, out: Path) -> Path:
        """The segments as records of address, size and bytes."""
        out.write_bytes(b"".join(struct.pack("<II", base, len(data)) + data for base, data in self.segments))
        return out


def decrypted(base: int, data: bytes, tools) -> bytes:
    """A segment with its DNAS blocks decrypted, their flags set and no call to encrypt them after (discdiff.py)."""
    dnas, dnas_blocks = tools
    words = list(struct.unpack_from(f"<{len(data) // 4}I", data))
    program = dnas_blocks.Program(base, tuple(words))
    for b in program.blocks:
        skip, why = dnas_blocks.skipped(program, b)
        if why:
            continue
        words[b.start:b.end] = dnas.decrypt(program.words[b.start:b.end], b.k2, skip)
        words[b.stub + 8] = 1
        driver, after = dnas_blocks.driver_of(program, b), b.end + dnas.AFTER
        for i in range(after, min(after + 12, len(words))):
            if words[i] >> 26 == 3 and (words[i] & 0x3FFFFFF) << 2 == (driver or 0) & 0xFFFFFFC:
                words[i] = 0
                break
    return struct.pack(f"<{len(words)}I", *words) + data[4 * len(words):]


class Game:
    """The game's functions: where they are, what they take, and hostgen's C of each."""

    def __init__(self, args):
        self.gen, self.source, self.work, self.game = args.gen, args.source, args.work, args.game
        self.cfg = json.loads((args.game / "hostgen.json").read_text())
        self.low, self.high = self.cfg["relocate"]
        self.gp = int(self.cfg["asm"]["gp"], 16)
        self.sizes, self.places = {}, defaultdict(dict)
        self.folded: dict[tuple[int, int], dict[int, int]] = {}  # a function of a level: its other programs' copies
        for name, at, size in rows_of(rac4_view.executable(self.source)):
            self.sizes[MAIN, int(at, 16)] = int(size)
        for r in rows_of(rac4_view.catalogue(self.source)):
            copies = {int(level): int(at, 16) for level, at in (place.split(":") for place in r[6].split(","))}
            self.sizes.update({place: int(r[2]) for place in copies.items()})
            if r[1] == "main":
                copies[MAIN] = int(r[0][-8:], 16)
            self.folded.update(dict.fromkeys(copies.items(), copies))
        # Where the port has registered each function, and under which name (functions.c).
        self.tables, overlay = defaultdict(list), MAIN
        for line in (self.gen / "functions.c").read_text().splitlines():
            if m := re.match(r"static const openrac_fn_entry k_(exe|overlay_(\d+))\[", line):
                overlay = int(m[2]) if m[2] else MAIN
            elif m := re.match(r'\s*\{0x([0-9A-Fa-f]+)u, \(openrac_host_fn\)\w+, "(\w+)"\}', line):
                self.tables[overlay].append((int(m[1], 16), m[2]))
                self.places[m[2]].setdefault(overlay, int(m[1], 16))
            elif line.startswith("static const openrac_thunk_entry"):
                break
        self.protos = {m[1]: (m[0], m[2]) for m in
                       re.findall(r"^(\w[\w *]*?)\s*\b(\w+)\(([^)]*)\);", (self.gen / "game_protos.h").read_text(), re.M)}
        libraries = rows(args.game / self.cfg["libraries"])
        self.unread = self.unread_arguments()
        report = json.loads((self.gen / "report.json").read_text())
        # Void functions of the decompilation whose result some caller reads: theirs is what they called last.
        self.result_read = {n for n, r in report["extern_result_mismatch"].items()
                            if r["returns"] == "void" and (r["read_as"] or r["used_by"])}
        # The C library's functions by name, which the C calls the host's of.
        self.of_c_library = {r[1]: int(r[2], 16) for r in rows(self.source / "config/libc.tsv")}
        self.of_c_library |= {r[0]: int(r[1], 16) for r in rows(self.source / "config/library_callees.tsv")}
        self.of_c_library |= {r[1]: int(r[2], 16) for r in rows(self.source / "config/libm.tsv")}
        self.host = {r[0] for r in libraries if len(r) > 3 and r[3] == "host"}
        # libgcc is in one piece; those of its routines the game's C has no name for have no row.
        libgcc = [int(r[0][-8:], 16) for r in libraries if r[1:2] == ["libgcc"]]
        self.compiler = {at for where, at in self.sizes if where == MAIN and min(libgcc) <= at <= max(libgcc)}
        self.programs: dict[int, Program] = {}
        self.entries: set[int] = {at for _, at in self.sizes}
        self.starts: dict[int, list[int]] = {}
        self.dnas = None

    def program(self, overlay: int) -> Program:
        """A program of the disc, by its overlay's number."""
        if overlay not in self.programs:
            dumps = self.source / "baserom/us"
            if self.dnas is None:
                sys.path.append(str(self.source / "tools"))
                import dnas
                import dnas_blocks
                self.dnas = dnas, dnas_blocks
            path = (dumps / "main.elf" if overlay == MAIN else dumps / "frontbin.elf" if overlay == rac4_view.FRONT_END
                    else next((dumps / "levels").glob(f"{overlay:02}_*.elf")))
            self.programs[overlay] = Program(path, self.dnas)
        return self.programs[overlay]

    def words(self, overlay: int, address: int, count: int) -> tuple[int, ...]:
        """Words of memory with a program loaded: its own, else the main image's."""
        found = self.program(overlay).words(address, count)
        return found or (self.program(MAIN).words(address, count) if overlay != MAIN else ())

    def home(self, name: str) -> int:
        """The program a function's name says it is of."""
        m = re.match(r"func_L(\d\d)_", name)
        return int(m[1]) if m else MAIN

    def place(self, name: str, overlay: int) -> Place | None:
        """A function's place in a program."""
        at = self.places[name].get(overlay) if name in self.places else None
        if at is None and overlay == MAIN and (m := re.fullmatch(r"func_([0-9A-F]{8})", name)):
            at = int(m[1], 16)
        size = self.sizes.get((overlay, at)) or self.sizes.get((MAIN, at))
        return Place(overlay, at, size & ~3) if at is not None and size else None

    def containing(self, overlay: int, address: int) -> Place | None:
        """The function an address is in."""
        for where in (overlay, MAIN):
            starts = self.starts.setdefault(where, sorted(at for o, at in self.sizes if o == where))
            i = bisect.bisect_right(starts, address) - 1
            if i >= 0 and address < starts[i] + self.sizes[where, starts[i]]:
                return Place(where, starts[i], self.sizes[where, starts[i]] & ~3)
        return None

    def address_in(self, name: str, overlay: int) -> int | None:
        """Where a function a program calls is."""
        places = self.places.get(name, {})
        if overlay in places:
            return places[overlay]
        if MAIN in places:
            return places[MAIN]
        m = re.fullmatch(r"func_(?:L(\d\d)_)?([0-9A-F]{8})", name)
        if m and (at := self.folded.get((int(m[1] or MAIN), int(m[2], 16)), {}).get(overlay)):
            return at  # the C calls a function's copy by its name in another program
        if m and (m[1] is None or overlay in (MAIN, int(m[1]))):
            return int(m[2], 16)
        return self.of_c_library.get(name.removeprefix("game_")) if name.startswith("game_") else None

    def callees(self, overlay: int) -> dict[int, tuple[str, str]]:
        """What the functions in memory take and return, by address: their kinds and the result's."""
        out: dict[int, tuple[str, str, tuple]] = {}
        for where in dict.fromkeys((overlay, MAIN)):
            for at, name in self.tables[where]:
                if where != overlay and self.low <= at < self.high or name not in self.protos:
                    continue
                rank = (where == overlay, *discdiff.own_name(name))
                if at not in out or rank > out[at][2]:
                    out[at] = (*self.signature(name), rank)
        return {at: (kinds, result) for at, (kinds, result, _) in out.items()}

    def signature(self, name: str) -> tuple[str, str]:
        """A declared function's kinds and its result's. Those hostgen has only to pass a register on, and those past
        the fixed ones, are kinds whose value is not compared."""
        result, params = self.protos.get(name, ("int", ""))
        kinds = "".join(map(kind, parameters(params.replace("...", ""))))
        unread = self.unread.get(name, frozenset())
        return "".join(UNREAD.get(k, "x") if i in unread else k for i, k in enumerate(kinds)), kind(result)

    def unread_arguments(self) -> dict[str, frozenset[int]]:
        """The parameters a function's C has but does not read, or only passes a register on in (hostgen names those
        pass_N): what a caller leaves in their registers makes no difference."""
        out = {}
        for path in self.gen.rglob("*.c"):
            if path.name in ("functions.c", "stubs.c") or "prep" in path.relative_to(self.gen).parts:
                continue
            text = path.read_text(errors="replace")
            for m in re.finditer(r"^[A-Za-z_][\w *]*?\b(\w+)\(([^;{}()]*)\)\s*\{", text, re.M):
                body = text[m.end():text.find("\n}", m.end())]
                names = [re.findall(r"\w+", p)[-1:] for p in m[2].split(",")]
                unread = {i for i, n in enumerate(names) if n and n != ["void"]
                          and (n[0].startswith("pass_") or not re.search(rf"\b{n[0]}\b", body))}
                if unread:
                    out[m[1].removesuffix("__game")] = frozenset(unread)
        return out

    def units(self) -> dict[str, Path]:
        """Each function's file in hostgen's output."""
        found = {}
        for path in sorted(self.gen.rglob("*.c")):
            top = path.relative_to(self.gen).parts
            if top[0] in ("prep", "first") or len(top) == 1 and not path.name.startswith("asm_"):
                continue
            for m in DEFINITION.finditer(path.read_text(errors="replace")):
                if not m["head"].startswith("static"):
                    found[m["name"].removesuffix("__game")] = path
        return found


def rows_of(text: str) -> list[list[str]]:
    """A table's rows, from its text."""
    return [line.split("\t") for line in text.splitlines() if line and not line.startswith("#")]


def shell(command: list) -> str:
    """Run a command; raises RuntimeError with its errors when it fails."""
    r = subprocess.run([str(c) for c in command], capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError((r.stderr + r.stdout)[-1500:])
    return r.stdout


def build_runner(game: Game, jobs: int) -> Path:
    """The test program: discdiff.cpp for loaded cases, the interpreter and the port's runtime."""
    out = game.work / "runner"
    out.mkdir(parents=True, exist_ok=True)
    include = ["-I", PORT / "runtime/include", "-I", PORT, "-I", REPO / "sdk/include", "-I", PORT / "game/common/include"]
    flags = ["-O2", "-w", "-ffp-contract=off", "-fPIC"]
    crash = out / "crash.cpp"
    crash.write_text('#include "common/crash.h"\n#include <cstdlib>\n'
                     "namespace openrac::crash { const char* report(const char*, Kind) { std::abort(); } }\n"
                     '#include "openrac/memory.h"\n'
                     "namespace openrac::runtime {\nalignas(Memory) static char only[sizeof(Memory)];\n"
                     "Memory& Memory::get() { return *reinterpret_cast<Memory*>(only); }\n"
                     "bool Memory::mapped(gaddr at, std::size_t n) const { return at < 0x02000000u && n <= 0x02000000u - at; }\n"
                     "const SoftFault* soft_fault_at(unsigned) { return nullptr; }\n}\n"
                     # The tables of more than ten players (host/mp_wide.c) in a room of ten: the disc's own.
                     "extern \"C\" {\n"
                     "uint32_t rac4_mp_wide_address(uint32_t address, int) { return address; }\n"
                     "uint32_t rac4_mp_wide_rowoff(uint32_t slot, uint32_t row) { return slot + row; }\n"
                     "int rac4_mp_wide_bound(int count) { return count; }\n}\n")
    # Three and four heroes of the campaign (host/coop_store.c, coop_rules.c): the port's own C with the disc's two.
    store = (game.game / "host/coop_store.c").read_text(encoding="utf-8")
    several = "return (n == 3 || n == 4) &&"
    if several not in store:
        raise RuntimeError("host/coop_store.c: its seats() is no longer the one the gate knows")
    coop = out / "coop.c"
    coop.write_text(store.replace(several, "return 0 &&") +
                    '#include "coop_heroes.h"\n'
                    "int rac4_coop_wide(void) { return 0; }\n"
                    "int rac4_coop_heroes(void) { return 2; }\n"
                    "gaddr rac4_coop_hero(int slot) { return hero_at(slot); }\n"
                    "int rac4_coop_up(gaddr hero) { return hero != 0 && GREF(float, hero + HERO_HEALTH) > 0.0f; }\n"
                    "int game_coop_page_hero(int page) { return page != 1; }\n")
    renamed = [f"-D{name}={name}_of_the_runtime" for name in REPLACED]
    here = PORT / "trespasser/tests/support"
    ps2 = ["-I", INTERPRETER, "-I", INTERPRETER / "ps2"]
    work = [(["clang++", "-std=c++20", *flags, *ps2], p) for p in sorted((INTERPRETER / "ps2").glob("*.cpp"))]
    work += [(["clang++", "-std=c++20", *flags, *include, *renamed], p)
             for p in (*(PORT / r for r in (*discdiff.RUNTIME, "runtime/guest.cpp")), crash)]
    work += [(["clang", "-std=gnu11", *flags, *include, "-I", game.game / "host"], p)
             for p in (coop, game.game / "host/coop_rules.c", game.game / "host/vu0_programs.c", PORT / "game/common/lib/vu0_sine.c")]
    work += [(["clang++", "-std=c++20", *flags, "-DDISCDIFF_LINKED", *include, *ps2], here / "discdiff.cpp")]

    def one(numbered) -> Path:
        i, (command, path) = numbered
        target = out / f"{i}.o"
        shell([*command, "-c", path, "-o", target])
        return target

    with ThreadPoolExecutor(jobs) as pool:
        objects = list(pool.map(one, enumerate(work)))
    program = out / "discgate"
    shell(["clang++", "-rdynamic", "-o", program, *objects, "-lm", "-ldl", "-pthread"])
    return program


def numbers_of(game: Game, place: Place) -> tuple[list[int], list[int]]:
    """discdiff.numbers_of: the numbers a function's code compares with, the globals it names."""
    code = game.words(place.overlay, place.address, place.size // 4)
    formed = {a for a in formed_now(code, game.gp).values() if 0x00100000 <= a < 0x01800000}
    small = set()
    for w in code:
        op, rs, low = w >> 26, (w >> 21) & 31, (w & 0xFFFF) - ((w & 0x8000) << 1)
        if op in (0x0A, 0x0B) or op in (0x09, 0x0D, 0x19) and rs == 0 or op == 0x09 and low < 0 and rs != 29:
            small.add(abs(low))

    def of_code(a: int) -> bool:
        first = game.words(place.overlay, a & ~3, 1)
        end = place.address + place.size
        return a in game.entries or place.address <= a < end or bool(first and place.address <= first[0] < end)

    return sorted(small), sorted(a for a in formed if not of_code(a))


def constants_in(text: str) -> set[int]:
    """The addresses a function's C names."""
    return {int(a, 16) for a in re.findall(r"0x([0-9A-Fa-f]{8})u?\b", text)}


def beyond_it(game: Game, place: Place, called: set[int]) -> list[tuple[int, int]]:
    """Of a function translated from its assembly, the other routines its translation has in it: those it jumps into
    or runs on into, and which the C does not call."""
    found, todo = {}, [place]
    while todo:
        p = todo.pop()
        code = game.words(p.overlay, p.address, p.size // 4)
        targets = set()
        for i, w in enumerate(code):
            op, rs, rt, at = w >> 26, (w >> 21) & 31, (w >> 16) & 31, p.address + 4 * i
            if op in (2, 3):
                targets.add((w & 0x3FFFFFF) << 2)
            elif op in (4, 5, 6, 7, 20, 21, 22, 23) or op == 1 and rt & 0xC in (0, 16) or op in (17, 18) and rs == 8:
                targets.add(at + 4 + 4 * ((w & 0xFFFF) - ((w & 0x8000) << 1)))
        ends = [w for w in code[-2:]]
        if len(ends) < 2 or not (ends[0] >> 26 in (2, 4) or ends[0] >> 26 == 0 and ends[0] & 0x3F == 8):
            targets.add(p.address + p.size)
        for t in targets - called:
            if p.address <= t < p.address + p.size or (near := game.containing(p.overlay, t)) is None:
                continue
            if near.address not in found and near.address != place.address and near.address not in called:
                found[near.address] = near
                todo.append(near)
    return [(p.address, p.size) for _, p in sorted(found.items())]


def compilers(game: Game, place: Place, called: set[int], library: set[int]) -> list[tuple[int, int]]:
    """The compiler's routines a function calls, with what those call; those of the C LIBRARY too."""
    found, todo = {}, [(place, game.compiler | library)]
    while todo:
        p, wanted = todo.pop()
        for w in game.words(p.overlay, p.address, p.size // 4):
            at = (w & 0x3FFFFFF) << 2
            if w >> 26 not in (2, 3) or at in found or at in called:
                continue
            if at in wanted if wanted is not None else (MAIN, at) in game.sizes:
                found[at] = Place(MAIN, at, game.sizes[MAIN, at] & ~3)
                todo.append((found[at], None))
    return [(p.address, p.size) for _, p in sorted(found.items()) if p.address != place.address]


def stub(symbol: str, game: Game, at: int) -> tuple[str, str]:
    """A function the C calls: its row of the case's callees and its body."""
    kinds, result = game.signature(symbol)
    params = ", ".join(f"{C_TYPES['w' if k in 'BbHh' else k]} a{i}" for i, k in enumerate(kinds)) or "void"
    body = [f"{C_TYPES[result]} {symbol}({params}) {{ uint32_t x[{sum(WORDS.get(k, 1) for k in kinds) + 1}], back[4] = {{0}};"]
    n = 0
    for i, k in enumerate(kinds):
        if k not in "xyz":
            body.append(f"discdiff_words('{k}', a{i}, x + {n});" if k in "BbHh" else f"memcpy(x + {n}, &a{i}, {4 * WORDS.get(k, 1)});")
        n += WORDS.get(k, 1)
    body.append(f"discdiff_call_words(0x{at:X}u, '{result}', {n}, x, back);")
    if result != "v":
        body.append(f"{C_TYPES[result]} v; memcpy(&v, back, sizeof v); return v;")
    return f'{{0x{at:X}u, "{kinds}", \'{result}\'}}', " ".join(body) + " }"


def jal_of(word: int) -> int | None:
    """The address a jal or a j goes to."""
    return (word & 0x3FFFFFF) << 2 if word >> 26 in (2, 3) else None


def same_code(game: Game, overlay: int, ours: int, theirs: int, depth: int = 3) -> bool:
    """Whether the main image's function at OURS and a level's code at THEIRS are the same but for addresses, and so
    are the functions the two call."""
    if ours == theirs:
        return True
    size = game.sizes.get((MAIN, ours))
    if size is None or depth == 0:
        return False
    for a, b in zip(game.words(MAIN, ours, size // 4), game.words(overlay, theirs, size // 4)):
        if (called := jal_of(a)) is not None and a >> 26 == b >> 26:
            if not (game.folded.get((MAIN, called), {}).get(overlay) == jal_of(b)
                    or same_code(game, overlay, called, jal_of(b), depth - 1)):
                return False
        elif a >> 16 != b >> 16 and a >> 26 != 0x0F or a != b and a >> 26 not in ADDRESSED:
            return False
    return True


def copies_called(game: Game, name: str, place: Place) -> dict[int, int]:
    """Of a function run in a level, the main image's functions its original calls -> where the level's copy calls
    the same code. The catalogue folds small wrappers with others of the same shape, so it does not say."""
    home = game.places.get(name, {}).get(MAIN)
    if place.overlay == MAIN or home is None:
        return {}
    out = {}
    for a, b in zip(game.words(MAIN, home, place.size // 4), game.words(place.overlay, place.address, place.size // 4)):
        ours, theirs = jal_of(a), jal_of(b)
        if ours is not None and theirs is not None and ours not in out and same_code(game, place.overlay, ours, theirs):
            out[ours] = theirs
    return out


def copies_memory(symbol: str, game: Game, at: int) -> str | None:
    """The body of a stub for memcpy, memmove or memset, which does it."""
    kinds, result = game.signature(symbol)
    params = ", ".join(f"{C_TYPES['w' if k in 'BbHh' else k]} a{i}" for i, k in enumerate(kinds))
    does = {game.of_c_library.get("memcpy"): "memmove(openrac_guest_base + a0, openrac_guest_base + a1, a2)",
            game.of_c_library.get("memmove"): "memmove(openrac_guest_base + a0, openrac_guest_base + a1, a2)",
            game.of_c_library.get("memset"): "memset(openrac_guest_base + a0, a1, a2)"}.get(at)
    if does is None or kinds != "www":
        return None
    return (f"extern uint8_t* openrac_guest_base; {C_TYPES[result]} {symbol}({params}) "
            f"{{ if (a2 < 0x100000u) {does}; {'' if result == 'v' else 'return a0; '}}}")


def alone(text: str, name: str) -> str:
    """A unit with one of its functions only; the others it defines are calls out."""
    whole = re.sub(rf"\b{name}__game\b", name, text)
    return DEFINITION.sub(
        lambda m: m[0] if m["name"] == name or m["head"].startswith("static") else m["head"] + ";", whole)


def build_case(game: Game, name: str, unit: Path, place: Place, known: set[str]) -> Path:
    """A function's shared object: its C, a stub for each call out, and what discdiff_linked.h describes."""
    folder = game.work / f"cases_{place.overlay}"
    text = alone(unit.read_text(errors="replace"), name)
    without_result = False
    m = re.search(rf"^(?P<type>[A-Za-z_][\w *]*?)\s*\b{name}\((?P<params>[^)]*)\)\s*\{{", text, re.M)
    if m is None:
        raise RuntimeError("the unit has no definition of it")
    end = text.index("\n}", m.end())
    if discdiff.without_result(game.source, game.gen, unit, name) or original_is_void(game, unit, name):
        without_result = True
    body = text[m.end():end]
    if without_result:
        body = re.sub(r"\breturn 0;", "{ openrac_no_result = 1; return 0; }", body)
        text = "extern int openrac_no_result;\n" + text[:m.end()] + body + text[end:]
    types = parameters(m["params"])
    result = kind(m["type"])
    if without_result and name not in game.result_read:
        result = "v"
    if not re.search(r"\breturn\b", body):
        result = "v"
    kinds = "".join(k if (k := kind(t)) not in "BbHh" else "w" for t in types)
    letters = "".join("p" if "gaddr" in t else "?" for t in types)
    source, out = folder / f"{name}.c", folder / f"{name}.so"
    source.write_text(text)
    shell(["clang", *C_FLAGS, "-I", game.gen, "-I", game.game / "host", "-I", REPO / "sdk/include", "-I",
           PORT / "game/common/include", "-I", PORT / "runtime/include", "-I", PORT, "-include", PORT / "trespasser/tests/support/discdiff_pointers.h", "-c", source, "-o", f"{source}.o"])
    wanted = {line.split()[-1] for line in shell(["nm", "-u", f"{source}.o"]).splitlines() if line.split()} - known
    callees, bodies, called, pointers = [], [], set(), set()
    calls = {(w & 0x3FFFFFF) << 2 for w in game.words(place.overlay, place.address, place.size // 4) if w >> 26 in (2, 3)}
    copies = copies_called(game, name, place)
    for s in sorted(wanted):
        if (at := game.address_in(s, place.overlay)) is not None:
            at = copies.get(at, at)
            if at not in calls and (body := copies_memory(s, game, at)):
                bodies.append(body)  # the original compiler wrote it out
                continue
            called.add(at)
            row, body = stub(s, game, at)
            if game.protos.get(s, ("",))[0].strip() == "gaddr":
                pointers.add(at)
            callees.append(row)
            bodies.append(body)
    library = {at for s, at in game.of_c_library.items() if re.search(rf"\b{s}\(", text)}
    beyond = beyond_it(game, place, called | constants_in(text)) if unit.name.startswith("asm_") else []
    run = [(place.address, place.size), *beyond]
    run += [r for r in compilers(game, place, called, library) if r not in run]
    constants, names = numbers_of(game, place)
    code = game.words(place.overlay, place.address, place.size // 4)
    formed = sorted({a for a in formed_now(code, game.gp).values() if 0x00100000 <= a < 0x01800000})
    loads, n = [], 0
    declared = ["uint32_t" if k == "w" else C_TYPES[k] for k in kinds]
    for i, k in enumerate(kinds):
        loads.append(f"uint32_t w{i}[4] = {{0}}; {declared[i]} v{i}; discdiff_words('{k}', a[{i}], w{i}); "
                     f"memcpy(&v{i}, w{i}, sizeof v{i});")
    call = f"{name}({', '.join(f'v{i}' for i in range(len(kinds)))})"
    back = (f"{call};" if result == "v" else f"uint32_t v = (uint32_t){call}; memcpy(r, &v, 4);" if result in "BbHhw"
            else f"{C_TYPES[result]} v = {call}; memcpy(r, &v, sizeof v);")

    def table(kind_of: str, called_: str, values: list[str]) -> str:
        return f"static const {kind_of} {called_}[] = {{{', '.join(values) or '0'}}};\n"

    descr = folder / f"{name}.case.c"
    descr.write_text(
        '#include "discdiff_linked.h"\n' + "\n".join(bodies)
        + f"\nextern {C_TYPES[result]} {name}({', '.join(declared) or 'void'});\n"
        + f"static void call(const uint32_t* a, uint32_t* r) {{ (void)a; (void)r; {' '.join(loads)} {back} }}\n"
        + "static const uint32_t run[][2] = {" + ", ".join(f"{{0x{a:X}u, {s}u}}" for a, s in run) + "};\n"
        + "static const discdiff_callee callees[] = {" + (", ".join(callees) or "{0, 0, 0}") + "};\n"
        + table("uint32_t", "constants", [f"{v & 0xFFFFFFFF:#x}u" for v in constants])
        + table("uint32_t", "globals", [f"{v:#x}u" for v in names])
        + table("uint32_t", "pointers", [f"{v:#x}u" for v in sorted(pointers)])
        + table("uint32_t", "formed", [f"{v:#x}u" for v in formed])
        + f'const discdiff_case discdiff_this_case = {{"{name}", 0x{place.address:X}u, {place.size}u, "{kinds}", '
          f'"{"".join(map(narrow, types))}", "{letters}", \'{"w" if result in "BbHh" else result}\', run, {len(run)}, 1, '
          f"callees, {len(callees)}, constants, {len(constants)}, globals, {len(names)}, formed, {len(formed)}, "
          f"pointers, {len(pointers)}, call, (void*){name}}};\n")
    shell(["clang", *C_FLAGS, "-I", PORT / "trespasser/tests/support", "-shared", "-fuse-ld=lld", "-Wl,-Bsymbolic", descr,
           f"{source}.o", "-o", out])
    for path in (source, Path(f"{source}.o"), descr):
        path.unlink()
    out.with_suffix(".hash").write_text(hash_of(unit, name))
    return out


def hash_of(unit: Path, name: str) -> str:
    """Which generated C a case and its verdict are of: a hash of the unit's C that belongs to the function."""
    return hashlib.sha1(alone(unit.read_text(errors="replace"), name).encode()).hexdigest()[:12]


_building: tuple[Game, set[str]] | None = None


def begin_building(game: Game, known: set[str]) -> None:
    """What every case of a building process needs."""
    global _building
    _building = game, known


def build(item: tuple[str, Path, Place]) -> Path | Verdict:
    """A case's shared object, or the verdict that says why there is none."""
    name, unit, place = item
    made = _building[0].work / f"cases_{place.overlay}/{name}.so"
    hashed = made.with_suffix(".hash")
    if made.is_file() and hashed.is_file() and hashed.read_text() == hash_of(unit, name):
        return made  # --reuse; without it the folder was emptied
    try:
        return build_case(_building[0], name, unit, place, _building[1])
    except (RuntimeError, KeyError, ValueError) as e:
        return Verdict(name, place.overlay, "unbuilt", c=hash_of(unit, name), said=str(e))


def original_is_void(game: Game, unit: Path, name: str) -> bool:
    """Whether the decompilation's own C of a function is void (hostgen gives some of those a result)."""
    file, spelled = rac4_view.spelled_now(game.source, "src/" + unit.relative_to(game.gen).as_posix(), name)
    return file.is_file() and bool(re.search(rf"^void\s+{spelled}\s*\(", file.read_text(errors="replace"), re.M))


def describe(game: Game, overlay: int, cases: list[Path], out: Path, args, how: str) -> Path:
    """The file the test program reads (tests/discdiff.cpp, load)."""
    lines = [f"level\t{overlay}\t{game.gp:#x}"]
    for level in game.tables:
        path = game.work / f"program_{level}.bin"
        if not path.is_file():
            try:
                game.program(level).write(path)
            except StopIteration:
                continue
        lines.append(f"program\t{level}\t{path}")
    lines.append(f"memory\t{game.work / 'program_-1.bin'}")
    if overlay != MAIN:
        lines.append(f"memory\t{game.work / f'program_{overlay}.bin'}")
    # (With a level over it, the main image's own only where the level's program does not reach.)
    lines += [f"constants\t{a:#x}\t{b:#x}" for where in dict.fromkeys((MAIN, overlay)) for a, b in game.program(where).constants
              if where == overlay or not game.low <= a < game.high]
    text = next((base, len(data)) for base, data in game.program(MAIN).segments if game.low <= base < game.high
                and len(data) > 0x100000)
    lines.append(f"relocate\t{game.low:#x}\t{game.high:#x}\t{text[0]:#x}\t{text[1]:#x}")
    lines.append("micro\t" + "\t".join(map(hex, MICRO)))
    lines += [f"function\t{level}\t{at:#x}\t{name}" for level, table in game.tables.items() for at, name in table]
    lines += [f"callee\t{at:#x}\t{kinds}\t{result}" for at, (kinds, result) in game.callees(overlay).items()]
    lines.append(f"trials\t{args.trials}\t{args.seconds}\t{args.random}\t{int(args.extremes)}\t{int("host" in how)}\t"
                 f"{int("out" in how)}\t{int("lanes" in how)}\t{int(args.above)}")
    lines += [f"case\t{c}" for c in cases]
    out.write_text("\n".join(lines) + "\n")
    return out


class Verdict(NamedTuple):
    """What the trials of a function said."""

    name: str
    program: int
    verdict: str
    same: int = 0
    wrong: int = 0
    nan: int = 0
    last: int = 0
    lane: int = 0
    skipped: int = 0
    ran: int = 0
    whole: int = 0
    adder: str = "host"
    c: str = ""
    said: str = ""


def verdict_of(name: str, overlay: int, text: str, adder: str) -> Verdict:
    """The verdict of a case's output."""
    m = re.search(r"^@case\t(.*)$", text, re.M)
    said = "\n".join(line for line in text.splitlines() if not line.startswith("@"))[:6000]
    if m is None:
        return Verdict(name, overlay, "unbuilt" if "NOT LOADED" in text else "unrun", adder=adder, said=said or "no output")
    f = m[1].split("\t")
    same, wrong, nan, last, skipped, ran, whole = map(int, f[1:8])
    lane = int(f[10])
    what = "wrong" if wrong else "nan" if nan else "lane" if lane else "last" if last else "same" if same else "unrun"
    return Verdict(name, overlay, what, same, wrong, nan, last, lane, skipped, ran, whole, adder, said=
                   said + (f"\nnever run:{f[8]}" if f[8] else "")
                   + f"\ntrials that left $v0, $f0 set, of all: {f[9]}\n")


def run_cases(game: Game, runner: Path, overlay: int, cases: list[Path], args, how: str) -> list[Verdict]:
    """Run the cases of a program, in as many processes as there are jobs."""
    groups = [cases[i::args.jobs] for i in range(min(args.jobs, len(cases)))]
    folder = game.work / "runs"
    folder.mkdir(exist_ok=True)

    def one(numbered) -> list[Verdict]:
        i, group = numbered
        file = describe(game, overlay, group, folder / f"{overlay}_{how}_{i}.txt", args, how)
        said = file.with_suffix(".out")
        with said.open("wb") as f:
            subprocess.run([str(runner), str(file)], stdout=f, stderr=subprocess.DEVNULL)
        parts = re.split(r"^@done\t(.*)\n", said.read_text(errors="replace"), flags=re.M)
        return [verdict_of(Path(path).stem, overlay, text, how) for text, path in zip(parts[::2], parts[1::2])]

    with ThreadPoolExecutor(args.jobs) as pool:
        return [v for group in pool.map(one, enumerate(groups)) for v in group]


HEADER = "# name\tprogram\tverdict\tsame\twrong\tnan\tlast\tlane\tskipped\tinstructions run\tof\thow\thash of the C\n"


def save(game: Game, found: list[Verdict]) -> None:
    """Merge verdicts into DIR/verdicts.tsv, and what the trials said into DIR/said/."""
    path, kept = game.work / "verdicts.tsv", {}
    if path.is_file():
        kept = {(r[0], r[1]): r for r in rows(path)}
    (game.work / "said").mkdir(exist_ok=True)
    for v in found:
        kept[v.name, str(v.program)] = [str(x) for x in v[:-1]]
        (game.work / f"said/{v.name}.{v.program}").write_text(v.said)
    path.write_text(HEADER + "".join("\t".join(r) + "\n" for _, r in sorted(kept.items())))


ORDER = {"same": 0, "last": 1, "lane": 2, "nan": 3, "wrong": 4, "unrun": 5, "unbuilt": 6}
# How the trials go: with the host's adder in the disc's code, which the port has by choice, or the console's; and
# whether a call outside leaves a result in its caller's locals that it gets the address of ("out"). What differs one
# way and not another is no fault of the C. With "lanes", the disc's code runs twice with other vector registers, so
# that a lane it never sets shows as undefined.
WAYS = ("host", "ps2", "host-out", "ps2-out", "host-lanes", "host-out-lanes")


def judged(game: Game, runner: Path, overlay: int, cases: list[Path], args) -> list[Verdict]:
    """The verdicts of cases: the best of the ways to run them, the next one only for those that still differ."""
    found, left = {}, cases
    for how in WAYS:
        for v in run_cases(game, runner, overlay, left, args, how):
            found[v.name] = min((found.get(v.name, v), v), key=lambda x: ORDER[x.verdict])
        left = [c for c in left if c.stem in found and found[c.stem].verdict in ("wrong", "nan", "last", "lane")]
        if not left:
            break
    hashes = {c.stem: c.with_suffix(".hash").read_text() for c in cases}
    return [v._replace(c=hashes[v.name]) for v in found.values()]


def run(game: Game, args) -> int:
    """Build and run the cases, program by program."""
    units = game.units()
    names = args.names or [n for n in units if n not in game.host]
    programs = defaultdict(list)
    for name in names:
        overlay = game.home(name) if args.level is None else args.level
        place = game.place(name, overlay)
        if args.level is not None and args.names == [] and (name not in game.places or overlay not in game.places[name]
                                                          or game.home(name) == overlay):
            continue
        if name not in units or place is None or not game.words(overlay, place.address, place.size // 4):
            print(f"{name}: no C of it, or no code on the disc in program {overlay}")
            continue
        programs[overlay].append((name, units[name], place))
    runner = game.work / "runner/discgate"
    if not args.keep_runner or not runner.is_file():
        runner = build_runner(game, args.jobs)
    known = {line.split()[-1] for line in shell(["nm", "--defined-only", runner]).splitlines()}
    for overlay, wanted in sorted(programs.items()):
        folder = game.work / f"cases_{overlay}"
        folder.mkdir(exist_ok=True)
        for name, *_ in wanted if not args.reuse else ():
            (folder / f"{name}.so").unlink(missing_ok=True)
        game.program(overlay), game.program(MAIN)
        # Processes, not threads: Python's own part of a case is as long as the compiler's.
        with ProcessPoolExecutor(args.jobs, multiprocessing.get_context("fork"), begin_building, (game, known)) as pool:
            built = list(pool.map(build, wanted, chunksize=8))
        cases = [c for c in built if isinstance(c, Path)]
        failed = [c for c in built if isinstance(c, Verdict)]
        save(game, failed)
        if args.reuse and (path := game.work / "verdicts.tsv").is_file():
            done = {(row[0], row[1], row[12]) for row in rows(path) if len(row) > 12 and row[2] not in ("unrun", "unbuilt")}
            cases = [c for c in cases if (c.stem, str(overlay), c.with_suffix(".hash").read_text()) not in done]
        found = []
        for i in range(0, len(cases), 40 * args.jobs):  # saved as it goes on
            found += (some := judged(game, runner, overlay, cases[i:i + 40 * args.jobs], args))
            save(game, some)
        print(f"program {overlay}: " + ", ".join(f"{n} {what}" for what, n in Counter(
            v.verdict for v in found + failed).most_common()), flush=True)
        if args.names:
            for v in found + failed:
                print(f"{v.name}: {v.verdict} ({v.same} same, {v.wrong} wrong, {v.nan} nan, {v.last} last, {v.lane} lane, {v.skipped} skipped, "
                      f"{v.ran}/{v.whole} instructions, {v.adder})\n{v.said}")
    return 0


MILDER = ("lane", "nan", "wrong")


def parts_of(said: str) -> set[str]:
    """What differs in what the trials of a function said: result, result2 (its upper half), ram, scratchpad, vu0,
    calls (one side makes a call the other does not), argN (a call's Nth word), stopped (the C did not end). Of a
    trial that ran twice only the second time counts; last places do not."""
    found: set[str] = set()
    trial: list[str] = []
    for line in (raw.strip() for raw in said.splitlines()):
        if not line.startswith("^ "):
            trial = [] if line.startswith("the next is") else [*trial, line]
            continue
        if not line.startswith("^ last"):
            for text, after in zip(trial, [*trial[1:], ""]):
                if m := re.match(r"result word (\d)", text):
                    found.add("result" if m[1] == "0" else "result2")
                elif m := re.match(r"(RAM|scratchpad|VU0)\b", text):
                    found.add(m[1].lower())
                elif text.startswith("the C stopped"):
                    found.add("stopped")
                elif re.match(r"call \d+, disc:", text):
                    disc, c = (re.search(r": (\w+)\((.*?)\)", x) for x in (text, after))
                    if not disc or not c or disc[1] != c[1]:
                        found.add("calls")
                        continue
                    left, right = disc[2].split(), c[2].split()
                    found |= {f"arg{i}" for i in range(max(len(left), len(right))) if left[i:i + 1] != right[i:i + 1]
                              and not _near(left[i:i + 1], right[i:i + 1])}
        trial = []
    return found


def _near(left: list[str], right: list[str]) -> bool:
    """Whether two words of a call are a float's last places apart, or both addresses of the caller's own frame."""
    if not left or not right:
        return False
    a, b = int(left[0], 16), int(right[0], 16)
    return a >> 31 == b >> 31 and abs(a - b) <= 64 and a > 0x02000000 or all(0x01F00000 <= x < 0x02000000 for x in (a, b))


def allowed(game: Game) -> dict[tuple[str, str], tuple[str, str]]:
    """The allow list: (name, program or * for each) -> verdict and reason; a row without a reason allows nothing."""
    path = game.game / "checks/discgate.tsv"
    return {(r[0], r[1]): (r[2], r[3]) for r in rows(path) if len(r) > 3 and r[3].strip()} if path.is_file() else {}


def rows_by_place(game: Game) -> dict[tuple[str, str], list[str]]:
    """The allow list's rows by name and program."""
    path = game.game / "checks/discgate.tsv"
    return {(r[0], r[1]): r for r in rows(path) if len(r) > 1} if path.is_file() else {}


def seeded(game: Game) -> set[str]:
    """The port's own C whose check has a seed file (hand/checks.tsv): random data says nothing of it, and discdiff.py
    is its gate."""
    path = game.game / "hand/checks.tsv"
    return {r[0] for r in rows(path) if len(r) > 3 and r[3].strip()} if path.is_file() else set()


def report(game: Game, strict: bool) -> int:
    """Counts, covered bytes, and the differences without a row in the allow list."""
    found = rows(game.work / "verdicts.tsv")
    allow = allowed(game)
    counts = Counter(r[2] for r in found)
    ran, whole = (sum(int(r[i]) for r in found if r[2] != "unbuilt") for i in (9, 10))
    print(f"{len(found)} checked: " + ", ".join(f"{n} {what}" for what, n in counts.most_common()))
    print(f"instructions run: {ran} of {whole} ({4 * ran} of {4 * whole} bytes, {100 * ran / max(whole, 1):.1f}%)")
    bad = [r for r in found if r[2] in ("wrong", "nan", "lane")]
    apart = seeded(game)

    def reason(name: str, program: str, verdict: str) -> bool:
        # A row allows what differs by less too: a word that is wrong with one level's data is unset with another's.
        said = [allow[name, p][0] for p in (program, "*") if (name, p) in allow]
        return name in apart or any(MILDER.index(verdict) <= MILDER.index(v) for v in said if v in MILDER)

    may = {k: set(r[5].split()) for k, r in rows_by_place(game).items() if len(r) > 5}
    other = {}
    for r in bad:
        path = game.work / f"said/{r[0]}.{r[1]}"
        may_here = [may[r[0], p] for p in (r[1], "*") if (r[0], p) in may]
        if r[0] not in apart and may_here and path.is_file():
            if more := parts_of(path.read_text(errors="replace")) - set().union(*may_here):
                other[r[0], r[1]] = " ".join(sorted(more))
    new = [r for r in bad if not reason(*r[:3]) or (r[0], r[1]) in other]
    stale = [k for k, (verdict, _) in allow.items()
             if k[1] != "*" and any((r[0], r[1]) == k and r[2] != verdict for r in found)]
    print(f"{len(bad)} differ, {len(new)} of them not in checks/discgate.tsv")
    for r in new if strict else new[:40]:
        print("  " + "\t".join(r) + (f"\tdiffers in {other[r[0], r[1]]} too" if (r[0], r[1]) in other else ""))
    print("".join(f"  stale row: {name} {program}\n" for name, program in stale), end="")
    return 1 if strict and (new or stale) else 0


def main(argv: list[str] | None = None) -> int:
    """The command line."""
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--gen", type=Path, required=True)
    ap.add_argument("--source", type=Path, required=True)
    ap.add_argument("--work", type=Path, required=True)
    ap.add_argument("--game", type=Path, default=PORT / "game/rac4-ntsc")
    ap.add_argument("--jobs", type=int, default=min(12, os.cpu_count() or 1))
    ap.add_argument("--trials", type=int, default=600)
    ap.add_argument("--seconds", type=int, default=5, help="the longest a function's trials go on")
    ap.add_argument("--random", type=int, default=1, help="the seed of the trials' random numbers")
    ap.add_argument("--extremes", action="store_true", help="also floats only the PS2 has (exponent 255), denormals")
    ap.add_argument("--level", type=int, help="run each function in this level's copy instead of its own program")
    ap.add_argument("--keep-runner", action="store_true", help="do not build the test program again")
    ap.add_argument("--reuse", action="store_true", help="keep the cases and verdicts of before where the C is the same")
    ap.add_argument("--above", action="store_true", help="the C's frames, texts and the addresses it is given lie above "
                    "0x80000000, as the port's game stack does (a folder of its own: --work)")
    ap.add_argument("command", choices=("run", "show", "report", "check"))
    ap.add_argument("names", nargs="*")
    args = ap.parse_args(argv)
    args.work.mkdir(parents=True, exist_ok=True)
    for path in ("gen", "source", "work", "game"):
        setattr(args, path, getattr(args, path).resolve())
    game = Game(args)
    if args.command == "run":
        return run(game, args)
    if args.command == "show":
        for name in args.names:
            for path in sorted((args.work / "said").glob(f"{name}.*")):
                print(f"{path.name}:\n{path.read_text()}")
        return 0
    return report(game, args.command == "check")


if __name__ == "__main__":
    sys.exit(main())
