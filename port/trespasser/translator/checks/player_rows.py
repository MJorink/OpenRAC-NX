#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Searches the translated C for what still holds for the disc's players only, in rooms of more.

    player_rows.py GEN --allow port/game/rac4-ntsc/checks/player_rows_allow.tsv [--program 41] [--players 10]

GEN is hostgen's output. The functions of the executable and of one program (the online maps') are read, and these kinds of
places are found:

  count   a loop up to the disc's number of players or the last one (10, 9, or an enum's constant or macro of it); in a function
          that reads a player's table also any comparison with it, and a variable set to it
  slot    a player's slot compared with that number
  row     a table of the game's data reached by a player's slot or team, and not through the port's rows (wide_c.py)
  member  an array of an object or a local one, of 5 to 23 entries, reached so

What a slot is follows from the hero's record (0x2F10 the slot, 0x2F14 the team), from loops that count to the room's players,
from variables, and from what functions are handed and hand back, over all of them. A slot that was put away in an object or came
in a message is not followed.

Each place found has a row in the "allow" table, with the reason why it needs nothing: FUNCTION, KIND, WHAT, REASON. WHAT is
how many there are (count, slot), the table's address (row) or the array's name (member). A place without a row fails the check, and so
does a row without a place, so that a changed function is read again.
"""
from __future__ import annotations

import argparse
import re
import sys
from collections import defaultdict
from concurrent.futures import ProcessPoolExecutor
from dataclasses import dataclass, field
from pathlib import Path

SLOT_FIELDS = (0x2F10, 0x2F14)
MOST_PLAYERS = 24
ROUNDS = 12  # how often what calls hand over is followed on
SIZES = {"u8": 1, "s8": 1, "char": 1, "u16": 2, "s16": 2, "short": 2, "u64": 8, "s64": 8, "double": 8, "f64": 8, "vu0_q": 16,
         "u128": 16, "__int128": 16, "openrac_ti": 16, "openrac_uti": 16}
# A cast, before what it is of.
CAST = re.compile(r"\((?:(?:const|volatile|unsigned|signed|struct|union) )*[A-Za-z_]\w*(?: \w+)?(?: ?\*)*\)(?=\(|[\w&*~!-])")
FUNCTION = re.compile(r"^((?:static |inline )*)[A-Za-z_][\w *]*?\b(\w+)\(([^;{}]*)\)\s*\n\{(.*?)^\}", re.S | re.M)
RECORD = re.compile(r"^(struct|union) (\w+) \{\n(.*?)^\}[^;\n]*;", re.S | re.M)
FIELD = re.compile(r"(?:(?:const|volatile) )*((?:(?:struct|union|unsigned|signed|long) )*\w+) (\w+)((?:\[\d*\])*)")
WIDE = re.compile(r"\w+_mp_wide_(?:address|rowoff)\(")
BOUND = re.compile(r"\((\w+) (?:<|<=|>|>=|==|!=) \(*(?:\(\w+\)\(*)*\w+_mp_wide_bound\(")
ASSIGN = re.compile(r"(?<![\w>.])([A-Za-z_]\w*) = (?=\()")
CALL = re.compile(r"\b([A-Za-z_]\w*)\(")
GLOBAL = re.compile(r"OPENRAC_L?DATA\((?:\d+, )?0x([0-9A-Fa-f]+)u?\)")
MASKS = r"(?:0x0*[Ff][Ff]|0x0*[Ff]|255|15|31)[uU]?"  # what keeps a slot whole, or meant to
SUM, TIMES = ("+", "-"), ("*", "<<")
COMPARES = ("<", ">", "<=", ">=", "==", "!=", "&&", "||")
OTHERS = ("/", "%", "&", "|", ">>", "^", "=")


# ---- Expressions, as hostgen writes them: every operator between spaces, every operand in its parentheses ----

def closing(s: str, i: int) -> int:
    """The place of the bracket that closes the one at i."""
    depth = 0
    for k in range(i, len(s)):
        if s[k] in "([{":
            depth += 1
        elif s[k] in ")]}":
            depth -= 1
            if depth == 0:
                return k
    return len(s) - 1


def split(e: str, operators: tuple[str, ...]) -> list[str]:
    """An expression's operands, at the operators that are in no bracket."""
    out, depth, last, k = [], 0, 0, 0
    while k < len(e):
        c = e[k]
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
        elif depth == 0 and k and e[k - 1] == " ":
            for o in operators:
                if e.startswith(o + " ", k):
                    out.append(e[last:k])
                    last = k + len(o)
                    k = last - 1
                    break
        k += 1
    return out + [e[last:]]


