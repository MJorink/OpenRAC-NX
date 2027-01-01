#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Arguments a function leaves in their registers for a call through a pointer, which its C drops.

    python3 port/trespasser/translator/checks/left_args.py <decomp> [--version us|pal] [--game port/game/<id>/hostgen.json]
        [--apply] [--tsv FILE]

dropped_args.py's blind spot. It lists the definitions whose code reads a register they do not name; a
register a function only leaves alone for a call through a pointer (jalr, or a jr that ends it) is read by
nobody hostgen can see. Deadlocked's func_0050C2B0(element, opacity) draws a widget with
`element->class->draw(element, opacity)`: its callers also pass the page's rectangle in $a1, which stays there
for the class's draw. The bytes match without it, and on the host every frame of the menus was drawn with a
rectangle of zeros, in the window's corner. Up Your Arsenal's C names it (gui_element_draw_if_visible).

A function is listed when both hold:
- some caller's declaration or call passes more integer or more float arguments than the definition names, and
- the disc's code reaches a call through a pointer, on some path from the function's start, with that
  register never written and no call made before (a call may write every argument register).
What the register holds there is then the caller's argument, so handing it on is what the console did,
whether or not the callee reads it. The cure is dropped_args.py's: "params_from_declarations" with
"extra_params" in hostgen.json (--apply), or the parameters named in the decompilation's C.

Reads the decompilation's src/ and its baserom/<version>/ programs; nothing of the disc is written.
"""
from __future__ import annotations

import argparse
import json
import re
import struct
import sys
from collections import defaultdict
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.checks import dropped_args  # noqa: E402
from translator.disc.retail import Part, elf_parts  # noqa: E402

# The argument registers in order: $a0-$a3, $t0-$t3 and $f12-$f19.
INTS = tuple(range(4, 12))
FLOATS = tuple(range(12, 20))
HEAD = re.compile(r"(?m)^[ \t]*(?:extern\s+|static\s+)?[A-Za-z_][\w \t\*]*?\b(func_\w+)\s*"
                  r"\(((?:[^();{}]|\((?:[^()]|\([^()]*\))*\))*)\)\s*(;|\{)")
CALL = re.compile(r"\b(func_\w+)\s*\(")


def split(text: str) -> list[str]:
    """A parameter or argument list's parts."""
    out, depth, start = [], 0, 0
    for i, c in enumerate(text):
        depth += (c in "([{") - (c in ")]}")
        if c == "," and depth == 0:
            out.append(text[start:i].strip())
            start = i + 1
    out.append(text[start:].strip())
    return out


def counts(params: str) -> tuple[int, int] | None:
    """(integer, float) parameters of a list; None for `()` and `...`, which say nothing."""
    text = params.strip()
    if text == "void":
        return 0, 0
    if not text or "..." in text:
        return None
    floats = sum(1 for p in split(text) if "*" not in p and re.match(r"(?:const\s+)?(?:f32|float)\b", p))
    return len(split(text)) - floats, floats


def argument_count(text: str, start: int) -> int | None:
    """How many arguments the call whose list starts at START (after its parenthesis) passes."""
    depth = 1
    for i in range(start, min(len(text), start + 4000)):
        depth += (text[i] == "(") - (text[i] == ")")
        if depth == 0:
            inner = text[start:i].strip()
            return len(split(inner)) if inner else 0
    return None


def level_names(decomp: Path, version: str):
    """NAMED(path, name): the function a bare name in a level's file means (hostgen.json "level_short_names"):
    func_0072A150 in level 0's files is func_L00_0072A150, where the executable has no function at that address."""
    places: dict[tuple[int, int], str] = {}
    main = set()
    catalogue = decomp / "config" / version / "functions.tsv"
    for line in catalogue.read_text(encoding="utf-8").splitlines() if catalogue.is_file() else ():
        row = line.split("\t")
        if line.startswith("#") or len(row) < 7:
            continue
        if row[1] == "main" and re.fullmatch(r"func_[0-9A-F]{8}", row[0]):
            main.add(row[0])
        for place in row[6].split(","):
            level, _, address = place.partition(":")
            if address:
                places.setdefault((int(level), int(address, 16)), row[0])

    def named(path: str, name: str) -> str:
        bare, level = re.fullmatch(r"func_([0-9A-F]{8})", name), re.search(r"(?:^|/)L(\d\d)_[0-9A-F]{8}\.c$", path)
        if bare is None or level is None or name in main:
            return name
        return places.get((int(level[1]), int(bare[1], 16)), name)

    return named


