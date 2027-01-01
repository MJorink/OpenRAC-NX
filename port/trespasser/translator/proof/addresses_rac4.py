#!/usr/bin/env python3
"""Whether each address the generated C of Deadlocked names is one the disc's code at the same place forms.

    addresses_rac4.py --gen GENERATED_C --source DECOMP

The match leaves addresses out, so C can name PAL's or another level's and still match; discgate.py sees that only in
the functions it can run. Here nothing runs: per file of the generated C, its addresses (a level's own, the
executable's, a copy's) against all that its functions' code can form there: any lui with any low half, and $gp's.
A line for each address without one: the C's file, the program, the address, the way to the next formed one above and
below. Close above, it is a table read from its end or a field; with nothing near, or only below, read the code.
"""
from __future__ import annotations

import argparse
import bisect
import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.links.copy_tables_rac4 import MAIN, Programs  # noqa: E402

GAME = Path(__file__).resolve().parents[3] / "game/rac4-ntsc/hostgen.json"
DEFINED = re.compile(r"^[a-zA-Z][^;{}=]*?\b(func_\w+)\([^;]*\)\s*\n\{", re.M)
NAMED = ((re.compile(r"OPENRAC_LDATA\((\d+), (0x[0-9A-Fa-f]+)u?\)"), None),
         (re.compile(r"OPENRAC_DATA\(()(0x[0-9A-Fa-f]+)u?\)"), MAIN),
         (re.compile(r"openrac_data_in_copy\((\d+), 0x[0-9A-Fa-f]+u, \d+u, openrac_self_, (0x[0-9A-Fa-f]+)u\)"), None))
LUI, ORI, GP = 0x0F, 0x0D, 28
LOW = frozenset((8, 9, ORI, 0x18, 0x19, 0x1A, 0x1B, 0x1E, 0x1F, *range(0x20, 0x30), 0x31, 0x36, 0x37, 0x39, 0x3E, 0x3F))


def can_form(code: tuple[int, ...], gp: int) -> set[int]:
    """Every address the code's halves can make, whichever belong together."""
    upper = {(w & 0xFFFF) << 16 for w in code if w >> 26 == LUI}
    out = set(upper)
    for w in code:
        if w >> 26 not in LOW:
            continue
        low = (w & 0xFFFF) - ((w & 0x8000) << 1)
        if w >> 21 & 31 == GP:
            out.add(gp + low)
        else:
            out |= {(u | w & 0xFFFF) if w >> 26 == ORI else u + low for u in upper}
    return out


def named(text: str) -> set[tuple[int, int]]:
    """The addresses a file names: the program and the address."""
    return {(int(program) if program else home, int(address, 16))
            for pattern, home in NAMED for program, address in pattern.findall(text)}


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--gen", type=Path, required=True)
    ap.add_argument("--source", type=Path, required=True, help="the decompilation with the disc's files")
    args = ap.parse_args()
    gp = int(json.loads(GAME.read_text(encoding="utf-8"))["asm"]["gp"], 16)
    programs = Programs(args.source)
    copies = {}
    for name, size, places in programs.table:
        found = programs.copies(name, size, places)
        copies[name] = found
        copies.update({(program, at): found for program, at, _ in found})

    def of(name: str) -> list:
        level = re.match(r"func_(?:L(\d\d)_)?([0-9A-F]{8})$", name)
        place = (int(level[1]) if level[1] else MAIN, int(level[2], 16)) if level else None
        return copies.get(place) or copies.get(name) or []

    good = 0
    odd = []
    for path in sorted(args.gen.rglob("*.c")):
        rel = path.relative_to(args.gen)
        if rel.parts[0] == "prep" or len(rel.parts) == 1:
            continue
        text = path.read_text(encoding="utf-8", errors="replace")
        code: dict[int, set[int]] = {}
        for name in set(DEFINED.findall(text)):
            for program, _, words in of(name):
                code.setdefault(program, set()).update(can_form(words, gp))
        for program, address in sorted(named(text)):
            if program not in code:
                continue
            if address in code[program]:
                good += 1
                continue
            formed = sorted(code[program])
            i = bisect.bisect_left(formed, address)
            odd.append((rel.as_posix(), program, f"{address:08X}", f"+{formed[i] - address:#x}" if i < len(formed) else "-",
                        f"-{address - formed[i - 1]:#x}" if i else "-"))
    for row in odd:
        print(*row, sep="\t")
    print(f"{good} addresses the disc's code forms, {len(odd)} to look at", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
