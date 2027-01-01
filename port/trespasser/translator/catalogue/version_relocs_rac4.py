#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""What Deadlocked's two discs prove of each other's addresses (version_relocs.py's part, for rac4).

rac4-decomp builds both discs from one tree: src/ is named by NTSC-U's addresses, src/pal/ holds the C that
only PAL's bytes match, and config/us/map.tsv and config/pal/map.tsv say where each function's object is on each
disc. The linker's fields (a call, a %hi/%lo pair, a $gp offset) hold the addresses, so a function that matches
on both discs gives, field by field, an address of NTSC-U's program and PAL's address of the same thing. This
reads every such field of a built checkout (tools/build.sh: build/obj) in both discs' programs
(baserom/us, baserom/pal) and writes port/game/rac4-pal/release/addresses.tsv:

    program  first  last  shift  fields

a run of NTSC-U addresses of PROGRAM (main, frontbin, level_NN) that PAL has SHIFT further on, how many fields
prove it, and nothing between two proven addresses that says otherwise. An address with fields that disagree
goes to the value most of them give, and is listed with "--conflicts". And

    release/twins.tsv: program  NTSC-U's  PAL's  likeness

the functions whose C is another on PAL and that no such field names, by their order in the program. And

    release/measured_names.tsv: file  name  address

the names src/pal's C uses whose address on PAL's disc is not the one the name states.

    python3 port/trespasser/translator/catalogue/version_relocs_rac4.py --source <built rac4-decomp> --out port/game/rac4-pal/release
"""
from __future__ import annotations

import argparse
import bisect
import collections
import difflib
import re
import struct
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.csource import rac4_view  # noqa: E402

ME = "port/trespasser/translator/catalogue/version_relocs_rac4.py"
R_32, R_26, R_HI16, R_LO16, R_GPREL16, R_LITERAL = 2, 4, 5, 6, 7, 8
NAMED = re.compile(r"((?:func|D|jtbl)_(?:L\d\d_|FB_)?[0-9A-F]{8})(?:__pal)?")


def sext(v: int) -> int:
    return v - 0x10000 if v & 0x8000 else v


class Elf:
    """The sections and symbols of a 32-bit little-endian ELF file."""

    def __init__(self, data: bytes):
        self.data = data
        shoff, = struct.unpack_from("<I", data, 32)
        size, count, names = struct.unpack_from("<HHH", data, 46)
        self.sections = [struct.unpack_from("<10I", data, shoff + i * size) for i in range(count)]
        self.names = [self.string(self.sections[names], s[0]) for s in self.sections]

    def string(self, table: tuple, at: int) -> str:
        start = table[4] + at
        return self.data[start:self.data.index(b"\0", start)].decode("latin-1")

    def bytes(self, index: int) -> bytes:
        s = self.sections[index]
        return b"" if s[1] == 8 else self.data[s[4]:s[4] + s[5]]

    def symbols(self) -> list[tuple]:
        """(name, value, size, type, section) of each symbol."""
        for i, s in enumerate(self.sections):
            if s[1] == 2:
                raw = self.bytes(i)
                rows = [struct.unpack_from("<IIIBBH", raw, o) for o in range(0, len(raw), 16)]
                return [(self.string(self.sections[s[6]], n), value, size, info & 15, shndx)
                        for n, value, size, info, _, shndx in rows]
        return []


def program(path: Path) -> tuple[list[tuple[int, bytes]], int]:
    """A disc program's loaded sections, and $gp when it states one."""
    elf = Elf(path.read_bytes())
    parts = [(s[3], elf.bytes(i)) for i, s in enumerate(elf.sections) if s[1] == 1 and s[3]]
    gp = next((struct.unpack_from("<I", elf.bytes(i), 20)[0] for i, n in enumerate(elf.names) if n == ".reginfo"), 0)
    return parts, gp


def programs(baserom: Path) -> tuple[dict[str, list], int]:
    out = {"main": program(baserom / "main.elf"), "frontbin": program(baserom / "frontbin.elf")}
    for path in sorted((baserom / "levels").glob("[0-9][0-9]_*.elf")):
        out[f"level_{path.name[:2]}"] = program(path)
    return {k: v[0] for k, v in out.items()}, out["main"][1]


def word(parts: list, address: int) -> int | None:
    for base, data in parts:
        if base <= address and address + 4 <= base + len(data):
            return struct.unpack_from("<I", data, address - base)[0]
    return None