def scan(texts: dict[str, str], named=lambda path, name: name) -> dict[str, dict]:
    """name -> the definition's {unit, takes} and what its callers pass ("passes", "callers"), over the C
    TEXTS (path -> source): each function some caller gives more arguments than it names. NAMED: level_names."""
    defined: dict[str, tuple[str, tuple[int, int] | None]] = {}
    passed: dict[str, list[tuple[int, int, str]]] = defaultdict(list)
    called: dict[str, list[tuple[int, str]]] = defaultdict(list)
    for path, text in texts.items():
        text = re.sub(r"/\*.*?\*/|//[^\n]*", "", text, flags=re.S)
        heads = set()
        for m in HEAD.finditer(text):
            heads.add(m.start(1))
            if m[3] == "{":
                defined[m[1]] = (path, counts(m[2]) if m[2].strip() else (0, 0))
            elif (n := counts(m[2])) is not None:
                passed[named(path, m[1])].append((*n, path))
        for m in CALL.finditer(text):
            if m.start(1) not in heads and (n := argument_count(text, m.end())):
                called[named(path, m[1])].append((n, path))
    out = {}
    for name, (path, takes) in defined.items():
        if takes is None:
            continue
        most = [max([n[k] for n in passed[name]], default=0) for k in (0, 1)]
        who = {p for i, f, p in passed[name] if i > takes[0] or f > takes[1]}
        # A call with no prototype in sight: how many arguments, not which are floats.
        for n, p in called[name]:
            if n > sum(takes) and n > sum(most):
                most[0], who = n - most[1], who | {p}
        if most[0] > takes[0] or most[1] > takes[1]:
            out[name] = {"unit": path, "takes": takes, "passes": tuple(most), "callers": sorted(who - {path})}
    return out


def written(w: int) -> tuple[int, int]:
    """(general, float) register an instruction writes, 0 and -1 for none."""
    op, rs, rt, rd = w >> 26, w >> 21 & 31, w >> 16 & 31, w >> 11 & 31
    if op == 0:
        return (0 if w & 63 in (8, 12, 13, 15) or w & 63 in range(0x30, 0x38) else rd), -1
    if op in range(8, 16) or op in range(0x18, 0x1C) or op == 0x1E or op in range(0x20, 0x28) or op == 0x37:
        return rt, -1
    if op == 0x1C:
        return rd, -1
    if op == 0x31:
        return 0, rt
    if op == 0x11:
        if rs in (0, 2):
            return rt, -1
        if rs == 4:
            return 0, rd
        if rs in (16, 20) and w & 63 < 0x30:
            return 0, w >> 6 & 31
    if op in (0x10, 0x12) and rs in (0, 1, 2):
        return rt, -1
    return 0, -1


def switch(words: list[int], i: int) -> bool:
    """Whether the jr at I goes through a jump table: the compiler compares the index with the table's length
    (sltiu) just before. Its cases are in the function itself, so no argument leaves it there."""
    return any(w >> 26 == 0x0B for w in words[max(0, i - 12):i])


def left(words: list[int]) -> tuple[int, int]:
    """How many integer and float argument registers some call through a pointer in a function's WORDS (from its
    start) finds as the caller left them: the highest such register's number, plus one."""
    whole = frozenset(INTS) | frozenset(100 + f for f in FLOATS)
    state: dict[int, frozenset] = {}
    todo = [(0, whole)]
    found: set[int] = set()

    def step(live: frozenset, w: int) -> frozenset:
        g, f = written(w)
        return live - {g, 100 + f}

    while todo:
        i, live = todo.pop()
        while 0 <= i < len(words):
            known = state.get(i, frozenset())
            if i in state and live <= known:
                break
            state[i] = live = live | known
            if not live:
                break
            w = words[i]
            op, rs, rt, fn = w >> 26, w >> 21 & 31, w >> 16 & 31, w & 63
            slot = words[i + 1] if i + 1 < len(words) else 0
            if op == 0 and fn in (8, 9):
                if fn == 9 or (rs != 31 and not switch(words, i)):
                    found |= step(live, slot)
                break
            if op in (2, 3):
                break
            likely = op in (0x14, 0x15, 0x16, 0x17) or (op == 1 and rt in (2, 3)) or (op == 0x11 and rs == 8 and rt & 2)
            if op in (4, 5, 6, 7, 0x14, 0x15, 0x16, 0x17) or (op == 1 and rt in (0, 1, 2, 3)) or (op == 0x11 and rs == 8):
                offset = (w & 0xFFFF) - ((w & 0x8000) << 1)
                after = step(live, slot)
                todo.append((i + 1 + offset, after))
                if op == 4 and rs == rt:
                    break
                live, i = (live if likely else after), i + 2
                continue
            live, i = step(live, w), i + 1
    ints = [r - INTS[0] + 1 for r in found if r < 100]
    floats = [r - 100 - FLOATS[0] + 1 for r in found if r >= 100]
    return max(ints, default=0), max(floats, default=0)