def arguments(e: str) -> list[str]:
    out, depth, last = [], 0, 0
    for k, c in enumerate(e):
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
        elif c == "," and depth == 0:
            out.append(e[last:k])
            last = k + 1
    return out + [e[last:]]


def bare(e: str) -> str:
    """An expression without the casts and parentheses around it."""
    e = e.strip()
    while e.startswith("("):
        end = closing(e, 0)
        if end == len(e) - 1:
            e = e[1:-1].strip()
            continue
        cast = CAST.match(e)
        if not cast or len(split(e, SUM + TIMES + COMPARES + OTHERS + ("?",))) > 1:
            break
        e = e[cast.end():].strip()
    return e


def terms(e: str) -> list[str]:
    """What a sum is of, sums in it taken apart."""
    e = bare(e)
    parts = split(e, SUM)
    return [e] if len(parts) == 1 else [t for p in parts for t in terms(p)]


def data_address(e: str) -> int | None:
    e = bare(e)
    if m := GLOBAL.fullmatch(e):
        return int(m[1], 16)
    if re.fullmatch(r"(?:0x[0-9A-Fa-f]+|\d+)u?", e):
        value = int(e.rstrip("u"), 0)
        return value if 0x100000 <= value < 0x2000000 else None
    return None


# ---- A unit ----

@dataclass
class Function:
    name: str      # a static helper's has the unit's function before it: "func_00415F40/game_far"
    own: str       # as the C calls it
    unit: str      # the unit's function
    parameters: list[str]
    body: str
    slots: dict[str, set[str]] = field(default_factory=dict)    # a record -> its members that are a slot
    lengths: dict[tuple[str, str], int] = field(default_factory=dict)  # (record, member) -> an array's entries
    tens: frozenset[str] = frozenset()  # the names of constants that are the number of players