def read_map(path: Path) -> dict[tuple[str, str], list[tuple[str, int, int]]]:
    """(file, source name) -> places (program, address, size), of each function the disc has."""
    out = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        cols = line.split("\t")
        if line.startswith("#") or len(cols) < 5 or cols[2] != "match":
            continue
        out[cols[1], cols[0]] = [(p.split(":")[0], int(p.split(":")[2], 16), int(p.split(":")[3]))
                                 for p in cols[4].split(",") if ":" in p]
    return out


def fields(elf: Elf, only: str) -> list[tuple]:
    """The linker's fields of the function ONLY: (kind, offset, high's offset, symbol, addend), the symbol None for
    data of the file itself."""
    symbols = elf.symbols()
    fn = next(((v, size, shndx) for name, v, size, kind, shndx in symbols if name == only and kind == 2), None)
    if fn is None:
        return []
    start, size, section = fn
    code = elf.bytes(section)
    reginfo = next((elf.bytes(i) for i, n in enumerate(elf.names) if n == ".reginfo"), None)
    gp0 = struct.unpack_from("<i", reginfo, 20)[0] if reginfo else 0
    out = []
    for i, s in enumerate(elf.sections):
        if s[1] != 9 or s[7] != section:
            continue
        raw = elf.bytes(i)
        last = {}
        for o in range(0, len(raw), 8):
            at, info = struct.unpack_from("<II", raw, o)
            kind, index = info & 0xFF, info >> 8
            name, _, _, stype, shndx = symbols[index]
            if kind == R_HI16:
                last[index] = at
                continue
            if not start <= at < start + size:
                continue
            w, = struct.unpack_from("<I", code, at)
            own = stype == 3 or not name
            if kind == R_26:
                out.append(("call", at - start, None, None if own else name, (w & 0x3FFFFFF) << 2 if own else 0))
            elif kind == R_LO16:
                high = last.get(index)
                if high is None or not start <= high < start + size:
                    continue
                h, = struct.unpack_from("<I", code, high)
                addend = ((h & 0xFFFF) << 16) + sext(w & 0xFFFF)
                out.append(("pair", at - start, high - start, None if own else name, addend))
            elif kind in (R_GPREL16, R_LITERAL):
                local = shndx not in (0, 0xFFF1, 0xFFF2, 0xFF03)
                out.append(("gp", at - start, None, None if own else name, sext(w & 0xFFFF) + (gp0 if local else 0)))
    return out


def value(parts: list, gp: int, base: int, field: tuple) -> int | None:
    """The address FIELD holds in the copy of its function at BASE."""
    kind, at, high, _, _ = field
    w = word(parts, base + at)
    if w is None:
        return None
    if kind == "call":
        return (w & 0x3FFFFFF) << 2
    if kind == "gp":
        return gp + sext(w & 0xFFFF)
    h = word(parts, base + high)
    return None if h is None else (((h & 0xFFFF) << 16) + sext(w & 0xFFFF)) & 0xFFFFFFFF


STATE = {}


def _start(source: str) -> None:
    source = Path(source)
    for version in ("us", "pal"):
        STATE[version] = (*programs(source / "baserom" / version), read_map(source / "config" / version / "map.tsv"))
    STATE["source"] = source


def one(key: tuple[str, str]) -> tuple[tuple[str, str], list, list]:
    """The pairs (program, NTSC-U address, PAL address) and the names (version, program, name, address) of one function."""
    file, name = key
    path = STATE["source"] / "build/obj" / (file.removeprefix("src/").replace("/", "_")[:-2] + ".o")
    if not path.is_file():
        return key, [], []
    found = fields(Elf(path.read_bytes()), name)
    places, names, pairs = {}, [], []
    for version in ("us", "pal"):
        parts, gp, table = STATE[version]
        for prog, base, _ in table.get(key, ()):
            values = [value(parts[prog], gp, base, f) if prog in parts else None for f in found]
            places.setdefault(prog, {}).setdefault(version, []).append((base, values))
            names += [(version, prog, f[3], (v - f[4]) & 0xFFFFFFFF) for f, v in zip(found, values) if f[3] and v is not None]
    for prog, both in places.items():
        us, pal = both.get("us", []), both.get("pal", [])
        if len(us) != len(pal):
            continue
        for (a, mine), (b, theirs) in zip(us, pal):
            pairs.append((prog, a, b))
            pairs += [(prog, x, y) for x, y in zip(mine, theirs) if x is not None and y is not None]
            # The start of the object a field's address is counted from, too.
            pairs += [(prog, x - f[4], y - f[4]) for f, x, y in zip(found, mine, theirs)
                      if f[3] and x is not None and y is not None]
    return key, pairs, sorted(set(names))


