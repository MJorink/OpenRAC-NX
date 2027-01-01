#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""NTSC-U's places of the instructions rac3-pal's mp/wide.json names (rooms past 8 players), proven on both discs.

wide.json lists every instruction of PAL's multiplayer programs that indexes one of the game's 8-wide tables or
counts to eight players. For each function that has one, and for each program it is in (the executable, level 39,
the maps, and NTSC-U's own maps 54 and 55, the split-screen builds of 44 and 45), this finds NTSC-U's twin and checks:

- its code is PAL's, instruction for instruction, but for the numbers in them: a site is as far into it as PAL's;
  or, where NTSC-U's is code of its own, each site is in a run of at least RUN such instructions around it, or its
  function's sites are in release.json's "wide" "sites", read by hand;
- a site's instruction has PAL's own number, unless that is part of an address;
- wherever PAL's code forms an address in one of the tables (rac3-pal's host/mp_wide.c), NTSC-U's instruction there
  forms the address as far into the same table of NTSC-U's (release_wide.py), and the other way round: the tables
  are where the port says in every program, and each site indexes the one PAL's does;
- a site whose value is an array of the program's own (PROGRAM_ARRAY with an address) forms, in level 39, the address
  as far from that array as PAL's; the maps' are where the same instructions have them (OPENRAC_LDATA);
- NTSC-U's code outside those runs forms no address in a table, in any function of the programs: it has no site
  PAL does not have.

