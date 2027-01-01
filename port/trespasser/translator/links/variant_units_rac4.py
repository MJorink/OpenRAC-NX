#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""C for the wrappers tables/split_places.tsv parts (copy_tables_rac4.py): hand/units.tsv.

The decompilation has one C file for a wrapper and all its copies, and the catalogue one name; the
copies that call another function than the name's own are functions of their own here, as Up Your
Arsenal's hand/units.tsv has them. What each calls is read from its own code on the disc:

- a wrapper that only hands its registers on takes its callee's parameters and gives back its result;
- any other is the decompilation's file of the function it was parted from, with the callees and the
  globals its own code names (hostgen.py read_table_of_c: `#include "FILE" OLD=NEW ...`).

The signatures come from hostgen's own output (game_protos.h of a run with the disc). A variant
this cannot write is listed: it needs C by hand, in hand/variants.tsv's form (the same columns; its rows win).

    python3 port/trespasser/translator/links/variant_units_rac4.py --source games/rac4/decomp \\
        --game port/game/rac4-ntsc/hostgen.json --gen <hostgen's output>
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.csource import rac4_view  # noqa: E402
from translator.links.copy_tables_rac4 import MAIN, Programs, callees  # noqa: E402
from translator.links.copycalls import formed, jal_target, words  # noqa: E402

NAME = "port/trespasser/translator/links/variant_units_rac4.py"
TYPES = {"gaddr": "s32", "int": "s32", "unsigned int": "u32", "float": "f32", "void": "void", "long long": "s64",
         "unsigned long long": "u64", "__int128": "variant_q", "unsigned __int128": "variant_q", "double": "f64",
         "short": "s16", "unsigned short": "u16", "signed char": "s8", "unsigned char": "u8", "char": "s8"}
QUAD = "typedef int variant_q __attribute__((mode(TI))); "


def protos(header: Path) -> dict[str, tuple[str, list[str]]]:
    """name -> (result, parameter types) of the functions hostgen translated."""
    out = {}
    for line in header.read_text(encoding="utf-8", errors="replace").splitlines():
        m = re.match(r"\s*(?:extern )?([\w ]+?) (func_\w+)\((.*)\);", line)
        if m:
            params = [] if m[3].strip() in ("", "void") else [re.sub(r" ?\ba\d+$", "", p.strip()) for p in m[3].split(",")]
            out[m[2]] = (m[1].strip(), params)
    return out


def frame(w: int) -> bool:
    """Whether a word only makes or takes down the frame a wrapper keeps $ra in."""
    return w == 0 or w >> 16 == 0x27BD or w >> 16 in (0xFFBF, 0xDFBF, 0xAFBF, 0x8FBF) or w == 0x03E00008


def forwards(code: tuple[int, ...]) -> bool:
    """Whether the code is one call with the caller's own registers, and nothing else."""
    calls = [w for w in code if w >> 26 in (2, 3)]
    return len(calls) == 1 and all(frame(w) for w in code if w is not calls[0])


