#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Searches the translated C for tables with room for two heroes only, in the campaign with three and four.

    coop_rows.py GEN --allow port/game/rac4-ntsc/checks/coop_rows_allow.tsv [--program 2 ...]

GEN is hostgen's output. In the functions of the executable and of the campaign's programs, an address of the game's data plus
an index that may be a hero's or a page's number (a parameter, the HUD's current page, or what player_rows.py follows) times a
row's bytes is looked at:

  two    another thing the C names stands where the third or fourth row would be
  twin   the levels' own C reaches a table by the row's bytes of one that the port made wider (WIDENED). The levels' C names
         few neighbours, and such a copy of a function is easily left behind

An index that does not come from a parameter or from those is not seen, and neither is one kept in an object.

Each place found has a row in the "allow" table, with the reason why it needs nothing: FUNCTION, KIND, TABLE, REASON. A place
without a row fails the check, and so does a row without a place.
"""
from __future__ import annotations

import argparse
import bisect
import re
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.checks import player_rows as pr  # noqa: E402

CAMPAIGN = (1, 2, 4, 5, 6, 7, 8, 10, 11, 13, 14, 15)
WIDENED = (0x50, 0x64)  # the bolts' panel and the pad's four weapons (rac4_campaign.py)
CURRENT_PAGE = "func_00505B20"
DATA = re.compile(r"(?:OPENRAC_L?DATA\((?:\d+, )?|openrac_data_in_copy\((?:\w+, )*)0x([0-9A-Fa-f]+)u?\)")
NAMED = re.compile(r"\b0x(00[1-4][0-9A-Fa-f]{5})u\b")
NUMBER = re.compile(r"(?:\(\w+\))*\(*(0x[0-9a-fA-F]+|\d+)u?\)*")


def sizes_of(text: str) -> dict[str, tuple[int, int]]:
    """The (bytes, alignment) of a unit's records."""
    known: dict[str, tuple[int, int]] = {}
    for kind, tag, members in pr.RECORD.findall(text):
        at = most = 0
        align = 1
        for line in members.split("\n"):
            m = pr.FIELD.match(line.strip())
            if not m:
                continue
            word = m[1].split()[-1].removeprefix("openrac_td_")
            size, own = known.get(word, (pr.SIZES.get(word, 4),) * 2)
            for n in re.findall(r"\[(\d*)\]", m[3]):
                size *= int(n or 0)
            start = 0 if kind == "union" else (at + own - 1) // own * own
            at, most, align = start + size, max(most, size), max(align, own)
        total = most if kind == "union" else at
        known[tag.removeprefix("openrac_td_")] = ((total + align - 1) // align * align, align)
    return known


def product(term: str, sizes: dict[str, tuple[int, int]]) -> tuple[list[str], int]:
    """What a product has besides numbers, and the product of those."""
    number, others, todo = 1, [], [term]
    while todo:
        e = pr.bare(todo.pop())
        parts = pr.split(e, ("*",))
        shifted = pr.split(e, ("<<",))
        if len(parts) > 1:
            todo += parts
        elif len(shifted) == 2 and (m := NUMBER.fullmatch(shifted[1].strip())):
            number <<= int(m[1], 0)
            todo.append(shifted[0])
        elif m := re.fullmatch(r"sizeof\((?:struct )?([\w ]+?)( ?\*)?\)", e):
            word = m[1].split()[-1].removeprefix("openrac_td_")
            number *= 4 if m[2] or word == "gaddr" else sizes.get(word, (pr.SIZES.get(word, 4),))[0]
        elif m := NUMBER.fullmatch(e):
            number *= int(m[1], 0)
        else:
            others.append(e)
    return others, number


def rows_of(function: pr.Function, sizes: dict[str, tuple[int, int]]) -> set[tuple[int, int]]:
    """The (table, bytes of a row) that a function reaches by a number that may be a hero's."""
    reader = pr.Reader(function, set(range(len(function.parameters))), frozenset({CURRENT_PAGE}))
    reader._variables()
    found = set()
    for e in reader._around(r"\+"):
        parts = pr.terms(e)
        tables = [a for a in map(reader.address, parts) if a]
        for part in parts if tables else ():
            if reader.address(part) is None:
                others, size = product(part, sizes)
                if len(others) == 1 and size >= 4 and reader.slot(others[0]):
                    found.add((tables[0], size))
    return found


def place_of(path: Path) -> str:
    """Whose addresses a unit's C has: the executable's, or those of the level its name says."""
    m = re.match(r"L\d+", path.stem)
    return m[0] if m else "exe"


def read(path: Path) -> tuple[str, set[int], list[tuple[str, int, int]]]:
    """A unit's place, the data it names, and its (function, table, bytes of a row)."""
    text = path.read_text(encoding="utf-8", errors="replace")
    sizes = sizes_of(text)
    named = {int(a, 16) for a in DATA.findall(text) + NAMED.findall(text)}
    kept = pr.GLOBAL, pr.WIDE
    pr.GLOBAL, pr.WIDE = DATA, re.compile(r"game_coop_(?!limit)\w+\(")
    try:
        return place_of(path), named, [(f.name, *row) for f in pr.read_unit(path, 2) for row in rows_of(f, sizes)]
    finally:
        pr.GLOBAL, pr.WIDE = kept


def places_of(units: list[tuple[str, set[int], list[tuple[str, int, int]]]]) -> dict[tuple[str, str, str], str]:
    """Every place found: (function, kind, table) -> the bytes of a row, and what stands in the way."""
    named: dict[str, set[int]] = {}
    for place, names, _ in units:
        named.setdefault(place, set()).update(names)
    order = {place: sorted(names) for place, names in named.items()}
    out = {}
    for place, _, rows in units:
        for name, table, size in rows:
            known = order[place]
            after = bisect.bisect_left(known, table + 2 * size)
            if after < len(known) and known[after] < table + 4 * size:
                out[name, "two", f"{table:08X}"] = f"rows of {size:#x}, {known[after]:08X} after"
            elif place != "exe" and size in WIDENED:
                out[name, "twin", f"{table:08X}"] = f"rows of {size:#x}"
    return out


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("gen", type=Path)
    ap.add_argument("--allow", type=Path, required=True)
    ap.add_argument("--program", type=int, action="append", help="a level's program (all of the campaign's)")
    ap.add_argument("--jobs", type=int, default=4)
    args = ap.parse_args(argv)
    paths = sorted({p for n in args.program or CAMPAIGN for p in pr.units_of(args.gen, n)})
    if not paths:
        ap.error(f"{args.gen} has no such program")
    with ProcessPoolExecutor(args.jobs) as pool:
        found = places_of(list(pool.map(read, paths, chunksize=32)))
    allow = pr.read_allow(args.allow)
    for place in sorted(found.keys() - allow.keys()):
        print(*place, found[place], sep="\t")
    for place in sorted(allow.keys() - found.keys()):
        print(*place, f"is in {args.allow.name}, but not in the C any more", sep="\t")
    wrong = len(found.keys() ^ allow.keys())
    print(f"coop_rows: {len(paths)} units, {len(found)} places, {wrong} not as {args.allow.name} has them", file=sys.stderr)
    return 1 if wrong else 0


if __name__ == "__main__":
    sys.exit(main())