Writes port/game/rac3-ntsc/release/wide_pairs.json, for release_carry_rac3.py, which needs no disc. Run that before
(the tables' addresses are its rac3_addresses.h) and after.

    python3 port/trespasser/translator/match/rac3_wide_pairs.py --source games/rac3/decomp [--check]
"""
from __future__ import annotations

import argparse
import difflib
import json
import re
import sys
from collections import Counter, defaultdict
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.match import rac3_level_pairs as lp  # noqa: E402
from translator.match import rac3_mp_pairs as mpp  # noqa: E402
from translator.match import release_carry_rac3 as carry  # noqa: E402
from translator.match import release_wide  # noqa: E402

RUN = 9  # the least instructions of a run that places a site in code of NTSC-U's own
OUT = "release/wide_pairs.json"


def masked(words: list[int]) -> list[int]:
    return [mpp.mask(w) for w in words]


def runs(pal: list[int], us: list[int]) -> list[tuple[int, int, int]]:
    """The runs of the same instructions in both: PAL's first, NTSC-U's first, how many."""
    a, b = masked(pal), masked(us)
    if a == b:
        return [(0, 0, len(a))]
    return [(m.a, m.b, m.size) for m in difflib.SequenceMatcher(None, a, b, False).get_matching_blocks() if m.size >= RUN]


class Program:
    """One program of a disc: its words and its $gp."""

    def __init__(self, source: Path, version: str, level: int):
        folder = source / ("baserom/levels" if version == "pal" else "baserom/us/levels")
        self.gp = mpp.GP[version]
        self.segments = mpp.program(source, version)[0] if level == -1 else lp.elf_segments(lp.level_file(folder, level))

    def words(self, address: int, size: int) -> list[int]:
        found = lp.words(self.segments, address, size)
        if found is None:
            raise SystemExit(f"0x{address:08X}, {size} bytes: not in the program")
        return found

    def formed(self, code: list[int]) -> dict[int, int]:
        """Instruction -> the address it completes."""
        return {i: address for address, at in lp.formed(code, self.gp).items() for i in at}


def extents(storage: dict, level: int) -> list[tuple[int, int, str]]:
    """Where a program has each table: first byte, last and one, name (release_wide.py's or wide.json's)."""
    out = []
    own = storage["programs"].get(str(level), {})
    for name, row in storage["storage"].items():
        place, offset, stride, entries = row.split()
        if place == "settings" or place != "at" and place not in own:
            continue
        at = int(offset, 16) + (0 if place == "at" else int(own[place], 16))
        out.append((at, at + int(stride) * int(entries), name))
    return out


def table_of(tables: list[tuple[int, int, str]], address: int) -> tuple[str, int] | None:
    """The table an address is in, and how far."""
    return next(((name, address - at) for at, end, name in tables if at <= address < end), None)


def prove(label: str, pal: Program, us: Program, a: list[int], b: list[int], at: list[tuple[int, int, int]],
          pal_tables, us_tables, errors: list[str]) -> int:
    """Checks the numbers of the same instructions of both and the tables both form; returns the tables' addresses."""
    fa, fb, seen = pal.formed(a), us.formed(b), 0
    for i, j, n in at:
        for k in range(n):
            x, y = fa.get(i + k), fb.get(j + k)
            if x == y:
                continue  # one number on both discs: no address, all the tables have moved (a colour, 0x232323)
            left = table_of(pal_tables, x) if x is not None else None
            right = table_of(us_tables, y) if y is not None else None
            if left != right:
                errors.append(f"{label} +0x{4 * (i + k):X}: PAL forms {x and hex(x)} ({left}), NTSC-U "
                              f"{y and hex(y)} ({right})")
            seen += left is not None
    return seen


def arrays(primary: Path) -> dict[str, int]:
    """The arrays mp_wide.c moves whole: their names and their addresses in PAL's level 39."""
    text = (primary / "host/mp_wide.c").read_text(encoding="utf-8")
    return {name: int(at, 16) for name, at in
            re.findall(r"X\((\w+), PROGRAM_ARRAY, RAC3_LADDR\(39, 0x([0-9A-Fa-f]{8})u\)", text)}


def main(argv: list[str] | None = None) -> int:
    """Pairs and proves the sites, and writes wide_pairs.json; 1 when one has no place or no proof."""
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--source", type=Path, default=carry.PORT.parent / "games/rac3/decomp")
    ap.add_argument("--check", action="store_true", help="write nothing; 1 when the file is not what this writes")
    args = ap.parse_args(argv)
    source = args.source.resolve()
    release = json.loads((carry.RELEASE / "release/release.json").read_text(encoding="utf-8"))
    names = carry.Names(source, json.loads((carry.RELEASE / "release/release_names.json").read_text(encoding="utf-8")), release)
    mp = carry.MpNames(source, names, carry.mp_twins(release))
    hand = release.get("wide", {})
    wide = json.loads((carry.PRIMARY / "mp/wide.json").read_text(encoding="utf-8"))
    header = (carry.RELEASE / "host/rac3_addresses.h").read_text(encoding="utf-8")
    ours = release_wide.checker(carry.PRIMARY).storage(release_wide.host_addresses(header), carry.MP_OWN_MAPS)
    own_arrays, moves = arrays(carry.PRIMARY), release_wide.host_addresses(header)
    twins = {k: v["is"] for k, v in hand.get("twins", {}).items()}
    places = release_wide.Places(source, mp, carry.MP_OWN_MAPS, twins)
    sites = places.functions(wide["sites"])
    errors: list[str] = []
    found: dict[str, dict] = {}
    count: Counter = Counter()
    count_arrays: Counter = Counter()
    formed = 0
    for level in sorted(places.pal):
        if level != -1 and level < 39:
            continue
        pal = Program(source, "pal", level)
        pal_tables = extents(wide, level)
        functions = {f: masked(pal.words(f[0], f[1] & ~3)) for f in places.pal[level]
                     if lp.words(pal.segments, f[0], f[1] & ~3)}
        for us_level in places.programs(level):
            us = Program(source, "us", us_level)
            us_tables = extents(ours, us_level)
            own = [(at[us_level], size, name) for name, (size, at) in places.us.items() if us_level in at]
            by_code = defaultdict(list)
            for address, size, name in own:
                words = lp.words(us.segments, address, size & ~3)
                if words:
                    by_code[tuple(masked(words))].append(name)
            covered: dict[int, set[int]] = {}
            for function, code in functions.items():
                address, size, name = function
                rows = sites.get(level, {}).get(function, {})
                start = places.place(level, address, name, us_level)
                pair = found.setdefault(name, {}) if rows else {}
                if start is None:
                    # What the map does not pair: the one function with the same code.
                    same = by_code.get(tuple(code), [])
                    if len(same) != 1:
                        if rows:
                            errors.append(f"{name}: no twin in NTSC-U's program {us_level} ({len(same)} with its code)")
                        continue
                    start = places.us[same[0]][1][us_level]
                    if rows and pair.setdefault("is", same[0]) != same[0]:
                        errors.append(f"{name}: {pair['is']} and {same[0]}")
                    if rows:
                        pair["twin"] = "the only function of the program with the same instructions; rac3-decomp's map has no pair"
                elif rows and name in twins:
                    pair |= {"is": twins[name], "twin": hand["twins"][name]["why"]}
                twin = f"func_{start:08X}" if us_level == -1 else places.us_name[us_level, start]
                a, b = pal.words(address, size & ~3), us.words(start, places.us[twin][0] & ~3)
                at = runs(a, b)
                whole = at == [(0, 0, len(a))]
                covered[start] = {j + k for _, j, n in at for k in range(n)}
                label = f"{name} (NTSC-U {twin}, program {us_level})"
                formed += prove(label, pal, us, a, b, at, pal_tables, us_tables, errors)
                if not rows:
                    continue
                pair.setdefault("is", twin)
                read = hand.get("sites", {}).get(name)
                if read:
                    pair["code"] = "NTSC-U's own, read by hand (release.json)"
                    # Its code forms the addresses in the tables PAL's does.
                    both = [Counter(filter(None, (table_of(t, x) for x in p.formed(w).values())))
                            for p, w, t in ((pal, a, pal_tables), (us, b, us_tables))]
                    if both[0] != both[1]:
                        errors.append(f"{label}: PAL forms {dict(both[0])}, NTSC-U {dict(both[1])}")
                    covered[start] = set(range(len(b)))
                    count["by hand"] += len(read["sites"])
                    continue
                moved = {}
                fa, fb = pal.formed(a), us.formed(b)
                for offset in rows:
                    i = offset // 4
                    run = next(((x, y, n) for x, y, n in at if x <= i < x + n), None)
                    if run is None:
                        errors.append(f"{label} +0x{offset:X} {rows[offset]}: not in a run of the same instructions")
                        continue
                    j = run[1] + i - run[0]
                    table = rows[offset].split()[1] if rows[offset].startswith("value ") else ""
                    if table in own_arrays:
                        # The address, or its low half where the upper one is in a register.
                        x, y, bits = fa.get(i), fb.get(j), 0xFFFFFFFF
                        if x is None and y is None and a[i] >> 26 == b[j] >> 26 == 9 and a[i] >> 16 == b[j] >> 16:
                            x, y, bits = a[i], b[j], 0xFFFF
                        base = own_arrays[table]
                        moved_by = moves.get(f"39_0x{base:08X}", 0) - base
                        if x is None or y is None or us_level == 39 and (y - x - moved_by) & bits:
                            errors.append(f"{label} +0x{offset:X} {rows[offset]}: {a[i]:08X} is no address as far into "
                                          f"the array as NTSC-U's {b[j]:08X}")
                        count_arrays[table] += us_level == 39
                    elif (a[i] != b[j]) and not (i in fa and j in fb) and a[i] >> 26 not in (2, 3):
                        errors.append(f"{label} +0x{offset:X} {rows[offset]}: {a[i]:08X}, NTSC-U's {b[j]:08X}")
                    moved[f"+0x{offset:X}"] = f"+0x{4 * j:X}"
                count["the same code" if whole else "NTSC-U's own code"] += len(rows)
                if whole:
                    pair.setdefault("code", "the same")
                if not whole or "sites" in pair:
                    pair["code"] = (f"NTSC-U's own ({len(b) * 4} bytes, PAL's {len(a) * 4}): each site in a run of the "
                                    "same instructions")
                    if pair.setdefault("sites", moved) != moved:
                        errors.append(f"{label}: its sites are elsewhere than in another program")
            # NTSC-U's code no PAL code covers: does it touch a table?
            for address, size, name in own:
                words = lp.words(us.segments, address, size & ~3)
                if not words:
                    continue
                for i, target in us.formed(words).items():
                    table = table_of(us_tables, target)
                    if table and i not in covered.get(address, ()):
                        if address not in covered:
                            errors.append(f"NTSC-U's {name} (program {us_level}) +0x{4 * i:X} forms {table}: no PAL twin")
                        else:
                            errors.append(f"NTSC-U's {name} (program {us_level}) +0x{4 * i:X} forms {table} in code of its own")
    out = {"about": "PAL's multiplayer functions with sites in rac3-pal's mp/wide.json and NTSC-U's twins, whose "
                    "code is the same (a site is as far into it) or where each site is; written by "
                    "port/trespasser/translator/match/rac3_wide_pairs.py from both discs; do not edit.",
           "sites": dict(sorted(count.items())), "table_addresses": formed,
           "functions": dict(sorted(found.items()))}
    text = json.dumps(out, indent=1) + "\n"
    for error in errors:
        print(f"rac3_wide_pairs.py: {error}", file=sys.stderr)
    print(f"{OUT}: {len(found)} functions, sites {dict(count)}, {formed} addresses in the tables, {len(errors)} errors")
    print("  arrays of level 39: " + ", ".join(f"{k} {v}" for k, v in sorted(count_arrays.items())))
    for name in sorted(set(own_arrays) - set(count_arrays)):
        print(f"rac3_wide_pairs.py: no site has the array {name}", file=sys.stderr)
        errors.append(name)
    path = carry.RELEASE / OUT
    if args.check:
        return int(bool(errors) or not path.is_file() or path.read_text(encoding="utf-8") != text)
    path.write_text(text, encoding="utf-8", newline="\n")
    return int(bool(errors))


if __name__ == "__main__":
    sys.exit(main())
