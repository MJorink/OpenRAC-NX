# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Up Your Arsenal's rooms past 8 players on NTSC-U: rac3-pal's mp/wide.json and mp/wide_c.tsv in NTSC-U's
places and names (release_carry_rac3.py writes them; rac3_wide_pairs.py proves them on both discs).

rac3-pal's wide.json names the instructions of PAL's multiplayer programs that index an 8-wide table. Each is
in a function, whose twin on NTSC-U and its place in each program rac3-decomp's map and catalogues give.
release/wide_pairs.json says of each such function whether NTSC-U's code is the same (each site is then as far
into it), or where each of its sites is, and gives the twins the map does not have. A function it does not name,
or a site it has no place for, is an error here: nothing is carried on a guess.

What is read by hand is in release.json's "wide":

    twins   PAL's function: {"is": NTSC-U's, "why"}, for one neither the map nor the same code pairs
    sites   PAL's function: {"why", "sites": {NTSC-U's offset: what}}, all of its sites, for code of NTSC-U's own
    c       PAL's function: {"why", "rows": [[edit, expression], ...]}, its rows of wide_c.tsv, for C of its own
"""
from __future__ import annotations

import bisect
import importlib.util
import json
import re
from collections import defaultdict
from pathlib import Path

from openrac_common import tables

# A name of an address; what follows an underscore (D_001D5A1C_sda) stays, as the release view leaves it.
NAME = re.compile(r"\b(?:D|func)_(?:L\d\d_)?[0-9A-F]{8}(?![0-9A-Za-z])")
HOST_ADDRESS = re.compile(r"#define RAC3_([ML])ADDR_(\w+)u (0x[0-9A-F]+|0)u\b")


def checker(primary: Path):
    """rac3-pal's mp/wide.py, which reads the tables in host/mp_wide.c."""
    spec = importlib.util.spec_from_file_location("rac3_wide", primary / "mp/wide.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def host_addresses(header: str) -> dict[str, int]:
    """What the release's rac3_addresses.h has: "0x001A5CD0" (RAC3_MADDR) and "39_0x0024CE20" (RAC3_LADDR)."""
    return {m[2]: int(m[3], 16) for m in HOST_ADDRESS.finditer(header)}


class Places:
    """PAL's functions with sites, and where NTSC-U has each."""

    def __init__(self, source: Path, mp, own_maps: dict[int, int], twins: dict[str, str]):
        self.mp, self.own_maps, self.twins = mp, own_maps, twins
        # program -> its functions in order: address, bytes, name (-1: the executable)
        self.pal: dict[int, list[tuple[int, int, str]]] = defaultdict(list)
        self.us: dict[str, tuple[int, dict[int, int]]] = {}
        self.us_name: dict[tuple[int, int], str] = {}
        for name, _kind, size, _a, _b, _c, places in tables.read_tsv(source / "config/levels/functions.tsv"):
            for level, address in self._places(places).items():
                self.pal[level].append((address, int(size), name))
        for program, _section, address, size, *_ in tables.read_tsv(source / "config/inventory.tsv"):
            if program == "mp_core":
                self.pal[-1].append((int(address, 16), int(size), f"func_{int(address, 16):08X}"))
        for name, _kind, size, _a, _b, _c, places in tables.read_tsv(source / "config/us/levels/functions.tsv"):
            self.us[name] = (int(size), self._places(places))
            for level, address in self.us[name][1].items():
                self.us_name[level, address] = name
        for program, _section, address, size, *_ in tables.read_tsv(source / "config/us/inventory.tsv"):
            if program == "mp_core":
                self.us[f"func_{int(address, 16):08X}"] = (int(size), {-1: int(address, 16)})
        for rows in self.pal.values():
            rows.sort()

    @staticmethod
    def _places(text: str) -> dict[int, int]:
        out = {}
        for item in text.split(","):
            level, _, address = item.partition(":")
            if address and level.isdigit():
                out[int(level)] = int(address, 16)
        return out

    def functions(self, sites: dict) -> dict[int, dict[tuple[int, int, str], dict[int, str]]]:
        """wide.json's sites by PAL program and function (address, bytes, name): offset -> what."""
        out: dict = {}
        for program, rows in sites.items():
            level = -1 if program == "core" else int(program)
            functions = self.pal[level]
            starts = [f[0] for f in functions]
            for address, what in rows.items():
                pc = int(address, 16)
                k = bisect.bisect_right(starts, pc) - 1
                if k < 0 or pc >= functions[k][0] + functions[k][1]:
                    raise SystemExit(f"wide.json: {program} {address} is in no function of the catalogue")
                out.setdefault(level, {}).setdefault(functions[k], {})[pc - functions[k][0]] = what
        return out

    def programs(self, level: int) -> list[int]:
        """NTSC-U's programs with PAL's functions of LEVEL: the same, and its split-screen build."""
        return [level, *(us for us, pal in self.own_maps.items() if pal == level)]

    def place(self, level: int, address: int, name: str, us_level: int) -> int | None:
        """Where NTSC-U's program US_LEVEL has PAL's function at ADDRESS of program LEVEL."""
        if level == -1:
            twin = self.mp.functions.get(name)
            return int(twin[5:13], 16) if twin else None
        if name in self.twins:
            return self.us.get(self.twins[name], (0, {}))[1].get(us_level)
        if us_level != level:
            return self.mp.us_places.get((level, address), {}).get(us_level)
        return self.mp.levels.get(level, {}).get(address)


def number(offset: str) -> int:
    return int(offset.lstrip("+"), 16)


def carry(source: Path, primary: Path, mp, own_maps: dict[int, int], hand: dict, pairs: dict, names: dict[str, str],
          header: str) -> tuple[dict, str, list[str]]:
    """NTSC-U's wide.json (its table) and wide_c.tsv (its text), and what of them could not be carried.
    HAND: release.json's "wide"; PAIRS: wide_pairs.json; NAMES: PAL's names of globals and functions ->
    NTSC-U's (mp/release_names.json); HEADER: the text of the release's rac3_addresses.h."""
    wide = json.loads((primary / "mp/wide.json").read_text(encoding="utf-8"))
    found = pairs.get("functions", {})
    places = Places(source, mp, own_maps, {k: v["is"] for k, v in found.items() if v.get("twin")})
    module = checker(primary)
    left: list[str] = []
    out = {**wide, "comment": ["Written by port/trespasser/translator/match/release_carry_rac3.py from rac3-pal's mp/wide.json: do not edit.",
                               "NTSC-U's instructions, each proven on both discs (release/wide_pairs.json)."],
           "source": "../../rac3-pal/host/mp_wide.c", **module.storage(host_addresses(header), own_maps)}
    sites: dict[str, dict[str, str]] = {}
    twins: dict[str, list[str]] = defaultdict(list)
    for level, functions in places.functions(wide["sites"]).items():
        for (address, _size, name), rows in functions.items():
            pair = found.get(name)
            if pair is None:
                left.append(f"{name}: not in release/wide_pairs.json (rac3_wide_pairs.py)")
                continue
            own = hand.get("sites", {}).get(name)
            if own:
                moved = {number(at): what for at, what in own["sites"].items()}
            elif "sites" in pair:
                moved = {}
                for at, what in rows.items():
                    if (to := pair["sites"].get(f"+0x{at:X}")) is None:
                        left.append(f"{name}+0x{at:X}: no place in NTSC-U's code (rac3_wide_pairs.py)")
                    else:
                        moved[number(to)] = what
            else:
                moved = rows
            for us_level in places.programs(level):
                start = places.place(level, address, name, us_level)
                if start is None:
                    left.append(f"{name}: no place in NTSC-U's program {us_level}")
                    continue
                twin = f"func_{start:08X}" if level == -1 else places.us_name[us_level, start]
                if twin not in twins[name]:
                    twins[name].append(twin)
                program = sites.setdefault("core" if us_level == -1 else str(us_level), {})
                program.update({f"{start + at:08X}": what for at, what in moved.items()})
    out["sites"] = {program: dict(sorted(sites[program].items()))
                    for program in sorted(sites, key=lambda p: -1 if p == "core" else int(p))}

    def in_release(text: str) -> str:
        # (A level's global keeps PAL's spelling in the release view, with NTSC-U's address.)
        return NAME.sub(lambda m: (mp.function(m[0]) if m[0].startswith("func") else None) or names.get(m[0], m[0]), text)
    lines = ["# Written by port/trespasser/translator/match/release_carry_rac3.py from rac3-pal's table, in NTSC-U's names; do not edit.",
             "# function, edit, expression (rac3-pal/mp/wide_c.tsv)."]
    written = set()
    for name, edit, expression in (row[:3] for row in tables.read_tsv(primary / "mp/wide_c.tsv")):
        if name not in twins:
            left.append(f"wide_c.tsv: {name} has no NTSC-U twin with sites")
            continue
        own = hand.get("c", {}).get(name)
        if own and name in written:
            continue
        written.add(name)
        for edit, expression in own["rows"] if own else [[edit, in_release(expression)]]:
            lines += [f"{twin}\t{edit}\t{expression}" for twin in twins[name]]
    # C of NTSC-U's own can need a row where PAL's needs none.
    for name, own in hand.get("c", {}).items():
        if name not in written:
            lines += [f"{twin}\t{edit}\t{expression}" for edit, expression in own["rows"] for twin in twins[name]]
    return out, "\n".join(lines) + "\n", left