def runs(pairs: dict[str, dict[int, collections.Counter]]) -> tuple[list[tuple], list[tuple]]:
    """The table's rows, and the addresses whose fields disagree."""
    rows, conflicts = [], []
    for prog in sorted(pairs):
        current = None
        for a in sorted(pairs[prog]):
            seen = pairs[prog][a]
            # Between values as many fields give, the one as far on as the address before.
            b, n = max(seen.items(), key=lambda found: (found[1], current is not None and found[0] - a == current[3], -found[0]))
            if len(seen) > 1:
                conflicts.append((prog, a, seen))
            if current and current[3] == b - a:
                current[2], current[4] = a, current[4] + n
            else:
                current = [prog, a, a, b - a, n]
                rows.append(current)
    return [tuple(r) for r in rows], conflicts


def inventory(source: Path, version: str) -> dict[str, dict[int, int]]:
    """The functions of each program of a disc: program -> address -> size."""
    out = collections.defaultdict(dict)
    for line in (source / f"config/{version}/inventory.tsv").read_text().splitlines():
        if line[:1] != "#" and line.endswith("\tfunction"):
            prog, _, at, size, _ = line.split("\t")
            out[prog][int(at, 16)] = int(size)
    for line in (source / f"config/{version}/functions.tsv").read_text().splitlines():
        if line[:1] != "#":
            _, _, size, _, remnant, _, places = line.split("\t")
            for place in places.split(",") if remnant != "1" else ():
                out[f"level_{place[:2]}"][int(place[3:], 16)] = int(size)
    return out