def _records(text: str) -> tuple[dict[str, set[str]], dict[tuple[str, str], int]]:
    """The members of a unit's records that are a hero's slot, by their offset, and the arrays' lengths."""
    known: dict[str, tuple[int, int]] = {}
    slots: dict[str, set[str]] = defaultdict(set)
    lengths: dict[tuple[str, str], int] = {}
    for kind, tag, members in RECORD.findall(text):
        name = tag.removeprefix("openrac_td_")
        at = most = 0
        align = 1
        for line in members.split("\n"):
            m = FIELD.match(line.strip())
            if not m:
                continue
            word = m[1].split()[-1].removeprefix("openrac_td_")
            size, own = known.get(word, (SIZES.get(word, 4),) * 2)
            counts = [int(n or 0) for n in re.findall(r"\[(\d*)\]", m[3])]
            for n in counts:
                size *= n
            start = 0 if kind == "union" else (at + own - 1) // own * own
            at, most, align = start + size, max(most, size), max(align, own)
            if counts:
                lengths[name, m[2]] = counts[0]
            elif start in SLOT_FIELDS and kind == "struct":
                slots[name].add(m[2])
        total = most if kind == "union" else at
        known[name] = ((total + align - 1) // align * align, align)
    return dict(slots), lengths


def _tens(text: str, players: int) -> frozenset[str]:
    """The enum constants and macros of a unit that are the number of players, or the last one."""
    values: dict[str, int] = {}
    for body in re.findall(r"\benum\b[^{;()]*\{([^}]*)\}", text):
        value = -1
        for entry in re.sub(r"/\*.*?\*/|//[^\n]*", "", body, flags=re.S).split(","):
            name, _, given = (p.strip() for p in entry.partition("="))
            if re.fullmatch(r"\(*-?\w+\)*", given):
                word = given.strip("()")
                value = values[word] if word in values else int(word.rstrip("uU"), 0) if re.match(r"-?\d", word) else value + 1
            else:
                value += 1
            if name:
                values[name] = value
    for name, given in re.findall(r"^#define (\w+)\s+\(?(0x[0-9A-Fa-f]+|\d+)[uU]?\)?\s*$", text, re.M):
        values[name] = int(given, 0)
    return frozenset(n for n, v in values.items() if v in (players, players - 1)) | {str(players), str(players - 1)}


def _without_rows(body: str) -> str:
    """A body with WIDE_ for each address that goes through the port's rows."""
    while m := WIDE.search(body):
        body = body[:m.start()] + "WIDE_" + body[closing(body, m.end() - 1) + 1:]
    return body


def read_unit(path: Path, players: int = 10) -> list[Function]:
    text = path.read_text(encoding="utf-8", errors="replace")
    slots, lengths = _records(text)
    tens = _tens(text, players)
    found = FUNCTION.findall(text)
    unit = next((name for static, name, _, _ in reversed(found) if "static" not in static), path.stem)
    out = []
    for static, name, given, body in found:
        parameters = [re.sub(r".*\W", "", p.strip()) for p in given.split(",")]
        shown = f"{unit}/{name}" if "static" in static else name
        out.append(Function(shown, name, unit, parameters, _without_rows(body), slots, lengths, tens))
    return out


# ---- What is a slot in a function ----

@dataclass
class Found:
    handed: dict[str, set[int]]        # a function called -> the arguments that are a slot
    returns: bool                      # hands back a slot
    places: set[tuple[str, str, str]]  # (kind, what, the C)


class Reader:
    """One function, with what is known of its parameters and of the functions that hand back a slot."""

    def __init__(self, function: Function, slots: set[int], givers: frozenset[str]):
        self.f, self.givers = function, givers
        self.slots = {p for k, p in enumerate(function.parameters) if k in slots}
        self.data: dict[str, int] = {}  # a variable that points into the game's data -> where

    def slot(self, e: str) -> bool:
        e = bare(e)
        if re.fullmatch(r"\w+", e):
            return e in self.slots
        whole = split(e, ("?",))
        if len(whole) > 1:
            return any(self.slot(p) for p in split(whole[1], (":",)))
        masked = split(e, ("&",))
        if len(masked) == 2 and any(re.fullmatch(MASKS, bare(p)) for p in masked):
            return any(self.slot(p) for p in masked)
        if len(split(e, COMPARES + OTHERS)) > 1:
            return False
        parts = split(e, SUM + TIMES)
        if len(parts) > 1:
            return any(self.slot(p) for p in parts)
        if m := re.fullmatch(r"\(\((?:struct )?(\w+) \*\)G\(.*\)\)->(\w+)", e, re.S):
            return m[2] in self.f.slots.get(m[1].removeprefix("openrac_td_"), ())
        if m := re.fullmatch(r"GREF\([\w ]+, (.*)\)", e, re.S):
            return any(bare(p) in [str(o) for o in SLOT_FIELDS] for t in terms(m[1]) for p in split(t, TIMES))
        m = re.fullmatch(r"(\w+)\(.*\)", e, re.S)
        return bool(m) and m[1] in self.givers

    def address(self, e: str) -> int | None:
        return data_address(e) or self.data.get(e)

    def _variables(self) -> None:
        body = self.f.body
        self.slots |= {m[1] for m in BOUND.finditer(body)}
        given = []
        for m in ASSIGN.finditer(body):
            cast = CAST.match(body, m.end())
            start = cast.end() if cast and body[cast.end()] == "(" else m.end()
            given.append((m[1], body[m.end():closing(body, start) + 1]))
        while True:
            before = len(self.slots) + len(self.data)
            for name, e in given:
                if name not in self.slots and self.slot(e):
                    self.slots.add(name)
                if name not in self.data:
                    parts = terms(e)
                    places = [p for p in map(self.address, parts) if p]
                    if places and not any(self.slot(p) for p in parts):
                        self.data[name] = places[0]
            if before == len(self.slots) + len(self.data):
                return

    def _around(self, operators: str):
        """Each bracket of the body that has one of these operators of its own: the arguments in it that do."""
        body = self.f.body
        seen = set()
        for m in re.finditer(rf" (?:{operators}) ", body):
            i, depth = m.start(), 0
            while i > 0:
                i -= 1
                if body[i] in ")]}":
                    depth += 1
                elif body[i] in "([{":
                    if depth == 0:
                        break
                    depth -= 1
            if i not in seen:
                seen.add(i)
                yield from (a for a in arguments(body[i + 1:closing(body, i)]) if re.search(rf" (?:{operators}) ", a))

    def _limits(self) -> int:
        """How often a slot is compared with the disc's number of players."""
        found = 0
        for e in self._around("<|>|<=|>=|==|!="):
            sides = split(e, ("<", ">", "<=", ">=", "==", "!="))
            if len(sides) == 2 and "&&" not in e and "||" not in e:
                found += any(bare(a).rstrip("uU") in self.f.tens and self.slot(b) for a, b in (sides, sides[::-1]))
        return found

    def read(self) -> Found:
        self._variables()
        body = self.f.body
        handed: dict[str, set[int]] = defaultdict(set)
        for m in CALL.finditer(body):
            if m[1] not in ("GREF", "G", "if", "while", "for", "return", "sizeof", "offsetof"):
                for k, a in enumerate(arguments(body[m.end():closing(body, m.end() - 1)])):
                    if self.slot(a):
                        handed[m[1]].add(k)
        returns = any(self.slot(body[m.end():body.index(";", m.end())]) for m in re.finditer(r"\breturn ", body))
        places = set()
        if limits := self._limits():
            places.add(("slot", str(limits), self.f.name))
        for e in self._around(r"\+"):
            parts = terms(e)
            if not any(self.slot(p) for p in parts):
                continue
            shown = re.sub(r"\s+", " ", e)
            data = [p for p in map(self.address, parts) if p]
            arrays = [(m, n) for r, m in re.findall(r"offsetof\((?:struct )?(\w+), (\w+)\)", e)
                      if (n := self.f.lengths.get((r.removeprefix("openrac_td_"), m)))]
            if data:
                places.add(("row", f"{data[0]:08X}", shown))
            elif arrays and 5 <= arrays[-1][1] < MOST_PLAYERS and "WIDE_" not in e:
                places.add(("member", arrays[-1][0], shown))
        return Found(dict(handed), returns, places)


def _read(job: tuple[Function, set[int], frozenset[str]]) -> Found:
    return Reader(*job).read()


def rows_of(functions: list[Function], run=map) -> dict[str, set[tuple[str, str, str]]]:
    """The rows and members reached by a slot, in every function."""
    slots: dict[str, set[int]] = defaultdict(set)
    givers: set[str] = set()
    callers: dict[str, set[int]] = defaultdict(set)
    names = {f.own for f in functions}

    def key(function: Function, called: str) -> str:
        """A helper of the unit goes by both names; a function the port wraps by the game's."""
        local = f"{function.unit}/{called}"
        return local if local in shown else called.removesuffix("__game")

    shown = {f.name for f in functions}
    for i, f in enumerate(functions):
        for called in set(CALL.findall(f.body)) & names | {c for c in CALL.findall(f.body) if c + "__game" in names}:
            callers[key(f, called)].add(i)
    out: dict[str, set[tuple[str, str, str]]] = {}
    todo = list(range(len(functions)))
    for _ in range(ROUNDS):
        jobs = [(functions[i], slots[functions[i].name.removesuffix("__game")], frozenset(givers)) for i in todo]
        again: set[int] = set()
        changed: set[str] = set()
        for i, found in zip(todo, run(_read, jobs)):
            f = functions[i]
            out[f.name] = found.places
            own = f.name.removesuffix("__game")
            if found.returns and "/" not in own and own not in givers:
                givers.add(own)
                again |= callers[own]
            for called, places in found.handed.items():
                k = key(f, called)
                if places - slots[k]:
                    slots[k] |= places
                    changed.add(k)
        todo = [i for i, f in enumerate(functions) if i in again or f.name.removesuffix("__game") in changed]
        if not todo:
            break
    return {name: places for name, places in out.items() if places}


def counts_of(function: Function) -> list[str]:
    """The lines of a function that hold the disc's number of players."""
    number = "(?:" + "|".join(sorted(function.tens)) + r")\b(?!\.)"
    casts = r"\(*(?:\(\w+(?: \w+)?\)\(*)*"
    compare = re.compile(rf"(?:<=|>=|<|>|==|!=) {casts}{number}|(?<![\w.]){number}\)* (?:<=|>=|<|>|==|!=) ")
    down = re.compile(rf"(?<![\w>.])[A-Za-z_]\w* = {casts}{number}\)*[;,)]")
    table = "WIDE_" in function.body or "_mp_wide_bound(" in function.body
    out = []
    for line in function.body.split("\n"):
        plain = re.sub(r"(?:offsetof|sizeof|\w+_mp_wide_bound)\([^()]*\)", "", line)
        loop = re.search(r"\b(?:for|while)\b", plain)
        if (loop or table) and (compare.search(plain) or down.search(plain)):
            out.append(line.strip())
    return out


# ---- The check ----

def units_of(gen: Path, program: int) -> list[Path]:
    """The units with a function of the executable or of the program."""
    table = (gen / "functions.c").read_text(encoding="utf-8")
    names: set[str] = set()
    for which in ("exe", f"overlay_{program:02d}"):
        if m := re.search(rf"\bk_{which}\[\] = \{{(.*?)\n\}};", table, re.S):
            names |= set(re.findall(r'"(\w+)"', m[1]))
    out: dict[str, Path] = {}
    for path in sorted(gen.rglob("*.c")):
        if "prep" not in path.relative_to(gen).parts and (path.stem in names or f"func_{path.stem}" in names):
            out.setdefault(path.name, path)
    return list(out.values())


def places_of(functions: list[Function], run=map) -> dict[tuple[str, str, str], str]:
    """Every place found: (function, kind, what) -> an example of its C."""
    out = {}
    for f in functions:
        if lines := counts_of(f):
            out[f.name, "count", str(len(lines))] = lines[0]
    for name, places in rows_of(functions, run).items():
        for kind, what, shown in sorted(places):
            out.setdefault((name, kind, what), shown)
    return out


def read_allow(path: Path) -> dict[tuple[str, str, str], str]:
    out = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        if line.strip() and not line.startswith("#"):
            name, kind, what, reason = line.split("\t")
            if not reason.strip():
                raise ValueError(f"{path.name}: {name} {kind} {what} has no reason")
            out[name, kind, what] = reason
    return out


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("gen", type=Path)
    ap.add_argument("--allow", type=Path, required=True)
    ap.add_argument("--program", type=int, default=41)
    ap.add_argument("--players", type=int, default=10)
    ap.add_argument("--jobs", type=int, default=6)
    args = ap.parse_args(argv)
    units = units_of(args.gen, args.program)
    if not units:
        ap.error(f"{args.gen} has no unit of program {args.program}")
    with ProcessPoolExecutor(args.jobs) as pool:
        functions = [f for unit in pool.map(read_unit, units, [args.players] * len(units), chunksize=64) for f in unit]
        found = places_of(functions, lambda f, jobs: pool.map(f, jobs, chunksize=32))
    allow = read_allow(args.allow)
    for (name, kind, what), shown in sorted(found.items()):
        if (name, kind, what) not in allow:
            print(f"{name}\t{kind}\t{what}\t{shown[:200]}")
    for name, kind, what in sorted(set(allow) - set(found)):
        print(f"{name}\t{kind}\t{what}\tis in {args.allow.name}, but not in the C any more")
    wrong = len(set(allow) ^ set(found))
    print(f"player_rows: {len(functions)} functions, {len(found)} places, {wrong} not as {args.allow.name} has them", file=sys.stderr)
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
