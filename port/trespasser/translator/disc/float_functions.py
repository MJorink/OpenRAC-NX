#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""tables/ps2_float.tsv: the functions of a program that compute with floats, for hostgen.json "ps2_float".

The console's floats have no infinity and no NaN and cut every result toward zero. The host's differ
wherever a value has exponent 255, two results are compared or cut to an integer, or one goes
through a function every tick. Up Your Arsenal's port found the functions where it shows one by one, until
its list held most of the game's. Deadlocked names every function whose code on the disc has a float or VU0
instruction that computes, including cvt.w.s. The game's thread cuts an int to a float as the console does.
In the other direction openrac_f2i takes a double, so a positive EE number with exponent 255 can turn into a
host NaN before the conversion and saturate at the negative limit. openrac_ps2_ftoi reads the original bits.

The cost: 2.2 ns an operation (a 4x4 matrix multiply 0.24 us, an M-series core). The code's own density of float
operations, 0.12 an instruction with each vector lane counted, puts a console frame at 0.4 million at most: under
1 ms a tick, and none in the pictures drawn between ticks, which the port works out itself.

    python3 port/trespasser/translator/disc/float_functions.py --source games/rac4/decomp \\
        --game port/game/rac4-ntsc/hostgen.json --gen <hostgen's output>

GEN is hostgen's output of the whole game: its functions.c says which functions there are and where.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.links.copy_tables_rac4 import MAIN, Programs  # noqa: E402
from translator.links.copycalls import words  # noqa: E402

COP1, COP2, SINGLE = 0x11, 0x12, 16
# add, sub, mul, div, sqrt, rsqrt, adda, suba, mula, madd, msub, madda, msuba, max, min, and the comparisons but c.f
COMPUTES = {0, 1, 2, 3, 4, 22, 24, 25, 26, 28, 29, 30, 31, 40, 41, 50, 52, 54}
CVT_W = 36
NOTES = {
    "func_00414F48": "outsideBounds must reject exponent-255 coordinates before placing the object",
    "func_L01_00501078": "the two sign tests on the previous angles include negative exponent-255 values",
}


def computes(code: tuple[int, ...], *, conversions: bool = True) -> bool:
    """Whether code has an instruction whose result the EE's float rules decide."""
    for w in code:
        op, fmt = w >> 26, (w >> 21) & 31
        if op == COP1 and fmt == SINGLE and (w & 63 in COMPUTES or (conversions and w & 63 == CVT_W)):
            return True
        if op == COP2 and w >> 25 & 1 and w & 0x3F not in (0x38, 0x39):  # not vcallms, vcallmsr
            return True
    return False


def float_row(name: str, code: tuple[int, ...]) -> str:
    """Keep the reason on rows whose need for EE arithmetic is easy to miss."""
    reason = NOTES.get(name)
    if not computes(code, conversions=False):
        reason = "cvt.w.s saturates a positive exponent-255 value at INT_MAX"
    return f"{name}\t{reason}" if reason else name


def placed(gen: Path) -> dict[str, tuple[int, int]]:
    """Every function of functions.c -> (level, address), the main image's before a level's."""
    out, level = {}, None
    for line in (gen / "functions.c").read_text(encoding="utf-8").splitlines():
        if m := re.match(r"static const openrac_fn_entry k_(?:(exe)|overlay_(\d+))\[\]", line):
            level = MAIN if m[1] else int(m[2])
        elif "openrac_thunk_entry" in line:
            break
        elif level is not None and (m := re.match(r'\s*\{0x([0-9A-F]{8})u, .*"(\w+)"\}', line)):
            out.setdefault(m[2], (level, int(m[1], 16)))
    return out


def main() -> int:
    """Writes the table beside the game's hostgen.json."""
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--source", type=Path, required=True)
    ap.add_argument("--game", type=Path, required=True, help="the game's hostgen.json")
    ap.add_argument("--gen", type=Path, required=True, help="hostgen's output of the whole game")
    args = ap.parse_args()
    folder = args.game.parent
    programs = Programs(args.source)
    sizes = {place: size for _, size, places in programs.table for place in places}
    sizes.update({(MAIN, int(a, 16)): int(n) for p, _, a, n, *_ in
                  (line.split("\t") for line in (args.source / "config/us/inventory.tsv").read_text().splitlines()
                   if not line.startswith("#")) if p == "main"})
    libraries = json.loads(args.game.read_text())["libraries"]
    # What the port writes itself; one it only wraps or hooks runs the game's code too.
    host = {row[0] for line in (folder / libraries).read_text(encoding="utf-8").splitlines()
            if len(row := line.split("\t")) > 3 and row[3] not in ("wrap", "hook")}
    stubs = set(re.findall(r"^\S.*?\b(\w+)\([^;]*\) \{$", (args.gen / "stubs.c").read_text(encoding="utf-8"), re.M))
    names = []
    for name, (level, at) in sorted(placed(args.gen).items()):
        size = sizes.get((level, at), 0)
        code = words(programs.code[level], at, size) if size and level in programs.code else None
        if code and name not in host and name not in stubs and computes(code):
            names.append(float_row(name, code))
    (folder / "tables/ps2_float.tsv").write_text(
        "# Functions that compute with floats: by the EE's rules (hostgen.json \"ps2_float\") -- "
        "port/trespasser/translator/disc/float_functions.py\n" + "".join(f"{n}\n" for n in names), encoding="utf-8")
    print(f"ps2_float: {len(names)} functions", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