def shape(parts: list, address: int, size: int) -> list[int]:
    """A function's instructions without their registers' and fields' values."""
    code = [word(parts, address + 4 * k) or 0 for k in range(size // 4)]
    return [w >> 26 if w >> 26 else 64 + (w & 63) for w in code]


def order(mine: list, theirs: list) -> list[tuple[int, int, float]]:
    """The functions of two gaps paired in their order, (index, index, likeness), so that the likenesses add up to most."""
    def likeness(a: list, b: list) -> float:
        found = difflib.SequenceMatcher(None, a, b, autojunk=False)
        rough = found.real_quick_ratio() if len(a) * len(b) else 0.0
        rough = found.quick_ratio() if rough > 0.4 else 0.0
        return rough if rough < 0.4 or len(a) * len(b) > 40000 else found.ratio()
    like = [[likeness(a, b) for b in theirs] for a in mine]
    best = [[0.0] * (len(theirs) + 1) for _ in range(len(mine) + 1)]
    for i in reversed(range(len(mine))):
        for j in reversed(range(len(theirs))):
            best[i][j] = max(best[i + 1][j], best[i][j + 1], like[i][j] - 0.4 + best[i + 1][j + 1])
    out, i, j = [], 0, 0
    while i < len(mine) and j < len(theirs):
        if best[i][j] == best[i + 1][j]:
            i += 1
        elif best[i][j] == best[i][j + 1]:
            j += 1
        else:
            out.append((i, j, like[i][j]))
            i, j = i + 1, j + 1
    return out


def catalogue(source: Path, version: str) -> tuple[dict[tuple[str, int], str], dict[str, list[tuple[str, int]]]]:
    """A disc's catalogue: the name at each place, and each name's places (the main program's first)."""
    names, places = {}, collections.defaultdict(list)
    for prog, at, name in [("main", at, f"func_{at:08X}") for at in inventory(source, version)["main"]] + [
            (f"level_{p[:2]}", int(p[3:], 16), r[0])
            for r in (line.split("\t") for line in (source / f"config/{version}/functions.tsv").read_text().splitlines()
                      if line[:1] != "#") if r[4] != "1" for p in r[6].split(",")]:
        names[prog, at] = name
        places[name].append((prog, at))
    for line in (source / f"config/{version}/frontend_pairs.tsv").read_text().splitlines():
        if line[:1] != "#":
            theirs, name = line.split("\t")
            names["frontbin", int(theirs[-8:], 16)] = name
            places[name].append(("frontbin", int(theirs[-8:], 16)))
    return names, places


def follow_copies(source: Path, found: dict[tuple[str, int], int]) -> list[tuple[str, int, int]]:
    """The other copies of the functions FOUND pairs (a place on NTSC-U's disc -> PAL's address): the catalogues list
    them, and copies of twins in one program are twins when each disc has as many."""
    (us, us_places), (pal, pal_places) = catalogue(source, "us"), catalogue(source, "pal")
    out = []
    named = {(us[place], pal[place[0], b]) for place, b in found.items() if place in us and (place[0], b) in pal}
    # A name with two on the other disc is a small function that each disc folds with others of its own.
    mine, theirs = (collections.Counter(pair[k] for pair in named) for k in (0, 1))
    for name, theirs in sorted(pair for pair in named if mine[pair[0]] == 1 == theirs[pair[1]]):
        for prog in sorted({p for p, _ in us_places[name]}):
            mine, other = (sorted(a for p, a in table if p == prog) for table in (us_places[name], pal_places[theirs]))
            if len(mine) == len(other):
                out += [(prog, a, b) for a, b in zip(mine, other) if (prog, a) not in found]
    return out


def twins(source: Path, pairs: dict) -> list[tuple[str, int, int, float]]:
    """The functions no field pairs, by their order between two that are paired: (program, NTSC-U's, PAL's, likeness)."""
    out = []
    known: dict = {}
    found = {v: (inventory(source, v), programs(source / f"baserom/{v}")[0]) for v in ("us", "pal")}
    for prog in sorted(found["us"][0], key=lambda name: (name != "main", name)):
        (mine, us), (theirs, pal) = (({}, None) if prog not in t[1] else (t[0][prog], t[1][prog]) for t in found.values())
        sure = {a: b for a in mine if (b := best_of(pairs[prog].get(a)) or known.get((prog, a))) in theirs}
        other = set(theirs) - set(sure.values())
        gap, before = [], 0
        for a in [*sorted(mine), None]:
            if a is not None and a not in sure:
                gap.append(a)
                continue
            after = sure[a] if a is not None else 1 << 32
            here = sorted(b for b in other if before < b < after)
            if gap and here:
                rows = order([shape(us, x, mine[x]) for x in gap], [shape(pal, y, theirs[y]) for y in here])
                out += [(prog, gap[i], here[j], like) for i, j, like in rows]
            gap, before = [], after
        # What the main program has in this order, every copy has.
        copies = follow_copies(source, {(p, a): b for p, a, b, _ in out if p == prog})
        known.update({(p, a): b for p, a, b in copies})
    return out


def best_of(seen: collections.Counter | None) -> int | None:
    return seen.most_common(1)[0][0] if seen else None


def follow_pointers(source: Path, pairs: dict) -> None:
    """Adds the addresses the programs' data holds: a word at an address of a proven run whose NTSC-U value and PAL
    value are both starts of functions (a table of callbacks no code names)."""
    starts = {v: inventory(source, v) for v in ("us", "pal")}
    us, _ = programs(source / "baserom/us")
    pal, _ = programs(source / "baserom/pal")
    for prog in list(pairs):
        if prog not in us:
            continue
        mine, theirs = ({*found[prog]} | {*found["main"]} for found in (starts["us"], starts["pal"]))
        table, _ = runs({prog: pairs[prog]})
        found = []
        for _, first, last, shift, _ in table:
            for base, data in us[prog]:
                for a in range(max(first, base) + 3 & ~3, min(last + 1, base + len(data) - 3), 4):
                    x, = struct.unpack_from("<I", data, a - base)
                    if x in mine and (y := word(pal[prog], a + shift)) in theirs:
                        found.append((x, y))
        for x, y in found:
            pairs[prog][x][y] += 1


def named_places(source: Path, version: str) -> tuple[dict[str, set], dict[tuple[str, int], str]]:
    """Every function name of a disc as hostgen's view has it -> its places, and back."""
    names, found = catalogue(source, version)
    places = {name: set(where) for name, where in found.items()}
    for line in rac4_view.executable(source, version).splitlines():
        name, at, _ = line.split("\t")
        places.setdefault(name, set()).add(("main", int(at, 16)))
    return places, names


def said_elsewhere(version: str, home: str, used: list, places: dict, at_place: dict) -> dict[str, str]:
    """The names a function's C uses, as it has them, that are not at the address they state on a disc -> what is
    there: a function's catalogue name, or the datum's name with its address."""
    out = {}
    for other, prog, name, at in used:
        said = NAMED.match(name)
        if other != version or prog != home or not said:
            continue
        # Less what follows the address (func_00458E60_next, the assembler's D_..__gp).
        base = said[1]
        if base.startswith("func_"):
            if {(prog, at), ("main", at)} & places.get(base, set()) or at_place.get((prog, at)) == base:
                continue
            level = re.match(r"func_L(\d\d)_", base)
            # By its place in another level, where the catalogue has it under another name.
            known = level and at_place.get((f"level_{level[1]}" if level[1] != "99" else "frontbin", int(base[-8:], 16)))
            if known and {(prog, at), ("main", at)} & places.get(known, set()):
                continue
            if at == int(base[-8:], 16) and (not level or prog == f"level_{level[1]}"):
                continue
            new = at_place.get((prog, at)) or at_place.get(("main", at)) or f"func_{at:08X}"
        elif at == int(base[-8:], 16):
            continue
        else:
            level = re.match(r"D_L(\d\d)_", base)
            new = f"{base.split('_')[0]}_{f'L{prog[-2:]}_' if level and prog.startswith('level_') else ''}{at:08X}"
        out[said[0]] = new
    return out


def measured(source: Path, names: dict[str, list]) -> tuple[list[tuple[str, str, str]], list[tuple[str, str, str]]]:
    """(file, name, PAL's name) of the names whose C does not state where they are: src/pal's on PAL's disc, and
    src/'s that are elsewhere on NTSC-U's own disc already. And those last with NTSC-U's name."""
    tables = {v: (read_map(source / f"config/{v}/map.tsv"), *named_places(source, v)) for v in ("us", "pal")}
    pal, us = {}, {}
    for key, used in names.items():
        file, function = key.split("\t")
        homes = {v: tables[v][0][file, function][0][0] for v in tables if tables[v][0].get((file, function))}
        found = {v: said_elsewhere(v, home, used, *tables[v][1:]) for v, home in homes.items()}
        if file.startswith("src/pal/"):
            pal.update({(file, name): new for name, new in found.get("pal", {}).items()})
            continue
        for name, new in found.get("us", {}).items():
            us[file, name] = new
            there = found.get("pal", {}).get(name)
            if there:
                pal[file, name] = there
    return ([(file, name, new) for (file, name), new in sorted(pal.items())],
            [(file, name, new) for (file, name), new in sorted(us.items())])


def level_functions(source: Path, version: str) -> dict[str, dict[int, tuple[int, str]]]:
    """program -> {address: (size, the code's print)} of the levels' functions (config/<version>/functions.tsv)."""
    out: dict = collections.defaultdict(dict)
    for line in (source / f"config/{version}/functions.tsv").read_text().splitlines():
        f = line.split("\t")
        if len(f) > 6 and f[0].startswith("func"):
            for place in f[6].split(","):
                if ":" in place:
                    out[f"level_{place[:2]}"][int(place[3:], 16)] = (int(f[2]), f[3])
    return out


def apart(rows: list[tuple], us: dict, pal: dict) -> list[tuple]:
    """ROWS with two functions of a level that came to one place told apart. Functions of equal code (a getter, a wrapper)
    are one match to the decompilation, whose place is another copy's. Such a function lies as far on as the ones around
    it, when a function of the same code is there. A place it gets can be one another was wrongly given: again, until
    nothing moves."""
    for _ in range(20):
        found = apart_once(rows, us, pal)
        if found == rows:
            break
        rows = found
    return rows


def apart_once(rows: list[tuple], us: dict, pal: dict) -> list[tuple]:
    out = []
    for program in dict.fromkeys(row[0] for row in rows):
        own = sorted(row for row in rows if row[0] == program)
        at = {a: a + row[3] for row in own for a in us.get(program, ()) if row[1] <= a <= row[2]}
        times = collections.Counter(at.values())
        sure = sorted(a for a, to in at.items() if times[to] == 1 and us[program][a][0] > 28)
        for a in sorted(a for a, to in at.items() if times[to] > 1):
            i = bisect.bisect(sure, a)
            near = {at[b] - b for b in sure[max(0, i - 1):i + 1]}
            fits = {shift for shift in near if pal[program].get(a + shift) == us[program][a]}
            if len(fits) != 1 or fits == {at[a] - a}:
                continue
            split = []
            for row in own:
                _, first, last, shift, count = row
                split += [row] if not first <= a <= last else [
                    (program, x, y, shift, count) for x, y in ((first, a - 4), (a + 4, last)) if x <= y and first != last]
            own = sorted([*split, (program, a, a, *fits, 1)])
        out += own
    return out


def generate(source: Path, jobs: int, direct: set | None = None) -> tuple[dict[str, str], list, list]:
    """Return the three tables and the conflicting rows. Optionally retain the direct relocation pairs before inference."""
    encrypted = {line.split("\t")[0] for v in ("us", "pal") for line in
                 (source / f"config/{v}/dnas_blocks.tsv").read_text().splitlines() if line.startswith("func_")}
    keys = sorted({k for v in ("us", "pal") for k in read_map(source / f"config/{v}/map.tsv")
                   if k[1].split("__")[0] not in encrypted})
    pairs: dict = collections.defaultdict(lambda: collections.defaultdict(collections.Counter))
    names = {}
    missing = []

    def read():
        if jobs == 1:
            _start(str(source))
            yield from map(one, keys)
        else:
            with ProcessPoolExecutor(jobs, initializer=_start, initargs=(str(source),)) as pool:
                yield from pool.map(one, keys, chunksize=100)

    for key, found, used in read():
        for prog, a, b in found:
            if 0x100000 <= a < 0x2000000:
                pairs[prog][a][b] += 1
        if used:
            names["\t".join(key)] = used
        elif not found:
            missing.append(key)
    if direct is not None:
        direct.update((prog, a, b) for prog, table in pairs.items() for a, seen in table.items() for b in seen)
    follow_pointers(source, pairs)
    for prog, a, b in follow_copies(source, {(prog, a): best_of(seen) for prog, table in pairs.items() for a, seen in table.items()}):
        pairs[prog][a][b] += 1
    rows, conflicts = runs(pairs)
    rows = apart(rows, level_functions(source, "us"), level_functions(source, "pal"))
    out = {}
    out["addresses.tsv"] = (
        f"# NTSC-U's addresses of each program, first and last, how far on PAL has them, and how many fields prove it. Written by {ME}.\n"
        + "".join(f"{p}\t{a:08X}\t{b:08X}\t{'-' if shift < 0 else ''}0x{abs(shift):X}\t{n}\n" for p, a, b, shift, n in rows))
    out["twins.tsv"] = (
        f"# Functions whose code differs and that no field pairs, by their order between two that are: NTSC-U's and PAL's, and how alike. Written by {ME}.\n"
        + "".join(f"{p}\t{a:08X}\t{b:08X}\t{like:.2f}\n" for p, a, b, like in twins(source, pairs)))
    elsewhere, of_us = measured(source, names)
    # The checkout's objects are named as its files are now; the table has the files by their addresses.
    first = rac4_view.first_paths(source) if rac4_view.has_names(source) else {}
    elsewhere = sorted((first.get(file, file), name, new) for file, name, new in elsewhere)
    out["measured_names.tsv"] = (
        f"# What a name of the C is on PAL's disc: src/pal's that state another address, and src/'s that do on NTSC-U's disc too. Written by {ME}.\n"
        + "".join("\t".join(row) + "\n" for row in elsewhere))
    print(f"{len(keys)} functions, {len(missing)} without a field or an object, {sum(len(t) for t in pairs.values())} addresses, "
          f"{len(rows)} runs, {len(conflicts)} with fields that disagree", file=sys.stderr)
    return out, conflicts, of_us


def main(argv: list[str] | None = None) -> int:
    """Read both discs' programs and write the tables."""
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--source", type=Path, required=True, help="a built checkout of rac4-decomp")
    ap.add_argument("--out", type=Path, required=True, help="the folder the findings go to")
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--conflicts", action="store_true", help="print the addresses whose fields disagree")
    args = ap.parse_args(argv)
    out, conflicts, of_us = generate(args.source, args.jobs)
    args.out.mkdir(parents=True, exist_ok=True)
    for file, text in out.items():
        (args.out / file).write_text(text)
    if args.conflicts:
        for row in of_us:
            print("NTSC-U:", *row)
    if args.conflicts:
        for prog, a, seen in conflicts:
            print(prog, f"{a:08X}", ", ".join(f"{b:08X} ({n})" for b, n in seen.most_common()))
    return 0


if __name__ == "__main__":
    sys.exit(main())