class Units:
    """The variants' C."""

    def __init__(self, source: Path, config: dict, tables: Path, gen: Path):
        self.programs, self.protos = Programs(source), protos(gen / "game_protos.h")
        self.low, self.high = config["relocate"]
        self.gp = int(config["asm"]["gp"], 0)
        self.source = source
        self.view = rac4_view.paths(source)
        self.sizes = {name: size for name, size, _ in self.programs.table}
        self.files = {}
        for line in (source / "config/us/map.tsv").read_text(encoding="utf-8").splitlines():
            cols = line.split("\t")
            if not line.startswith("#") and cols[2] == "match":
                self.files.setdefault(cols[0], cols[1])
        self.variants, self.names = {}, dict(self.programs.names)
        for line in (tables / "split_places.tsv").read_text(encoding="utf-8").splitlines():
            if not line.startswith("#"):
                parent, name, places = line.split("\t")[:3]
                self.variants[name] = (parent, [(int(p[:2]), int(p[3:], 16)) for p in places.split(",")])
                self.names.update(dict.fromkeys(self.variants[name][1], name))
        self.problems: list[str] = []
        self.written: set[str] = set()

    def callee(self, program: int, address: int) -> str:
        """The function at ADDRESS of PROGRAM, a variant by its own name."""
        return self.names.get((program, address)) or self.programs.name(program, address)

    def home(self, name: str) -> tuple[int, int]:
        """Where a function's own name says it is."""
        return (int(name[6:8]), int(name[9:17], 16)) if name.startswith("func_L") else (MAIN, int(name[5:13], 16))

    def signature(self, name: str, seen: tuple = ()) -> tuple[str, list[str]] | None:
        """A function's result and parameters; those of a variant that hands its registers on are its callee's."""
        if name not in self.variants or name in seen:
            return self.protos.get(name)
        parent, places = self.variants[name]
        code = words(self.programs.code[places[0][0]], places[0][1], self.sizes[parent])
        if not forwards(code):
            return self.protos.get(parent)
        target = next(t for t in map(jal_target, code) if t is not None) if any(w >> 26 == 3 for w in code) else \
            next((w & 0x3FFFFFF) << 2 for w in code if w >> 26 == 2)
        called = self.callee(places[0][0], target)
        return self.protos.get(parent) if called == name else self.signature(called, (*seen, name))

    def forward(self, name: str, callee: str) -> str | None:
        """The C of a wrapper that hands its registers on to CALLEE."""
        found = self.signature(name)
        if found is None or any(t not in TYPES for t in (found[0], *found[1])):
            return None
        result, params = TYPES[found[0]], [TYPES[t] for t in found[1]]
        types = ", ".join(params) or "void"
        named = ", ".join(f"{t} a{i}" for i, t in enumerate(params)) or "void"
        call = f"{callee}({', '.join(f'a{i}' for i in range(len(params)))});"
        quad = QUAD if "variant_q" in (result, *params) else ""
        return f"{quad}extern {result} {callee}({types}); {result} {name}({named}) {{ {'' if result == 'void' else 'return '}{call} }}"

    def body(self, name: str, parent: str, place: tuple[int, int], code: tuple[int, ...]) -> str | None:
        """The row of a variant with a body: its parent's file under the names its own code forms."""
        home = self.home(parent)
        own = words(self.programs.code[home[0]], home[1], self.sizes[parent])
        file = self.files.get(parent)
        if own is None or file is None:
            return None
        text = (self.source / file).read_text(encoding="utf-8", errors="replace")
        renames = {parent: name}
        # Use the same calls that split this wrapper. Its final call can be a
        # jump out of the function, e.g. level 0's allocator at 005333A0.
        for theirs, mine in zip(callees(home[1], own), callees(place[1], code), strict=True):
            old, new = self.callee(home[0], theirs), self.callee(place[0], mine)
            # A level's file can name its own functions by the address alone.
            old = next((s for s in (old, f"func_{theirs:08X}", f"func_L{max(home[0], 0):02d}_{theirs:08X}")
                        if re.search(rf"\b{s}\b", text)), old)
            if renames.setdefault(old, new) != new:
                self.problems.append(f"{name}: {old} is both {renames[old]} and {new}")
                return None
        a, b = formed(own, self.gp), formed(code, self.gp)
        for i, old in a.items():
            new = b.get(i)
            if new is None or old == new:
                continue
            # D_0022176C, D_22176C, or the array a macro of that name reads, D_22176C_.
            spelled = sorted(set(re.findall(rf"\bD_(?:L{max(home[0], 0):02d}_)?0*{old:X}_?\b", text)), key=len, reverse=True)
            if not spelled:
                self.problems.append(f"{name}: {parent} forms 0x{old:08X}, here 0x{new:08X}, under no name its C has")
                continue
            renames[spelled[0]] = f"D_L{place[0]:02d}_{new:08X}" + "_" * spelled[0].endswith("_")
        missing = [old for old in renames if not re.search(rf"\b{old}\b", text)]
        if missing:
            self.problems.append(f"{name}: {file} does not name {', '.join(missing)}")
            return None
        view = self.view.get(file, file)
        path = "../" + view.removeprefix("src/")  # from src/port_own/ (hostgen.py own_unit_texts)
        return f'#include "{path}" ' + " ".join(f"{a}={b}" for a, b in renames.items() if a != b)

    def rows(self) -> list[str]:
        """Every variant's row."""
        out = []
        for name, (parent, places) in sorted(self.variants.items()):
            if name in self.files:  # the decompilation has a file of it
                self.written.add(name)
                continue
            level, at = places[0]
            size = self.sizes.get(parent)
            code = words(self.programs.code[level], at, size) if size and level in self.programs.code else None
            if code is None:
                self.problems.append(f"{name}: no code at {level:02d}:{at:08X}")
                continue
            if forwards(code):
                target = next((w & 0x3FFFFFF) << 2 for w in code if w >> 26 in (2, 3))
                callee = self.callee(level, target)
                text = self.forward(name, callee)
                if text is None:
                    self.problems.append(f"{name}: no signature for {callee}")
            else:
                text = self.body(name, parent, places[0], code)
            if text:
                out.append(f"{name}\t{text}")
        return out


def main() -> int:
    """Writes hand/units.tsv beside the game's hostgen.json."""
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--source", type=Path, required=True)
    ap.add_argument("--game", type=Path, required=True, help="the game's hostgen.json")
    ap.add_argument("--gen", type=Path, required=True, help="hostgen's output, for the signatures")
    args = ap.parse_args()
    with rac4_view.by_address(args.source.resolve()) as source:
        units = Units(source, json.loads(args.game.read_text()), args.game.parent / "tables", args.gen)
        rows = units.rows()
    by_hand = args.game.parent / "hand/variants.tsv"
    kept = [r for r in by_hand.read_text(encoding="utf-8").splitlines() if r and not r.startswith("#")] if by_hand.is_file() else []
    names = {r.split("\t")[0] for r in kept}
    rows = sorted(kept + [r for r in rows if r.split("\t")[0] not in names])
    (args.game.parent / "hand/units.tsv").write_text(
        "# The port's own C for the wrappers tables/split_places.tsv parts, each by the function its own jal reaches\n"
        f"# (hostgen.json \"own_units\") -- {NAME}; those written by hand are hand/variants.tsv's\n"
        "# name\tthe function itself, or the decompilation's file of the one it was parted from, OLD=NEW names\n"
        + "".join(r + "\n" for r in rows), encoding="utf-8")
    left = [p for p in units.problems if p.split(":")[0] not in names]
    print(f"units: {len(rows)} of {len(units.variants)} variants ({len(units.written)} have a file)", *left, sep="\n", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
