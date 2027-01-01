#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Deadlocked's PAL port (rac4-pal), written from NTSC-U's (rac4-ntsc is the primary release).

rac4-decomp holds both discs in one tree. src/ is named by NTSC-U's addresses, and most of it is PAL's code
too; src/pal/ is PAL's own C, named by PAL's addresses, where the code differs. Nothing of rac4-pal is
written by hand but release/release.json: this makes the rest from these tables:

- config/us/map.tsv and config/pal/map.tsv: which C is which disc's function, and where;
- config/<disc>/functions.tsv, frontend_pairs.tsv, inventory.tsv: every function's name and places (rac4_view.py);
- release/addresses.tsv, twins.tsv and measured_names.tsv: PAL's address of each address of NTSC-U's programs, and
  the names src/pal's C has for other addresses than they state, as the linker's fields of both discs prove them
  (version_relocs_rac4.py, which needs the discs);
- release/release.json (by hand): this disc's own keys, and what no field proves, each with its evidence.

It writes, in port/game/rac4-pal:

- release/release_names.json: the release table hostgen reads (release.py). "names": NTSC-U's names in PAL's.
  "names_in": the same for the files of one level, where a bare D_XXXXXXXX is that level's program's. "units":
  one file's. "own": the folders whose names are PAL's already (`__pal`, which keeps them apart from
  NTSC-U's, is dropped). "gone": definitions that are not this disc's code, or that src/ has already. A
  name PAL has nothing for gets release.DEAD's mark, so what reads it is a stub in hostgen's report;
- release/skip.txt: the files with nothing left in them;
- headers/: the maths library declarations in PAL names;
- hostgen.json, libraries.tsv, hand/names.tsv, hand/overrides.tsv: rac4-ntsc's, in PAL's names;
- tables/ps2_float.tsv: which functions compute with floats; tables/never_run.tsv: which without C nothing reaches;
- checks/*.tsv: what hostgen's guards let pass (assembly_allow, stub_allow, result_allow);
- mp/wide.json and mp/wide_c.tsv: the tables of rooms of 24, where PAL has them, and its functions' names;
- tables/unit_data.tsv: the globals a file defines under its own name, at PAL's addresses;
- host/rac4_names.tsv: the functions and the addresses of the shared host C and profile (release_host.py);
- release/release_carry.json: what the above rests on besides the same code, and what was left out.

    python3 port/trespasser/translator/match/release_rac4.py --source games/rac4/decomp [--check]
"""
from __future__ import annotations

import argparse
import bisect
import itertools
import json
import re
import sys
from collections import Counter, defaultdict
from functools import cache
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.csource import decomp_view  # noqa: E402
from translator.csource import rac4_view  # noqa: E402
from translator.catalogue import release  # noqa: E402
from translator.match import release_hand  # noqa: E402
from translator.match import release_host  # noqa: E402

PORT = Path(__file__).resolve().parents[3]
PRIMARY = PORT / "game/rac4-ntsc"
RELEASE = PORT / "game/rac4-pal"
ME = "port/trespasser/translator/match/release_rac4.py"

MAIN = -1
OWN = ("src/pal/", "include/pal/")
NAME = re.compile(r"(?<!\w)(func|D|jtbl)_(?:L(\d\d)_)?([0-9A-F]{8})(?![0-9A-Za-z])")
OWN_NAME = release.OWN_NAME
MEMORY = range(0x00100000, 0x02000000)   # where the programs and their data are
LOADER = range(0x00800000, 0x00900000)   # the disc's loader, which the port does not run
ADDRESS = release_host.ADDRESS


def rows(path: Path) -> list[list[str]]:
    return [line.split("\t") for line in path.read_text(encoding="utf-8").splitlines() if line.strip() and not line.startswith("#")]


def spelled(kind: str, level: int | None, address: int) -> str:
    return f"{kind}_{f'L{level:02d}_' if level is not None else ''}{address:08X}"


class Disc:
    """One disc's functions: the main program's by address, the levels' by their places, and what C each has."""

    def __init__(self, source: Path, version: str):
        self.main: dict[int, str] = {}
        for name, address, *_ in rows(source / rac4_view.EXECUTABLE.format(version)):
            self.main.setdefault(int(address, 16), name)
        self.places: dict[str, list[tuple[int, int]]] = {name: [(MAIN, at)] for at, name in self.main.items()}
        self.names: dict[tuple[int, int], str] = {}
        for name, _kind, _size, _print, _remnant, _levels, where in rows(source / rac4_view.CATALOGUE.format(version)):
            found = [(int(p[:2]), int(p[3:], 16)) for p in where.split(",")]
            self.places.setdefault(name, []).extend(found)
            self.names.update(dict.fromkeys(found, name))
        # (file, name) -> its catalogue name and first place, of the C that is this disc's code.
        self.c: dict[tuple[str, str], tuple[str, tuple[int, int]]] = {}
        moved = rac4_view.paths(source) if rac4_view.is_rac4(source) else {}
        for name, file, status, names, places, *_ in rows(source / f"config/{version}/map.tsv"):
            if status == "match" and places != "-" and not places.startswith("loader:"):
                program, _, at, _ = places.split(",")[0].split(":")
                place = program_number(program), int(at, 16)
                # (By the place: the map gives a few of the menus' functions frontbin's name alone.)
                self.c[moved.get(file, viewed(file)), rac4_view.own_name(name)] = (
                    self.name_at(*place) or rac4_view.own_name(names), place)

    def files(self) -> dict[str, str]:
        """The file of each function's C."""
        return {name: file for file, name in self.c}

    def name_at(self, program: int, address: int) -> str | None:
        """The function at ADDRESS of a program: the core's and the network code's are the main program's in each."""
        found = self.names.get((program, address)) if program != MAIN else None
        return found or (self.main.get(address) if program == MAIN or not moves(address) else None)


def program_number(name: str) -> int:
    return MAIN if name == "main" else rac4_view.FRONT_END if name == "frontbin" else int(name.removeprefix("level_"))


def viewed(file: str) -> str:
    """A file of rac4-decomp where rac4_view.py puts it."""
    file = re.sub(r"^(src/(?:pal/)?)overlays/(?:l(?=\d\d_))?", r"\1levels/", file)
    return re.sub(r"^(src/(?:pal/)?)frontbin/FB_", rf"\1levels/{rac4_view.FRONT_END}_front_end/L{rac4_view.FRONT_END}_", file)


def moves(address: int) -> bool:
    """Whether an address of NTSC-U's or PAL's memory is a level program's, not the core's or the network code's."""
    return 0x0021E180 <= address < 0x01E9A000


class Addresses:
    """release/addresses.tsv: PAL's address of an address of one of NTSC-U's programs."""

    def __init__(self, table: list[list[str]], by_hand: dict[str, dict], aligned: list[list[str]] = ()):
        # release/aligned.tsv, for what no run has.
        self.aligned: dict[int, list[tuple[int, int, int]]] = defaultdict(list)
        for program, first, last, shift, *_ in aligned:
            self.aligned[int(program)].append((int(first, 16), int(last, 16), int(shift, 0)))
        self.runs: dict[int, list[tuple[int, int, int]]] = defaultdict(list)
        for program, first, last, shift, *_ in table:
            if program == "loader":
                continue
            self.runs[program_number(program)].append((int(first, 16), int(last, 16), int(shift, 0)))
        for found in self.runs.values():
            found.sort()
        self.hand = {}
        for key, row in by_hand.items():
            if isinstance(row, dict):
                program, _, address = key.partition(":")
                self.hand[program_number(program), int(address, 16)] = int(row["is"], 16)

    def at(self, program: int, address: int) -> int | None:
        """PAL's address, or None between two runs that part."""
        if address not in MEMORY or address in LOADER:
            return address  # the hardware's, the scratchpad's, the loader's: the same on every disc
        if not moves(address):
            program = MAIN
        if (program, address) in self.hand:
            return self.hand[program, address]
        found = self.runs.get(program, [])
        i = bisect.bisect_right(found, (address, 1 << 40, 0)) - 1
        if i >= 0 and address <= found[i][1]:
            return address + found[i][2]
        near = self.aligned.get(program, [])
        i = bisect.bisect_right(near, (address, 1 << 40, 0)) - 1
        return address + near[i][2] if i >= 0 and address <= near[i][1] else None


    def between(self, program: int, address: int) -> int | None:
        """The same, and between two parting runs the way both its neighbours in aligned.tsv go, when it is one."""
        found = self.at(program, address)
        if found is not None:
            return found
        near = self.aligned.get(program, [])
        i = bisect.bisect_right(near, (address, 1 << 40, 0))
        if 0 < i < len(near) and near[i - 1][2] == near[i][2]:
            return address + near[i][2]
        return None


class Names:
    """NTSC-U's names in PAL's."""

    def __init__(self, us: Disc, pal: Disc, addresses: Addresses, twins: dict[str, str], by_order: dict | None = None,
                 programs: dict[int, int] | None = None):
        self.programs = programs or {}  # program.c's entries and boot text extent
        self.by_order: dict[tuple[int, int], int] = by_order or {}  # release/twins.tsv
        self.us, self.pal, self.addresses, self.twins = us, pal, addresses, twins
        # A US level file can name its own copy by address even when the catalogue
        # folds it into main. PAL may have split it back out (L00_005306A0).
        self.copies = {}
        for key, (_, place) in us.c.items():
            if key not in pal.c or key[1] in us.places or not key[1].startswith("func_L"):
                continue
            new, (level, at) = pal.c[key]
            if level == place[0] and at == addresses.at(*place):
                self.copies[place] = new
        self.evidence: Counter = Counter()
        self.absent: dict[str, str] = {}
        self.function = cache(self.function)
        self.datum = cache(self.datum)

    def function(self, name: str) -> str | None:
        """The PAL function that NAME is, by the places the discs' fields pair, or None."""
        if name in self.twins:
            self.evidence["function: by hand (release.json twins)"] += 1
            return self.twins[name]
        places = self.us.places.get(name)
        if places is None:
            # Not a catalogue name: an address of the level its name gives, where a function of another name is or none.
            _, level, digits = NAME.fullmatch(name).groups()
            program = int(level) if level else MAIN
            if (program, int(digits, 16)) in self.copies:
                return self.copies[program, int(digits, 16)]
            if named := self.us.name_at(program, int(digits, 16)):
                return self.function(named)
            at = self.addresses.at(program, int(digits, 16))
            return None if at is None else spelled("func", program if level else None, at)
        votes: Counter = Counter()
        for program, address in places:
            at = self.addresses.at(program, address)
            found = None if at is None else self.pal.name_at(program, at)
            if not found and (program, address) in self.by_order:
                found = self.pal.name_at(program, self.by_order[program, address])
            if found:
                # A place of its own name counts for more: its other copies can be folded with other functions.
                votes[found] += 1 + len(places) * ((program, address) == places[0])
        if not votes:
            return None
        self.evidence["function: at the same places" if len(votes) == 1 else "function: at most of its places"] += 1
        return votes.most_common(1)[0][0]

    def in_program(self, kind: str, program: int, address: int, bare: bool) -> str | None:
        """A bare or level name of ADDRESS in PROGRAM."""
        at = self.addresses.at(program, address)
        return None if at is None else spelled(kind, None if bare else program, at)

    def datum(self, word: str, program: int) -> str | None:
        """PAL's name of a datum (or jump table) as C of PROGRAM says it."""
        kind, level, digits = NAME.fullmatch(word).groups()
        return self.in_program(kind, int(level) if level else program, int(digits, 16), not level)

    def word(self, word: str, program: int) -> str:
        """PAL's spelling of any name NTSC-U's C of PROGRAM has; marked when PAL has nothing for it."""
        kind, level, digits = NAME.fullmatch(word).groups()
        if kind != "func":
            new = self.datum(word, program)
        elif word in self.us.places or level or program == MAIN:
            new = self.function(word)
        else:
            # A level's file says one of its own functions by the address alone.
            named = self.us.name_at(program, int(digits, 16))
            new = self.copies.get((program, int(digits, 16))) or (
                self.function(named) if named else self.in_program("func", program, int(digits, 16), True))
        return new or word.replace(f"{kind}_", f"{kind}_{release.DEAD}_", 1)


# A declaration of one line: a name nothing else in the file has is not read.
DECLARED = re.compile(r"^[ \t]*(?:extern\b[^;{}\n]*|[A-Za-z_][\w \t*]*\([^;{}\n]*\));[ \t]*$", re.M)


def own_tree(rel: str) -> bool:
    return rel.startswith(OWN)


def unit_program(rel: str) -> int:
    found = release.UNIT_LEVEL.search(rel)
    return int(found[1]) if found else MAIN


def in_assembly(view: Path) -> set[str]:
    """The functions rac4-decomp has as assembly in a C file (ASM_FUNC): there is no C of theirs to leave out, and
    hostgen reads the disc's own."""
    found = set()
    for path in (view / "src").rglob("*.c"):
        text = path.read_text(encoding="utf-8", errors="surrogateescape")
        if "ASM_FUNC(" in text:
            found.update(re.findall(r"\bASM_FUNC\(\s*(\w+)", text))
    return found


def at_60(us: Disc, pal: Disc, names: Names, assembly: set[str], own_c: set[str]) -> dict[tuple[str, str], str]:
    """The C of NTSC-U's that PAL's program runs in place of its own: (file, name) -> PAL's catalogue name.

    PAL's functions that are not NTSC-U's code are nearly all the same with the numbers of 50 frames a second, and
    the port runs 60 on every disc, from level data the discs share (PAL's C converts it as it reads it). So each
    of those is NTSC-U's, but for release.json's "own_c"."""
    shared = {name for key, (name, _) in pal.c.items() if not own_tree(key[0])}
    out, taken = {}, set()
    for key, (name, _) in sorted(us.c.items()):
        if own_tree(key[0]) or key in pal.c or key[1] in assembly:
            continue
        twin = names.function(name)
        if twin and twin not in shared and twin not in own_c and twin not in taken:
            taken.add(twin)
            out[key] = twin
    return out


def respect_twins(pal: Disc, twins: dict[str, str]) -> None:
    """A match to a neighbour does not supply C for the manually paired function.

    E.g. the map matches both US wait setters to PAL's second one. The name table
    sends the first to its true twin, so choose its C once, under the usual 60 Hz rule.
    """
    pal.c = {key: data for key, data in pal.c.items()
             if own_tree(key[0]) or key[1] not in twins or twins[key[1]] == data[0]}


def definitions(us: Disc, pal: Disc, assembly: set[str], ours: dict[tuple[str, str], str]
                ) -> tuple[dict[str, list[str]], list[str], dict[tuple[str, str], str]]:
    """The definitions left out, name -> files; the files with none left; and what stays: (file, name) -> PAL's
    catalogue name. src/'s C is taken where it is PAL's code and where OURS (at_60) says so, src/pal's for the rest."""
    gone, kept = defaultdict(list), {}
    shared = {key: name for key, (name, _) in pal.c.items() if not own_tree(key[0])}
    of_shared = set(shared.values()) | set(ours.values())
    every = {key for key in us.c if not own_tree(key[0])} | set(pal.c)
    files = defaultdict(list)
    taken: dict[str, tuple[str, str]] = {}
    for key in sorted(every):
        file, name = key
        here = pal.c.get(key) or ((ours[key], None) if key in ours else None)
        stays = here is not None
        if stays and own_tree(file):
            stays = here[0] not in of_shared and here[0] not in taken
            taken.setdefault(here[0], key)
        files[file].append(stays)
        if stays:
            kept[key] = here[0]
        elif name not in assembly:
            gone[name].append(file)
    empty = [file for file, found in sorted(files.items()) if not any(found)]
    return dict(gone), empty, kept


def own_functions(facts: dict) -> dict[str, str]:
    """PAL's functions that run their own C -> why (release.json "own_c")."""
    return {name: row["why"] for row in facts.get("own_c", []) for name in row["functions"]}


def unit_edits(facts: dict, kept: dict[tuple[str, str], str]) -> dict[str, list]:
    """release.json's "edits" (PAL's function -> [[text, replacement, times]]) by the file each is in."""
    where = {name: file for (file, _), name in sorted(kept.items())}
    out: dict[str, list] = defaultdict(list)
    for name, row in facts.get("edits", {}).items():
        if isinstance(row, dict):
            out[where[name]] += row["edits"]
    return dict(sorted(out.items()))


def name_definitions(table: dict, kept: dict[tuple[str, str], str]) -> None:
    """Give a retained definition its actual PAL placement in its own file.

    Several tiny accessors have identical bodies. The name most callers use can
    be a neighbour of the entry that this file supplies. Keep the other callers'
    measured targets and change only the defining file.
    """
    release_table = release.Release(table)
    for (file, name), new in sorted(kept.items()):
        if own_tree(file) or not NAME.fullmatch(name) or release_table.text(name, file) == new:
            continue
        table["units"].setdefault(file, {})[name] = new


def name_headers(view: Path, table: dict, kept: dict[tuple[str, str], str]) -> None:
    """Give the inline functions of include/pal's headers the names measured for the C that includes them.

    A field of such a call is in the file that includes the header, and so is its row (menu_descriptor.h's
    func_L00_0071ADF0 in L00_00742590.c). Where the files kept do not agree, it stays.
    """
    include = view / "include"
    found: dict[tuple[str, str], set[str]] = defaultdict(set)
    for file in sorted({file for file, _ in kept if own_tree(file)}):
        text = (view / file).read_text(encoding="utf-8", errors="surrogateescape")
        for m in release.INCLUDE.finditer(text):
            header = include / m[2]
            if not own_tree(f"include/{m[2]}") or not header.is_file():
                continue
            words = set(re.findall(r"\w+", release_hand.strip_comments(header.read_text(
                encoding="utf-8", errors="surrogateescape"))))
            for word, new in table["units"].get(file, {}).items():
                if word in words:
                    found[f"include/{m[2]}", word].add(new)
    for (header, word), new in sorted(found.items()):
        if len(new) == 1:
            table["units"].setdefault(header, {})[word] = min(new)


def not_misnamed(us: Disc, measured: list[list[str]], misnamed: list[list[str]]) -> list[list[str]]:
    """The measured names without those of calls the primary corrects by a row (tables/misnamed_calls.tsv): PAL gets its
    row of them (copy_tables_rac4.py), which calls the copy at that place with the copy's own result. The family's
    name, which a measured name is, can have C without one (func_L00_005C8380, a wrapper, for func_L41_00540020)."""
    files = us.files()
    said = {(files[row[0]], row[1]) for row in misnamed if row[0] in files}
    return [row for row in measured if (viewed(row[0]), rac4_view.own_name(row[1])) not in said]


def names_table(view: Path, names: Names, gone: dict, empty: list[str], measured: list[list[str]], cfg: dict) -> dict:
    """The release table (release.Release) of the decompilation's names."""
    table = release.Release({"gone": sorted(gone), "gone_in": {k: sorted(v) for k, v in sorted(gone.items())}})
    plain, by_level, marked = {}, defaultdict(dict), defaultdict(set)
    skip = set(cfg["skip"]) | set(empty)
    for top in ("src", "include"):
        for path in sorted((view / top).rglob("*.[ch]")):
            rel = path.relative_to(view).as_posix()
            if own_tree(rel) or any(rel == s or rel.startswith(s.rstrip("/") + "/") for s in skip):
                continue
            text = path.read_text(encoding="utf-8", errors="surrogateescape")
            if path.suffix == ".c":
                text = table.splice(text, rel)
            program = unit_program(rel)
            code = release_hand.strip_comments(text)
            code = release.SHORT_NAME.sub(r"\1_00\2", code)
            used = set(NAME.findall(DECLARED.sub("", code)))
            for m in NAME.finditer(code):
                word, level = m[0], m[2]
                if program == MAIN or level:
                    new = names.word(word, program)
                    plain[word] = new
                else:
                    new = by_level[program][word] = names.word(word, program)
                if f"_{release.DEAD}_" in new and m.groups() in used:
                    marked[f"{word} ({'main' if program == MAIN else program})"].add(rel)
    # The name in the main program's files stands for a level's where it is the same.
    names_in = {str(level): {k: v for k, v in sorted(found.items()) if plain.get(k, k) != v}
                for level, found in sorted(by_level.items())}
    units: dict[str, dict[str, str]] = defaultdict(dict)
    for file, word, new in measured:
        units[viewed(file)][rac4_view.own_name(word)] = rac4_view.own_name(new)
    return {"names": {k: v for k, v in sorted(plain.items()) if k != v}, "names_in": names_in,
            "units": {k: dict(sorted(v.items())) for k, v in sorted(units.items())}, "own": list(OWN),
            "gone": sorted(gone), "gone_in": {k: sorted(v) for k, v in sorted(gone.items())},
            "marked": {k: sorted(v) for k, v in sorted(marked.items())}}


def carried(value, names: Names, report: dict, where: str):
    """A value of hostgen.json with every function name PAL's; what PAL has nothing for is left out."""
    def one(text: str) -> str | None:
        if not NAME.fullmatch(text):
            return text
        new = names.word(text, MAIN)
        if f"_{release.DEAD}_" in new:
            report["left_out"].setdefault(where, []).append(text)
            return None
        return new
    if isinstance(value, dict):
        return {new: carried(v, names, report, f"{where}.{k}" if not NAME.fullmatch(k) else where)
                for k, v in value.items() if (new := one(k)) is not None}
    if isinstance(value, list):
        out = [new for v in value if (new := carried(v, names, report, where)) is not None]
        # Two NTSC-U functions can be one on PAL (func_00403230 and func_L00_00533220): named once.
        return list(dict.fromkeys(out)) if all(isinstance(v, str) and NAME.fullmatch(v) for v in out) else out
    return one(value) if isinstance(value, str) else value


def guard_names(names: Names, table: dict):
    """What a guard's row says of a function or datum -> PAL's names of it. A copy a row gives by its level (func_L05_00472810
    of a shared function) stays that level's, as hostgen reports it; a bare name that levels' files say is each one's."""
    def said(word: str) -> list[str]:
        if not NAME.fullmatch(word):
            return [word]
        kind, level, digits = NAME.fullmatch(word).groups()
        if level and kind == "func" and word not in names.us.places and word not in names.twins:
            family = names.us.name_at(int(level), int(digits, 16))
            new = family and names.function(family)
            at = next((at for program, at in names.pal.places.get(new, ()) if program == int(level)), None)
            if at is not None:
                return [spelled(kind, int(level), at)]
        found = [t[word] for t in (table["names"], *table["names_in"].values()) if word in t]
        return sorted(set(found)) if kind != "func" and found else [names.word(word, MAIN)]
    return said


def guard_rows(table: str, said, without=frozenset()) -> list[str]:
    """A guard's table (checks/*.tsv: names, then the reason) in the names SAID gives, without the names PAL has nothing for
    and without the rows of the functions WITHOUT: those whose C PAL does not take, so that nothing there needs the row."""
    out = []
    for line in table.splitlines():
        if line.startswith("#"):
            if line.count("\t"):
                out.append(line)
            continue
        if not line:
            continue
        *symbols, reason = line.split("\t")
        if symbols[0] in without:
            continue
        reason = re.sub(r"\b(?:func|D)_(?:L\d\d_)?[0-9A-F]{8}\b", lambda m: said(m[0])[0], reason)
        for new in itertools.product(*map(said, symbols)):
            if any(f"_{release.DEAD}_" in s for s in new):
                continue
            why = reason
            for old, now in zip(symbols, new):
                why = why.replace(f"0x{old[-8:]}", f"0x{now[-8:]}")
            out.append("\t".join([*new, why]))
    return out


LEVELS = (0, 1, 2, 4, 5, 6, 7, 8, 10, 11, 13, 14, 15, 41)  # the programs a wide table's place can part in


def wide_place(text: str, addresses: Addresses, unplaced: list[int]) -> str:
    """A table's place (mp/wide.json "storage": `at ADDRESS STRIDE ROWS:LEVEL=ADDRESS,...`) on PAL. A level the table
    is in at the boot program's address on NTSC-U can have it elsewhere here, so each level is asked; UNPLACED gets
    the ones nothing answers for, which keep the boot program's."""
    m = re.fullmatch(r"at ([0-9A-F]{8}) (\d+) (\d+)(?::(.*))?", text)
    if not m:
        return text  # "settings": an offset in the settings, the same on both discs (the match pairs their fields)
    bare = int(m[1], 16)
    parted = {int(level): int(at, 16) for level, at in (row.split("=") for row in (m[4] or "").split(",") if row)}
    new = addresses.between(MAIN, bare) if bare else 0
    if new is None:
        raise ValueError(f"mp/wide.json: PAL's 0x{bare:08X} is not known")
    out = {}
    for level in LEVELS if moves(bare) or parted else ():
        if level not in parted and not bare:
            continue
        at = addresses.between(level, parted.get(level, bare))
        if at is None and level in parted:
            raise ValueError(f"mp/wide.json: PAL's 0x{parted[level]:08X} of level {level} is not known")
        if at is None:
            unplaced.append(level)
        elif at != new or level in parted:
            out[level] = at
    return f"at {new:08X} {m[2]} {m[3]}" + (":" + ",".join(f"{k}={v:08X}" for k, v in out.items()) if out else "")


def wide_tables(wide: dict, edits: str, names: Names, parted: dict[str, str], by_hand: dict[str, dict],
                report: dict) -> tuple[str, str]:
    """rac4-ntsc's mp/wide.json and mp/wide_c.tsv, the tables of rooms of 24, for PAL."""
    def function(name: str) -> str:
        new = by_hand[name]["is"] if name in by_hand else parted.get(name) or names.word(name, MAIN)
        if f"_{release.DEAD}_" in new:
            raise ValueError(f"mp/wide.json: PAL has nothing for {name} (release/release.json \"wide\")")
        return new

    if wide.get("sites") or wide.get("programs"):
        raise ValueError("mp/wide.json: instruction sites and programs' bases are not paired with PAL's")
    out = dict(wide, source="../../rac4-ntsc/host/mp_wide.c")
    out["comment"] = [f"Written by {ME} from port/game/rac4-ntsc/mp/wide.json; do not edit."]
    out["settings"] = f"{names.addresses.at(MAIN, int(wide['settings'], 16)):08X}"
    rows_at, *rest = wide["rows"].split()
    out["rows"] = " ".join([f"{names.addresses.at(MAIN, int(rows_at, 16)):08X}", *rest])
    out["storage"], report["wide_unplaced"] = {}, {}
    for name, place in wide["storage"].items():
        out["storage"][name] = wide_place(place, names.addresses, unplaced := [])
        if unplaced:
            report["wide_unplaced"][name] = unplaced
    out["functions"] = {}
    for name, what in wide["functions"].items():
        if out["functions"].setdefault(function(name), what) != what:
            raise ValueError(f"mp/wide.json: {name} and another are one function on PAL, with other edits")
    lines = [f"# Written by {ME} from port/game/rac4-ntsc/mp/wide_c.tsv, which has the reasons; do not edit."]
    for line in edits.splitlines():
        if line and not line.startswith("#"):
            name, edit, expression = line.split("\t")
            home = int(name[6:8]) if name.startswith("func_L") else MAIN
            expression = NAME.sub(lambda m: names.word(m[0], home if m[1] == "D" else MAIN), expression)
            lines.append("\t".join((function(name), edit, expression)))
    return json.dumps(out, indent=2) + "\n", text(lines)


def merge(base: dict, over: dict) -> dict:
    """OVER's keys on BASE: null takes a key out, a dict goes into the one there."""
    out = dict(base)
    for key, value in over.items():
        if key == "about":
            continue
        if value is None:
            out.pop(key, None)
        elif isinstance(value, dict) and isinstance(out.get(key), dict):
            out[key] = merge(out[key], value)
        else:
            out[key] = value
    return out


MAPS_LEVEL = 41


def maps_tables() -> dict[int, int]:
    """The addresses mp/wide.json has in the maps' program -> that program."""
    wide = json.loads((PRIMARY / "mp/wide.json").read_text(encoding="utf-8"))
    return {int(at, 16): MAPS_LEVEL for place in wide["storage"].values()
            for at in re.findall(rf"\b{MAPS_LEVEL}=([0-9A-F]{{8}})", place)}


LEVEL_MACRO = re.compile(r"^[ \t]*#[ \t]*define[ \t]+(\w+)\((\w+)\)[^\n]*\bOPENRAC_L(?:DATA|CODE)\((\d+),", re.M)


def host_addresses(files: list[Path], names: Names, facts: dict, report: dict, operands: list | None = None) -> dict[str, str]:
    """PAL's value of every address the shared host C and profile write, "0xXXXXXXXX" -> the same. An address of a
    level's program is one inside OPENRAC_LDATA or OPENRAC_LCODE(level, ...) or a macro of it, or release.json "host_levels"
    (file -> level). A number that is none, and one no field pairs, is release.json's ("host_addresses")."""
    out: dict[str, str] = {}
    by_hand = {k: v for k, v in facts.get("host_addresses", {}).items() if isinstance(v, dict)}
    used = set()
    for path in files:
        text = release_hand.strip_comments(path.read_text(encoding="utf-8"))
        macros = {m[1]: int(m[3]) for m in LEVEL_MACRO.finditer(text)}
        # (mp_wide.h: the heroes' and the colours' tables are the maps', as mp/wide.json says.)
        constants = maps_tables() if path.name == "mp_wide.h" else {}
        for name, at in re.findall(r"^#define[ \t]+(\w+)[ \t]+\(?(0x[0-9A-Fa-f]+)u?\b", text, re.M):
            uses = re.search(rf"\bOPENRAC_L(?:DATA|CODE)\((\d+), *{name}\b", text)
            if uses:
                constants[int(at, 16)] = int(uses[1])
        for m in ADDRESS.finditer(text):
            address = int(m[1], 16)
            if address not in MEMORY:
                continue
            key = f"0x{address:08X}"
            program = MAIN
            if key in by_hand:
                new = int(by_hand[key]["is"], 16)
                used.add(key)
            elif path.name in ("program.c", "boot_program.c") and address in names.programs:
                # An overlay's entry can also fall inside an unrelated run in the main program.
                new = names.programs[address]
            else:
                before = text[max(0, m.start() - 60):m.start()]
                inside = re.search(r"\b(\w+)\((?:\(gaddr\)\()?$", before)
                direct = re.search(r"\bOPENRAC_L(DATA|CODE)\((\d+), *$", before)
                level = (int(direct[2]) if direct else macros.get(inside[1]) if inside else None)
                level = constants.get(address) if level is None else level
                level = facts.get("host_levels", {}).get(f"{path.name}:{key}") if level is None else level
                program = MAIN if level is None else level
                found = names.addresses.at(program, address)
                if direct and direct[1] == "CODE":  # a function: by its name, when PAL's is of the same program
                    named = re.fullmatch(rf"func_L{level:02d}_([0-9A-F]{{8}})", names.function(f"func_L{level:02d}_{address:08X}") or "")
                    found = int(named[1], 16) if named else found
                if found is None:
                    report["host_unresolved"].setdefault(key, []).append(path.name)
                    continue
                new = found
            if operands is not None:
                operands.append((path.name, program, address, new))
            if out.setdefault(key, f"0x{new:08X}") != f"0x{new:08X}":
                report["host_unresolved"].setdefault(key, []).append(f"{path.name}: two values, {out[key]} and 0x{new:08X}")
    report["host_unused"] = sorted(set(by_hand) - used)
    return out


def program_values(view: Path) -> dict[int, int]:
    """Program entries and the boot program's .text range, which program.c gives to the relocator."""
    def of(version: str) -> dict[str, int]:
        out = {r[0]: int(r[5], 16) for r in rows(view / f"config/{version}/levels.tsv")}
        for program, _, _, _, entry, sections in rows(view / f"config/{version}/programs.tsv"):
            if entry != "-":
                out[program] = int(entry, 16)
            if program == "main":
                text = next(s for s in sections.split(",") if s.startswith(".text:"))
                _, base, size, _ = text.split(":")
                out["MENU_TEXT"], out["MENU_TEXT_SIZE"] = int(base, 16), int(size, 16)
        return out
    us, pal = of("us"), of("pal")
    values = {}
    for key, at in us.items():
        if values.setdefault(at, pal[key]) != pal[key]:
            raise ValueError(f"program.c: ambiguous PAL value for 0x{at:08X} ({key})")
    return values


def host_names(files: list[Path], names: Names, report: dict) -> dict[str, str]:
    """PAL's names of the functions the shared host C and profile name."""
    out = {}
    for path in files:
        for word in set(release_host.TOKEN.findall(release_hand.strip_comments(path.read_text(encoding="utf-8")))):
            m = re.fullmatch(r"(func_(?:L\d\d_)?[0-9A-F]{8})(\w*)", word)
            if not m:
                continue
            new = names.word(m[1], MAIN)
            if f"_{release.DEAD}_" in new:
                report["host_unresolved"].setdefault(m[1], []).append(path.name)
            elif new != m[1]:
                out[word] = new + m[2]
    return dict(sorted(out.items()))


# Both main programs form these two integers in the seed step (001633D0 / 001633D8),
# and in the next function, taken from rac3. Neither points into the level program.
SEED_CONSTANTS = {0x3343FD, 0x269EC3}


def hand_address(names: Names, home: int, number: int) -> int | None:
    return number if number in SEED_CONSTANTS else names.addresses.at(home, number)


def hand_names(files: list[Path], names: Names, report: dict, by_hand: dict, levels: dict[str, int],
               parted: dict[str, str]) -> list[tuple[str, str, str]]:
    """hand/names.tsv. LEVELS: the file of a level's function -> that level, whose data its bare names are."""
    out = []
    for path in files:
        home = levels.get(path.name, MAIN)
        for word in sorted(release_hand.words(path.read_text(encoding="utf-8"))):
            if word.startswith("0x"):
                kept = by_hand.get(word)
                at = int(kept["is"], 16) if kept else hand_address(names, home, int(word, 16))
                new = None if at is None else f"0x{at:08X}"
            else:
                m = NAME.match(word)
                # The definition in a shared file must agree with its split name in hand/units.tsv.
                new = m and (parted.get(m[0]) or names.word(m[0], home if m[1] == "D" else MAIN)) + word[m.end():]
            if new is None or f"_{release.DEAD}_" in new:
                report["hand_unresolved"].setdefault(path.name, []).append(word)
            elif new != word:
                out.append((path.name, word, new))
    return out


def text(lines) -> str:
    return "".join(f"{line}\n" for line in lines)


LEVEL_OF = re.compile(r"(?<=\bD)_L\d\d(?=_)")


def variants(names: Names, by_hand: dict[str, str]) -> dict[str, str]:
    """NTSC-U's variants of a function (tables/split_places.tsv) -> PAL's (copy_tables_rac4.py), by a place both have
    or BY_HAND (release.json "variants")."""
    def places(folder: Path) -> list[tuple[str, list[tuple[int, int]]]]:
        return [(name, [(int(p[:2]), int(p[3:], 16)) for p in at.split(",")])
                for _, name, at, *_ in rows(folder / "tables/split_places.tsv")]

    pal = {place: name for name, at in places(RELEASE) for place in at}
    found = {}
    for name, at in places(PRIMARY):
        theirs = {pal.get((program, names.addresses.at(program, address))) for program, address in at} - {None}
        if theirs:
            found[name] = min(theirs)
    return found | by_hand


def called(rest: str, name: str, calls: list[str] | None) -> str:
    """A variant's row with the function its own code on PAL's disc calls (copy_tables_rac4.py), where the catalogues
    fold its callee with others on one disc only."""
    to = re.findall(r"=(func_\w+)", rest) if rest.startswith("#") else re.findall(r"func_\w+", rest)
    wrong = {n for n in to if n != name and calls and n not in calls}
    other = set(calls or ()) - set(to)
    if len(wrong) == 1 and len(other) == 1:
        return re.sub(rf"\b{wrong.pop()}\b", other.pop(), rest)
    if wrong:
        raise SystemExit(f"{ME}: {name} calls {calls} on PAL, and its row has {sorted(wrong)}: {rest}")
    return rest


def own_c_rows(table: str, names: Names, report: dict, file: str, parted: dict[str, str], own: list) -> list[str]:
    """The rows of a table of the port's own C (name<TAB>file, the function itself, or another file's with OLD=NEW
    names) in PAL's names, and OWN, the rows only PAL has. A port/ include is read verbatim by one_of_the_ports,
    even when it is Deadlocked's own hand C, so its OLD stays in the included file's names."""
    def word(m: re.Match, program: int = MAIN) -> str:
        return parted.get(m[0]) or names.word(m[0], program)

    def short(m: re.Match) -> str:
        new = names.word(f"{m[1]}_00{m[2]}", MAIN)
        return new.replace(f"{m[1]}_00", f"{m[1]}_", 1)

    calls = {name: at.split(",") for name, at in rows(RELEASE / "release/variant_calls.tsv")}
    out = {}
    for line in table.splitlines():
        symbol, tab, rest = line.partition("\t")
        if line.startswith("#") or not tab:
            continue
        new = NAME.sub(word, symbol)
        if f"_{release.DEAD}_" in new:
            report["left_out"].setdefault(file, []).append(symbol)
            continue
        program = int(symbol[6:8]) if symbol.startswith("func_L") else MAIN

        def address(m: re.Match) -> str:
            at = hand_address(names, program, int(m[1], 16))
            if at is None:
                report["hand_unresolved"].setdefault(file, []).append(f"{symbol}: {m[0]}")
                return m[0]
            return f"0x{at:08X}"

        m = re.match(r'(#include "([^"]+)")(.*)', rest)
        if m:
            pairs = [pair.partition("=") for pair in m[3].split()]
            theirs = m[2].startswith("port/")
            # (A level's file says one of its own functions by the address alone.)
            home = unit_program(m[2])
            pairs = [(old if theirs else release.SHORT_NAME.sub(short, NAME.sub(lambda n: names.word(n[0], home), old)),
                      ADDRESS.sub(address, release.SHORT_NAME.sub(short, NAME.sub(word, to)))) for old, _, to in pairs]
            if (new, new) in pairs:
                continue  # the copy is the function itself on PAL, whose files the catalogue has as one
            rest = " ".join([m[1], *("=".join(pair) for pair in pairs)])
        elif not rest.endswith(".c"):
            # A bare datum is of the program of the function (D_004A1A2C in func_L00_00528568).
            rest = ADDRESS.sub(address, NAME.sub(lambda n: word(n, program if n[1] == "D" else MAIN), rest))
        rest = called(rest, new, calls.get(new))
        if f"_{release.DEAD}_" in rest:
            report["hand_unresolved"].setdefault(file, []).append(f"{symbol}: {rest}")
        # (Two of NTSC-U's levels can be one place of PAL's, whose data is the first one's.)
        if LEVEL_OF.sub("", out.setdefault(new, rest)) != LEVEL_OF.sub("", rest):
            raise SystemExit(f"{ME}: {file}: two rows for {new}: {out[new]} and {rest}")
    out |= dict(own)
    return [f"{symbol}\t{rest}" for symbol, rest in out.items()]


def library_headers(names: dict[str, str]) -> dict[str, str]:
    """Carry the maths headers into the PAL tree with the main program's symbol names."""
    headers = {}
    for path in sorted((PRIMARY / "headers").rglob("*.h")):
        rel = path.relative_to(PRIMARY).as_posix()
        body = NAME.sub(lambda match: names.get(match[0], match[0]), path.read_text(encoding="utf-8"))
        headers[rel] = f"// Generated from rac4-ntsc/{rel}. Do not edit.\n" + body
    return headers


def generate(source: Path) -> tuple[dict[str, str], dict]:
    """Every file of rac4-pal this writes, by its path there, and the report."""
    facts = json.loads((RELEASE / "release/release.json").read_text(encoding="utf-8"))
    cfg = json.loads((PRIMARY / "hostgen.json").read_text(encoding="utf-8"))
    report: dict = {"about": f"What rac4-pal rests on besides the same code. Written by {ME}; do not edit.",
                    "left_out": {}, "host_unresolved": {}, "hand_unresolved": {}}
    own = merge(cfg, facts["hostgen"])
    with decomp_view.address_view(source, "rac4") as view:
        us, pal = Disc(view, "us"), Disc(view, "pal")
        addresses = Addresses(rows(RELEASE / "release/addresses.tsv"), facts.get("addresses", {}), rows(RELEASE / "release/aligned.tsv"))
        twins = {k: v["is"] for k, v in facts.get("twins", {}).items() if isinstance(v, dict)}
        by_order = {(program_number(r[0]), int(r[1], 16)): int(r[2], 16) for r in rows(RELEASE / "release/twins.tsv")}
        names = Names(us, pal, addresses, twins, by_order, program_values(view))
        respect_twins(pal, twins)
        own_c = own_functions(facts)
        assembly = in_assembly(view)
        ours = at_60(us, pal, names, assembly, set(own_c))
        gone, empty, kept = definitions(us, pal, assembly, ours)
        report["own_c_unused"] = sorted(set(own_c) - set(kept.values()))
        # PAL's own C of which nothing was decided: no NTSC-U function is its twin.
        report["pal_c"] = {"no twin": sorted({n for k, n in kept.items() if own_tree(k[0])} - set(own_c))}
        edits = unit_edits(facts, kept)
        table = names_table(view, names, gone, empty, not_misnamed(us, rows(RELEASE / "release/measured_names.tsv"),
                                                                   rows(PRIMARY / cfg["misnamed_calls"])), own)
        name_definitions(table, kept)
        name_headers(view, table, kept)
        # A call whose disc calls another copy of equal code than the callee's twin: release.json "calls".
        files = us.files()
        for caller, callees in facts.get("calls", {}).items():
            for callee, row in callees.items() if isinstance(callees, dict) else ():
                table["units"].setdefault(files[caller], {})[callee] = row["is"]
    # C that names a level's own copy of a split function means that copy here too, not the family's.
    for old, new in variants(names, facts.get("variants", {})).items():
        if old in table["names"]:
            table["names"][old] = new
        for unit in table["units"].values():
            if old in unit:
                unit[old] = new
    table["edits"] = edits
    report["at_60"] = len(ours)
    report["marked"] = table.pop("marked")
    without = sorted({n for n in pal.places} - set(kept.values()) - set(own.get("from_assembly", [])))
    report["without_c"] = [n for n in without if n.startswith("func_")]
    table = {"about": f"PAL's view of rac4-decomp. Written by {ME}; do not edit.",
             "evidence": dict(sorted(names.evidence.items())), **table, "values": {}, "level_data": {}}

    config = carried({k: v for k, v in cfg.items() if k not in facts["hostgen"] or isinstance(v, dict)}, names, report, "hostgen")
    config = merge({"about": f"Written by {ME} from port/game/rac4-ntsc/hostgen.json and release/release.json; do not edit."} | config,
                   facts["hostgen"])
    config["skip"] = own["skip"]
    order = ["about", *cfg, *facts["hostgen"]]
    config = dict(sorted(config.items(), key=lambda item: order.index(item[0])))

    library = []
    for line in (PRIMARY / "libraries.tsv").read_text(encoding="utf-8").splitlines():
        symbol, tab, rest = line.partition("\t")
        if line.startswith("#") or not NAME.fullmatch(symbol):
            library.append(line)
            continue
        new = names.word(symbol, MAIN)
        if f"_{release.DEAD}_" in new:
            report["left_out"].setdefault("libraries", []).append(symbol)
        else:
            library.append(new + tab + rest)
    library += facts.get("libraries", [])

    # (A file rac4-pal has a copy of its own of is not shared: rac4_version.h.)
    hosts = [f for f in sorted((PRIMARY / "host").glob("*.[ch]")) if not (RELEASE / "host" / f.name).is_file()]
    hosts.append(PRIMARY / "profile.cpp")
    functions = host_names(hosts, names, report)
    values = {k: v for k, v in sorted(host_addresses(hosts, names, facts, report).items()) if k != v}
    hand = sorted((PRIMARY / "hand").glob("*.c"))
    tables, parted = {}, variants(names, facts.get("variants", {}))
    for key in ("overrides", "hand", "own_units"):
        file = cfg.get(key)
        if file:
            tables[file] = text([f"# Written by {ME} from port/game/rac4-ntsc/{file}; do not edit.",
                                 *own_c_rows((PRIMARY / file).read_text(encoding="utf-8"), names, report, file, parted,
                                             facts.get(key, []))])
    # (The port's own unit is a function's C, where no file of the decompilation has it.)
    units = {line.split("\t")[0] for line in tables.get(cfg.get("own_units"), "").splitlines()}
    report["without_c"] = [n for n in report["without_c"] if n not in units]

    levels = {row[1]: int(row[0][6:8]) for key in ("overrides", "hand", "own_units") if cfg.get(key)
              for row in rows(PRIMARY / cfg[key]) if row[0].startswith("func_L")}

    def said(name: str) -> str:
        return names.word(name, MAIN) if NAME.fullmatch(name) else name

    # Which functions compute with floats: the primary's, and PAL's own C (float_functions.py says why the list).
    floats = {name: "" for (file, _), name in kept.items() if own_tree(file)}
    primary_floats = rows(PRIMARY / "tables/ps2_float.tsv")
    for name, *reason in primary_floats:
        if reason:
            floats[said(name)] = "\t" + reason[0]
        else:
            floats.setdefault(said(name), "")
    # The C of one US function can supply a second PAL family (L00_0058FCA0).
    computes = {name for name, *reason in primary_floats if not reason}
    for (file, old), new in kept.items():
        if not own_tree(file) and old in computes:
            floats.setdefault(new, "")

    # A function with C of its own here (hand/hand.tsv) needs no signature for its assembly.
    if cfg.get("hand"):
        by_hand = {line.split("\t")[0] for line in tables[cfg["hand"]].splitlines()}
        config["asm"]["signatures"] = {k: v for k, v in config["asm"].get("signatures", {}).items() if k not in by_hand}

    # What nothing reaches there (never_run.py): the same program, the same calls. hostgen's guard names a caller PAL has besides.
    never = [(said(name), why, ",".join(sorted(said(c) for c in more[0].split(",") if c) if more else ()))
             for name, why, *more in rows(PRIMARY / "tables/never_run.tsv")]
    # (PAL has its own C of a file whose data it has nothing for.)
    unit_data = [(unit, name, names.word(symbol, unit_program(unit)))
                 for unit, name, symbol, *_ in rows(PRIMARY / "tables/unit_data.tsv")]

    # What the guards let pass (checks/): the primary's rows in PAL's names, with the addresses its reasons give.
    # What a function reads of a call is its C's, so PAL has no such row where it takes its own C or an equal function's.
    # Of two that are one function here, hostgen keeps the first file's.
    taken: dict[str, tuple[str, str]] = {}
    for place, new in sorted(kept.items()):
        taken.setdefault(new, place)
    not_read = {*gone, *(old for _, old in kept)} - {old for file, old in taken.values() if not own_tree(file)}
    checks = {file: text([f"# rac4-ntsc's rows in PAL's names, and release/release.json's. Written by {ME}; do not edit.",
                          *guard_rows((PRIMARY / file).read_text(encoding="utf-8"), guard_names(names, table),
                                      not_read if key == "result_allow" else ()), *facts.get(key, [])])
              for key in ("assembly_allow", "stub_allow", "result_allow") if (file := cfg.get(key))}

    # Rooms of 24 (host/mp_wide.c): the tables with a row for each player, and where the C counts them.
    wide = {}
    if cfg["asm"].get("wide"):
        files = [cfg["asm"][key] for key in ("wide", "wide_c")]
        wide = dict(zip(files, wide_tables(json.loads((PRIMARY / files[0]).read_text(encoding="utf-8")),
                                           (PRIMARY / files[1]).read_text(encoding="utf-8"), names, parted, facts.get("wide", {}), report)))

    out = {
        **tables,
        **library_headers(table["names"]),
        **checks,
        **wide,
        "release/release_names.json": json.dumps(table, indent=0) + "\n",
        "release/skip.txt": text([f"# Files with no function of PAL's left in them. Written by {ME}; do not edit.", *empty]),
        "hostgen.json": json.dumps(config, indent=2) + "\n",
        "tables/ps2_float.tsv": text([f"# rac4-ntsc's list in PAL's names, and PAL's own C. Written by {ME}; do not edit.",
                                      *(n + floats[n] for n in sorted(floats) if f"_{release.DEAD}_" not in n)]),
        "tables/never_run.tsv": text([f"# rac4-ntsc's list in PAL's names. Written by {ME}; do not edit.", "# name\twhy\tcallers",
                                      *("\t".join(r).rstrip() for r in never if release.DEAD not in r[0])]),
        "tables/unit_data.tsv": text([f"# rac4-ntsc's in PAL's names. Written by {ME}; do not edit.", "# unit\tname\tsymbol",
                                      *("\t".join(r) for r in unit_data if f"_{release.DEAD}_" not in r[2])]),
        "libraries.tsv": text([f"# Written by {ME} from port/game/rac4-ntsc/libraries.tsv; do not edit.", *library]),
        "hand/names.tsv": text([f"# rac4-ntsc's hand C in PAL's names. Written by {ME}; do not edit.", "# file\tNTSC-U's\tPAL's",
                                *("\t".join(r) for r in hand_names(hand, names, report, facts.get("host_addresses", {}), levels, parted))]),
        "host/rac4_names.tsv": text([f"# The shared host C's functions and addresses, NTSC-U's and PAL's. Written by {ME}; do not edit.",
                                     *(f"{a}\t{b}" for a, b in (functions | values).items())]),
    }
    out["release/release_carry.json"] = json.dumps(report, indent=1) + "\n"
    return out, report


def main(argv: list[str] | None = None) -> int:
    """Write rac4-pal's files, or with --check say which are not what they should be."""
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--source", type=Path, required=True, help="rac4-decomp")
    ap.add_argument("--check", action="store_true", help="write nothing; fail when a file is out of step")
    args = ap.parse_args(argv)
    out, report = generate(args.source.resolve())
    stale = []
    for rel, text in out.items():
        path = RELEASE / rel
        if path.is_file() and path.read_text(encoding="utf-8") == text:
            continue
        stale.append(rel)
        if not args.check:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8", newline="\n")
    for key in ("host_unresolved", "hand_unresolved"):
        for name, where in report[key].items():
            print(f"{name}: PAL's is not known ({', '.join(where)}): a row in release/release.json", file=sys.stderr)
    print(f"{len(stale)} files {'out of step' if args.check else 'written'}: {', '.join(stale) or 'none'}; "
          f"{len(report['marked'])} names PAL has nothing for, {len(report['without_c'])} functions without C", file=sys.stderr)
    return 1 if report["host_unresolved"] or report["hand_unresolved"] or (args.check and stale) else 0


if __name__ == "__main__":
    sys.exit(main())