def findings(callers: dict[str, dict], code) -> tuple[list[dict], list[str]]:
    """The functions of scan() whose code leaves an argument they do not name for a call through a pointer, as
    dropped_args.apply takes them, and the ones with no code found. CODE(name) gives a function's words."""
    out, missing = [], []
    for name, d in sorted(callers.items()):
        words = code(name)
        if words is None:
            missing.append(name)
            continue
        reach = left(words)
        extra = [max(0, min(reach[k], d["passes"][k]) - d["takes"][k]) for k in (0, 1)]
        if any(extra):
            out.append({"function": name, "unit": d["unit"], "takes": d["takes"], "extra_int": extra[0],
                        "extra_float": extra[1], "callers": d["callers"]})
    return out, missing


class Programs:
    """A decompilation's programs of one version, and where each function of src/ sits in them
    (config/<version>/map.tsv: `level_01:.text:0050C2B8:148`)."""

    def __init__(self, decomp: Path, version: str):
        self.base = decomp / "baserom" / version
        self.read: dict[str, list[Part]] = {}
        self.places: dict[str, tuple[str, int, int]] = {}
        for line in (decomp / "config" / version / "map.tsv").read_text(encoding="utf-8").splitlines():
            row = line.split("\t")
            if line.startswith("#") or len(row) < 5 or row[2] not in ("match", "differs"):
                continue
            place = row[4].split(",")[0].split(":")
            if len(place) == 4:
                self.places[row[0]] = (place[0], int(place[2], 16), int(place[3]))

    def parts(self, program: str) -> list[Part]:
        if program not in self.read:
            level = program.startswith("level_")
            found = sorted((self.base / "levels").glob(f"{program[6:]}_*.elf")) if level else [self.base / f"{program}.elf"]
            if not found or not found[0].is_file():
                raise SystemExit(f"left_args: {self.base} has no program {program}")
            self.read[program] = elf_parts(found[0].read_bytes())
        return self.read[program]

    def code(self, name: str) -> list[int] | None:
        """The instructions of the function NAME, or None where the disc has no place for it."""
        if name not in self.places:
            return None
        program, address, size = self.places[name]
        for part in self.parts(program):
            if part.holds(address, size):
                return list(struct.unpack_from(f"<{size // 4}I", part.data, address - part.base))
        return None


def main(argv: list[str] | None = None) -> int:
    """Print the functions that leave a caller's argument to a call through a pointer (with --apply, name their
    parameters in --game) and return 0; with --check, 1 where --game does not name one."""
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("decomp", type=Path)
    ap.add_argument("--version", default="us")
    ap.add_argument("--game", type=Path, help="the game's hostgen.json")
    ap.add_argument("--apply", action="store_true", help="name the missing parameters in --game")
    ap.add_argument("--check", action="store_true", help="fail where --game does not name them")
    ap.add_argument("--tsv", type=Path, help="write the list here")
    args = ap.parse_args(argv)
    if (args.apply or args.check) and args.game is None:
        ap.error("--apply and --check need --game")
    src = args.decomp / "src"
    texts = {p.relative_to(src).as_posix(): p.read_text(encoding="utf-8", errors="replace")
             for p in sorted(src.rglob("*.c"))}
    # src/pal/ names functions by their places on the PAL disc, the rest by the US disc's: a name means
    # another function in each, so each is read with its own callers.
    pal = {k: v for k, v in texts.items() if k.startswith("pal/")}
    code = Programs(args.decomp, args.version).code
    named = level_names(args.decomp, "us")
    found, missing = findings(scan({k: v for k, v in texts.items() if k not in pal}, named), code)
    if args.version == "pal":
        more, less = findings(scan(pal, level_names(args.decomp, "pal")), code)
        found, missing = found + [d for d in more if d["function"] not in {f["function"] for f in found}], missing + less
    lines = ["# function\tunit\ttakes (int float)\tleft (int float)\tcallers"]
    lines += [f"{d['function']}\t{d['unit']}\t{d['takes'][0]} {d['takes'][1]}\t{d['extra_int']} {d['extra_float']}\t"
              + ",".join(d["callers"][:4]) for d in found]
    print("\n".join(lines))
    if args.tsv:
        args.tsv.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"left_args: {len(found)} functions leave a caller's argument to a call through a pointer; "
          f"{len(missing)} more take fewer than a caller passes and are not on the {args.version} disc")
    release = args.game and args.game.parent / "release/release_names.json"
    if release and release.is_file():
        # A release's file is written from the primary's, in the release's names.
        if args.apply:
            ap.error(f"{args.game} is a release's, which its generator writes: --apply names them in the primary's")
        names = json.loads(release.read_text(encoding="utf-8"))["names"]
        for d in found:
            d["function"] = names.get(d["function"], d["function"].removesuffix("__pal"))
    if args.apply:
        added = dropped_args.apply(args.game, found)
        print(f"left_args: {len(added)} functions given their parameters in {args.game}")
    if args.check:
        extra = json.loads(args.game.read_text(encoding="utf-8")).get("extra_params", {})
        short = [d["function"] for d in found if len(extra.get(d["function"], ())) < d["extra_int"] + d["extra_float"]]
        if short:
            print("left_args: not named in extra_params: " + ", ".join(short))
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
