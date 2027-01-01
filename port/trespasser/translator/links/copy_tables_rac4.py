#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Deadlocked's copy tables: what the copies of one folded function do differently.

rac4-decomp's catalogue (config/us/functions.tsv) folds copies by a fingerprint that leaves address
fields out, as Up Your Arsenal's does, so this writes the same tables from the programs its
setup splits off the disc (baserom/us, or baserom/pal for a game of that "release"):

- variant_callees.tsv, the wrappers whose copies call different functions (variant_callees.py says
  what its columns are): what the split leaves, none;
- call_copies.tsv, the longer functions' calls that differ (copycalls.py, call_copies_rac3.py);
- folded_calls.tsv, the calls to a function at several places of one program that some copy of the caller makes
  to another function (folded);
- data_copies.tsv, the level globals that do not pair with one address of another level, and the
  globals of the functions that have only one copy's C (borrowed).

First of all it writes split_places.tsv: each wrapper (64 bytes or less) whose copies call different
functions, or read different fields of an argument, is as many functions as it has callees, so the places that reach another callee than the
name's own go to a variant named after the first of them, as Up Your Arsenal's table does by hand.
The other tables are made with the places split.

Two things are Deadlocked's own. The boot program's menus are linked into every level and into
frontbin, so the main image's copy counts with the levels' (call_copies.tsv's column exe, as
Going Commando's), and a row stands under the name the C calls, which is the main image's where it has
one. And frontbin is level 99 (rac4_view.py). Every level belongs to the one executable, so none is
left out as Up Your Arsenal's multiplayer levels are.

    python3 port/trespasser/translator/links/copy_tables_rac4.py --source games/rac4/decomp --game port/game/rac4-ntsc/hostgen.json
"""
from __future__ import annotations

import argparse
import difflib
import json
import re
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.csource import rac4_view  # noqa: E402
from translator.links.copycalls import elf_sections, exe_copy, formed, jal_target, masked, words  # noqa: E402
from translator.links.variant_callees import HEADER as VARIANT_HEADER, MAX_WRAPPER, level_programs, passes, result  # noqa: E402

NAME = "port/trespasser/translator/links/copy_tables_rac4.py"
MAIN = -1
LOW, NET = {"us": 0x21E180, "pal": 0x21E200}, 0x1E9A000  # the core below and the network code above are the same in every program


def fields(code: tuple[int, ...]) -> tuple[int, ...]:
    """The offsets a small function's loads and stores add to a pointer, which the fingerprint leaves out as if they
    were addresses: func_L00_00540E68 reads the first word of its argument in level 0 and the hero's team, at +0x2F14,
    in the others. Empty for a function that forms an address (lui); what $gp gives is one."""
    if any(w >> 26 == 0x0F for w in code):
        return ()
    memory = {0x1A, 0x1B, 0x1E, 0x1F, *range(0x20, 0x30), 0x31, 0x36, 0x37, 0x39, 0x3E, 0x3F}
    return tuple(w & 0xFFFF for w in code if w >> 26 in memory and w >> 21 & 31 not in (28, 29))


# Functions the catalogue folds although the fields they reach differ, too large or with too many addresses for
# split() to tell by itself: every load, store and step whose base is no address half in its code was compared over all
# copies. The two callbacks func_L00_00687A30 sets are slots 1 and 2 in level 1 and 97 and 127 in the others;
# func_L00_0069C148 reads +0x1C in level 0 and +0x14 in the others; func_L00_006F0C48 looks through records of 0x340
# bytes in level 0 and of 8 in the others. The value says which words differ.
# PAL has the same differences at the same words, under its own catalogue names.
OTHER_FIELDS = {"func_L00_00687A30": (6, 8), "func_L00_0069C148": (35,), "func_L00_006F0C48": (13,),
                "func_L00_0068B1F8": (6, 8), "func_L00_0069F928": (35,), "func_L00_006F4858": (13,)}

# The size check makes this wrapper longer than MAX_WRAPPER. It ends in j,
# so the jal-only call_copies lookup cannot select level 0's allocator.
LONG_WRAPPERS = {"func_003FBDD8"}


def callees(at: int, code: tuple[int, ...]) -> list[int]:
    """The addresses the function at AT with the words CODE calls, in order: each jal's, and those of the jumps (j)
    out of it, which are the calls a wrapper ends with when it needs no frame of its own."""
    out = []
    for word in code:
        target = jal_target(word)
        if target is None and word >> 26 == 2:
            target = (word & 0x03FFFFFF) << 2
            if at <= target < at + 4 * len(code):
                continue  # a branch the compiler wrote as a jump
        if target is not None:
            out.append(target)
    return out


class Programs:
    """The catalogue of rac4-decomp at SOURCE and the programs' code."""

    def __init__(self, source: Path, version: str = "us"):
        baserom, self.low = source / "baserom" / version, LOW[version]
        self.code = {**level_programs(baserom / "levels"), rac4_view.FRONT_END: elf_sections(baserom / "frontbin.elf"),
                     MAIN: elf_sections(baserom / "main.elf")}
        self.main = {int(address, 16) for _, address, _ in
                     (line.split("\t") for line in rac4_view.executable(source, version).splitlines())}
        self.table, self.names = [], {}
        for line in rac4_view.catalogue(source, version).splitlines():
            if line.startswith("#"):
                continue
            name, _kind, size, *_, where = line.split("\t")
            places = sorted((int(p[:2]), int(p[3:], 16)) for p in where.split(",") if p)
            self.table.append((name, int(size or 0) & ~3, places))
            self.names.update(dict.fromkeys(places, name))

    def name(self, program: int, address: int) -> str:
        """The function at ADDRESS of PROGRAM; the core's and the network code's is the main image's in every one."""
        if (program, address) in self.names:
            return self.names[(program, address)]
        if address in self.main and (program == MAIN or not self.low <= address < NET):
            return f"func_{address:08X}"
        return f"?{address:08X}"

    def callee(self, program: int, address: int) -> str:
        """The function at ADDRESS of PROGRAM. Where none starts there (a jump past the first instructions of a
        hand-written routine), the code itself, so that the copies of one jump are one callee."""
        name = self.name(program, address)
        code = words(self.code[program], address, 32) if name.startswith("?") else None
        return name if code is None else "?" + " ".join(f"{masked(w):08X}" for w in code)

    def split(self) -> list[tuple[str, str, list[tuple[int, int]]]]:
        """Splits each wrapper by what its copies call and the fields they reach: (function, variant, places) of
        each variant. A split
        can part the copies of a wrapper that calls it, so it goes on until none is left to part."""
        found: dict[str, tuple[str, list]] = {}
        origin: dict[str, str] = {}
        while True:
            parted = {}
            for name, size, places in self.table:
                apart = OTHER_FIELDS.get(name, ())
                if not 8 <= size <= MAX_WRAPPER and not apart and name not in LONG_WRAPPERS:
                    continue
                groups: dict[tuple, list] = {}
                for program, at, code in self.copies(name, size, places):
                    if apart:
                        called = tuple(code[i] & 0xFFFF for i in apart)
                    else:
                        called = *(self.callee(program, t) for t in callees(at, code)), *fields(code)
                    groups.setdefault(called, []).append((program, at))
                if len(groups) < 2:
                    continue
                own = (int(name[6:8]), int(name[9:17], 16)) if name.startswith("func_L") else (MAIN, int(name[5:13], 16))
                kept = next((g for g in groups.values() if own in g), next(iter(groups.values())))
                parted[name] = [g for g in groups.values() if g is not kept]
            if not parted:
                break
            table = []
            for name, size, places in self.table:
                gone = {place for group in parted.get(name, ()) for place in group}
                table.append((name, size, [p for p in places if p not in gone]))
                for group in parted.get(name, ()):
                    variant = f"func_L{group[0][0]:02d}_{group[0][1]:08X}"
                    root = origin.get(name, name)
                    origin[variant] = root
                    found[variant] = (root, group)
                    if name in found:  # a variant parted again
                        found[name] = (root, [p for p in found[name][1] if p not in gone])
                    self.names.update(dict.fromkeys(group, variant))
                    table.append((variant, size, group))
            self.table = table
        return [(root, variant, places) for variant, (root, places) in sorted(found.items(), key=lambda f: (f[1][0], f[0]))]

    def copies(self, name: str, size: int, places: list) -> list[tuple[int, int, tuple[int, ...]]]:
        """(program, address, words) of each copy, the lowest level's first and the main image's last."""
        out = [(level, at, words(self.code[level], at, size)) for level, at in places if level in self.code]
        out = [copy for copy in out if copy[2] is not None]
        at = int(name[5:], 16) if not name.startswith("func_L") else None
        if out and at in self.main:
            code = exe_copy(self.code[MAIN], at, size, out[0][2])
            if code is not None:
                out.append((MAIN, at, code))
        return out


def calls(programs: Programs):
    """(name, size, copies, word, [(program, address, target)]) of each jal whose copies differ."""
    for name, size, places in programs.table:
        if size < 8:
            continue
        copies = programs.copies(name, size, places)
        if len(copies) < 2:
            continue
        for i in range(size // 4):
            targets = [(program, at, jal_target(code[i])) for program, at, code in copies if i < len(code)]
            if len(targets) < len(copies) or any(t is None for *_, t in targets):
                continue
            if len({programs.name(program, t) for program, _, t in targets}) > 1:
                yield name, size, copies, i, targets


def tables(programs: Programs) -> tuple[list[str], list[str]]:
    """The rows of variant_callees.tsv and of call_copies.tsv."""
    variants, found = [], {}
    for name, size, copies, i, targets in calls(programs):
        if size <= MAX_WRAPPER:
            called = {}
            for program, at, t in targets:
                called.setdefault(programs.name(program, t), (max(program, 0), at))
            how = passes(copies[0][2], i), result(copies[0][2], i)
            variants += ["\t".join([name, callee, f"{program:02d}", f"{at:08X}", str(i), *how])
                         for callee, (program, at) in sorted(called.items())]
            continue
        exe = next((t for program, _, t in targets if program == MAIN), 0)
        # The C names its callees as its own level's copy does. A small function the catalogue folds has one name at
        # places that are not one function in all levels: func_L01_0047D7E0's count is func_L00_005DB7B0 in level 1,
        # and in level 8 that name is another of its calls. So the own level's place is the row, whatever word came first.
        level = int(name[6:8]) if name.startswith("func_L") else None
        for program, at, t in targets:
            # The main image's own call goes by the first level's copy, whose target the row holds.
            home, place, own = targets[0] if program == MAIN else (program, at, t)
            callee = programs.name(program, t)
            if not callee.startswith("?"):
                row = found.setdefault((name, callee), (home, place, size, own, exe, []))
                if program == level != row[0]:
                    row = found[(name, callee)] = (home, place, size, own, exe, row[5])
                if i not in row[5]:
                    row[5].append(i)
    rows = [f"{name}\t{callee}\t{home}\t{place:08X}\t{size}\t{own:08X}\t{exe:08X}\t{','.join(map(str, at))}"
            for (name, callee), (home, place, size, own, exe, at) in sorted(found.items())]
    return variants, rows


def folded(programs: Programs, families: dict[str, set[tuple[int, int]]]) -> list[tuple]:
    """folded_calls.tsv's rows: (caller, function, k, home, canon, size, own, exe), a call to a function the
    catalogue has at several places of one program (FAMILIES: its places, its variants' among them) that some copy
    of the caller makes to another function altogether, or not as its k-th. By the k-th such call of the copy that
    runs, the port took a neighbour of the right one: func_L01_004DABD0 calls func_L00_0061E5D0 twice, and level
    41's copy calls func_L00_005C07A8 there. HOME is the copy whose C it is; the row says where its call goes, and how many such
    calls that copy has: the C can have more (lower.py folded_row)."""
    member: dict[tuple[int, int], list[str]] = {}
    for name, places in families.items():
        for place in places:
            member.setdefault(place, []).append(name)
    out = []
    for name, size, places in programs.table:
        copies = programs.copies(name, size, places) if size >= 8 else []
        if len(copies) < 2:
            continue
        own = int(name[6:8]) if name.startswith("func_L") else None
        home = next((c for c in copies if c[0] == own), copies[0])
        main = next((c for c in copies if c[0] == MAIN), None)

        def called(copy: tuple[int, int, tuple[int, ...]], i: int) -> tuple[int, int] | None:
            target = jal_target(copy[2][i]) if i < len(copy[2]) else None
            return None if target is None else (copy[0], target)

        counts: Counter = Counter()
        found = []
        for i in range(len(home[2])):
            place = called(home, i)
            for function in member.get(place, ()):
                k = counts[function]
                counts[function] += 1
                there = families[function]
                if all(called(c, i) in there and sum(called(c, j) in there for j in range(i)) == k for c in copies):
                    continue
                exe = called(main, i) if main else None
                found.append((name, function, k, *home[:2], size, place[1], exe[1] if exe else 0))
        out += [(*row, counts[row[1]]) for row in found]
    return sorted(out)


def data(programs: Programs, low: int, high: int, gp: int) -> list[tuple[str, int]]:
    """data_copies.tsv (call_copies_rac3.py data_rows): a level function and a global it forms that
    pairs with two addresses of another level, or that a small accessor forms."""
    pairs, users, out = {}, {}, set()
    for name, size, places in programs.table:
        if not name.startswith("func_L") or len(places) < 2 or size < 8:
            continue
        home = int(name[6:8])
        codes = {level: code for level, _, code in programs.copies(name, size, places)}
        if home not in codes:
            continue
        canon = formed(codes[home], gp)
        if size <= MAX_WRAPPER:
            out.update((name, a) for a in canon.values() if low <= a < high)
        for level, code in codes.items():
            mine = formed(code, gp) if level != home else {}
            for i, address in canon.items():
                # A global below the moving range is where the executable has it, in every program: a copy that
                # forms another there is another accessor of the same shape (func_L00_005D72D0 sets 0x0021DADC, its
                # copy in level 1 0x0021E660).
                if 0x00100000 <= address < low and mine.get(i, address) != address and codes[home][i] >> 26 != 0x0F:
                    out.add((name, address))
                if low <= address < high and i in mine:
                    pairs.setdefault((home, level, address), set()).add(mine[i])
                    users.setdefault((home, address), set()).add(name)
    for (home, _, address), seen in pairs.items():
        if len(seen) > 1:
            out |= {(user, address) for user in users[(home, address)]}
    return sorted(out)


def borrowed(programs: Programs, source: Path, low: int, high: int, gp: int) -> list[tuple[str, int, int, int]]:
    """data_copies.tsv's rows of four columns: a function whose only C in the decompilation is one copy's
    (func_L00_00568C00 for the main image's func_00414308, func_FB_00547028 for func_00548398), and each global
    that copy forms, with the program it is of. The name has one place, so its globals would stay that program's
    wherever the function runs (level 99's 0x0021EDC4 in the main image, which keeps the word at 0x0021EDD4)."""
    placed = {name: places for name, _, places in programs.table}
    sizes = {name: size for name, size, _ in programs.table}
    c = {rac4_view.own_name(row[0]): row[1] for row in rac4_view._rows(source / "config/us/map.tsv") if row[2] == "match"}
    out = set()
    for name, file in c.items():
        if not name.startswith("func_L") or name in placed:
            continue
        home, at = int(name[6:8]), int(name[9:17], 16)
        row = programs.names.get((home, at))
        if row is None or row == name or row in c or len(programs.copies(row, sizes[row], placed[row])) < 2:
            continue
        code = words(programs.code[home], at, sizes[row])
        said = {int(a, 16) for a in re.findall(r"\bD_(?:(?:L\d\d|FB)_)?([0-9A-F]{8})", (source / file).read_text())}
        out |= {(name, address, home, address) for address in formed(code or (), gp).values()
                if low <= address < high and address in said}
    return sorted(out)


def strayed(programs: Programs, source: Path, low: int, high: int, gp: int) -> list[tuple[str, int, int, int, int]]:
    """data_copies.tsv's rows of four columns too: a global the C of a level function names in a level whose copy of
    the function does not form it, when another level's copy does: the file is named after one level and its globals
    after another's code (func_L01_00577C70 says level 0's D_0023EB40, the collision's place, for level 1's
    0x00242340). A copy that forms the start of a record only with a field's offset added counts as forming it.
    Last in a row, for strayed_in: the level whose address the C says."""
    placed = {name: (size, places) for name, size, places in programs.table}
    c = {rac4_view.own_name(row[0]): row[1] for row in rac4_view._rows(source / "config/us/map.tsv") if row[2] == "match"}
    out = []
    for name, file in sorted(c.items()):
        if not name.startswith("func_L") or name not in placed:
            continue
        home = int(name[6:8])
        said = {(int(level or home), int(a, 16)) for level, a in
                re.findall(r"\bD_(?:L(\d\d)_)?([0-9A-F]{8})", (source / file).read_text())}
        said = {(level, address) for level, address in said if low <= address < high}
        if not said:
            continue
        size, places = placed[name]
        forms = {level: set(formed(code, gp).values()) for level, _, code in programs.copies(name, size, places)}
        for level, address in sorted(said):
            if any(address <= a < address + 0x100 for a in forms.get(level, ())):
                continue
            theirs = sorted(other for other, found in forms.items() if address in found and other != MAIN)
            if theirs:
                out.append((name, address, theirs[0], address, level))
    return out


def first_names():
    """rac4-pal's tables of the first release's names (release_rac4.py): addresses, functions by name, and the files
    whose copy of a function is left out."""
    from translator.match import release_rac4 as rel  # it needs none of this file's
    facts = json.loads((rel.RELEASE / "release/release.json").read_text(encoding="utf-8"))
    table = json.loads((rel.RELEASE / "release/release_names.json").read_text(encoding="utf-8"))
    return rel.Addresses(rel.rows(rel.RELEASE / "release/addresses.tsv"), facts.get("addresses", {})), table["names"], table["gone_in"]


def aligned(first: Programs, release: Programs, source: Path, first_gp: int, gp: int) -> list[tuple[int, int, int, int, int]]:
    """(program, the first release's address, the last one's, how much further on this one has them, how many functions
    say one) of the addresses release_rac4.py has no run of proven fields for: what a function whose code is another here (its numbers of 50 frames a second)
    forms at the instruction that is the same on both discs. Only those near an address the C or the port's says."""
    from translator.match import release_rac4 as rel
    addresses, functions, _ = first_names()

    def everywhere(name: str, places: list[tuple[int, int]]) -> list[tuple[int, int]]:
        # (The catalogue has the levels' places; the main image's is the name's.)
        return places if name.startswith("func_L") else [*places, (MAIN, int(name[5:13], 16))]

    here = {name: (size, everywhere(name, places)) for name, size, places in release.table}
    votes: dict[tuple[int, int], Counter] = {}
    for name, size, places in first.table:
        function = functions.get(name, name)
        if function not in here or size < 8:
            continue
        mine = here[function]
        for level, at in everywhere(name, places):
            unknown = addresses.at(level, at)
            found = [a for program, a in mine[1] if program == level and (unknown is None or a == unknown)]
            if len(found) != 1:
                continue
            a, b = words(first.code[level], at, size), words(release.code[level], found[0], mine[0])
            if a is None or b is None:
                continue
            def says(code: tuple[int, ...], base: int) -> dict[int, int]:
                return formed(code, base) | {i: (w & 0x3FFFFFF) << 2 for i, w in enumerate(code) if w >> 26 == 3}

            theirs = {i: v for i, v in says(a, first_gp).items() if rel.MEMORY.start <= v < rel.MEMORY.stop and addresses.at(level, v) is None}
            if not theirs:
                continue
            ours = says(b, gp)
            match = difflib.SequenceMatcher(None, [masked(w) for w in a], [masked(w) for w in b], autojunk=False)
            for i, j, n in match.get_matching_blocks():
                for k in range(n):
                    if i + k in theirs and j + k in ours:
                        address = theirs[i + k]
                        votes.setdefault((level if rel.moves(address) else MAIN, address), Counter())[ours[j + k]] += 1
    said: set[int] = set()
    for path in [*(source / "src").rglob("*.[ch]"), *(source / "include").rglob("*.h"), *(rel.PRIMARY).rglob("*.[ch]"), *(rel.PRIMARY).rglob("*.tsv")]:
        said.update(int(a, 16) for a in re.findall(r"\b(?:D|func)_(?:(?:L\d\d|FB)_)?([0-9A-F]{6,8})|0x(00[0-9A-F]{6})u?\b", path.read_text(errors="replace"))
                    for a in a if a)
    near = {(a >> 8) + k for a in said for k in (-1, 0, 1)}
    out = []
    for (program, address), found in sorted(votes.items()):
        (best, count), *others = found.most_common(2)
        if others and others[0][1] * 2 > count:
            continue  # the functions do not agree
        if address >> 8 not in near:
            continue
        # Between two that are near and moved alike is a field of a record whose others the code forms.
        if out and out[-1][0] == program and address - out[-1][2] < 0x100 and out[-1][3] == best - address:
            program, start, _, shift, before = out.pop()
            out.append((program, start, address, shift, max(before, count)))
        else:
            out.append((program, address, address, best - address, count))
    return out


def refiled(release: Programs, source: Path, low: int, high: int, gp: int) -> list[tuple[str, int, int, int]]:
    """data_copies.tsv's rows of four columns in a release whose catalogue folds copies the first one's does not: the
    C is a level's file, and the function it is there is named after another program (func_L02_004DC448 is
    func_L01_00527280 on PAL). Its globals are the file's level's, not that program's."""
    addresses, functions, gone = first_names()
    placed = {name: (size, places) for name, size, places in release.table}
    paths, out = rac4_view.paths(source), []
    for row in rac4_view._rows(source / "config/us/map.tsv"):
        name, file = rac4_view.own_name(row[0]), row[1]
        function = functions.get(name, name)
        if row[2] != "match" or not name.startswith("func_L") or function not in placed or name[:8] == function[:8] \
                or paths.get(file, file) in gone.get(name, []) + gone.get(function, []):
            continue
        home, (size, places) = int(name[6:8]), placed[function]
        theirs = int(function[6:8]) if function.startswith("func_L") else MAIN
        forms = {level: set(formed(code, gp).values()) for level, _, code in release.copies(function, size, places)}
        for level, digits in set(re.findall(r"\bD_(?:L(\d\d)_)?([0-9A-F]{8})", rac4_view.own_name((source / file).read_text()))):
            named = int(level or home)
            at = addresses.at(named, int(digits, 16))
            if at is None or not low <= at < high or any(at <= a < at + 0x100 for a in forms.get(theirs, ())):
                continue
            # A prefix can describe the US spelling only. Use the PAL copy
            # that actually loads this address and ignore unused declarations.
            for owner in (named, home):
                if at in forms.get(owner, ()):
                    out.append((function, at, owner, at))
                    break
    return out


def strayed_in(release: Programs, primary: list[tuple[str, int, int, int, int]], gp: int) -> list[tuple[str, int, int, int]]:
    """strayed's rows of the first release (PRIMARY) in a RELEASE's addresses: the address its C says, as
    release_rac4.py writes the name in the file's level, and the one of the level that forms it, which its own copy
    of the function there has to form."""
    addresses, functions, _ = first_names()
    placed = {name: (size, places) for name, size, places in release.table}
    out = []
    for name, address, home, own, said in primary:
        here, theirs, function = addresses.at(said, address), addresses.at(home, own), functions.get(name, name)
        if function not in placed:
            raise SystemExit(f"data_copies: {name} has no place on PAL")
        size, places = placed[function]
        forms = {level: set(formed(code, gp).values()) for level, _, code in release.copies(function, size, places)}
        if theirs not in forms.get(home, ()):
            raise SystemExit(f"data_copies: {name}: level {home}'s {own:08X} is {theirs and hex(theirs)} on PAL, which "
                             f"{function} does not form there")
        if here is None:
            raise SystemExit(f"data_copies: {name}: PAL has no address for level {said}'s {address:08X}, so the C has a dead name")
        out.append((function, here, home, theirs))
    return out


def misnamed(programs: Programs, source: Path, text: str, split: list) -> list[str]:
    """Follow the same jal as the primary, using the names the caller's C actually gets.

    The per-file relocation may already repair the name. A level variant of that
    named function is handled by the regular copy tables, as for any other call.
    Looking up the callee by address alone can find a different call of the same
    shape, even in the same caller (L01_005CE1B8, words 22 and 26).
    """
    from translator.match import release_carry_rac3
    from translator.match import release_rac4 as rel
    table = rel.release.Release.load(rel.RELEASE / "release/release_names.json")
    read = {rac4_view.own_name(name): file for name, file, status, *_ in rel.rows(source / "config/us/map.tsv") if status == "match"}
    files = {name: rel.viewed(file) for name, file in read.items()}
    # Two of the primary's functions can be one here (L02_0066D3C8 and L14_0067B0E0): hostgen keeps the first file's.
    defines: dict[str, str] = {}
    for name, file in sorted(files.items(), key=lambda item: item[1]):
        if file not in table.gone_in.get(name, ()):
            defines.setdefault(table.text(name, file), file)
    roots = {variant: name for name, variant, _ in split}
    places = {name: (size, dict(at)) for name, size, at in programs.table}
    first = Programs(source)
    out = {}
    for line in text.splitlines():
        if not line or line.startswith("#"):
            continue
        row = line.split("\t")
        caller, _, home, canon, size, own, exe, at = row
        file = files[caller]
        if file in table.gone_in.get(caller, ()):
            continue  # PAL reads its own file instead
        if defines[table.text(caller, file)] != file:
            continue
        level = int(home)
        code = words(first.code[level], int(canon, 16), int(size))
        if int(exe, 16) or not code or any(jal_target(code[int(i)]) != int(own, 16) for i in at.split(",")):
            raise ValueError(f"misnamed_calls: check the primary's row: {line}")
        [carried] = release_carry_rac3.misnamed_calls(
            [row], lambda name: table.text(name, file), places,
            lambda p, a, n: words(first.code[p], a, n), lambda p, a, n: words(programs.code[p], a, n))
        here, called = carried[:2]
        target = programs.name(level, int(carried[5], 16))
        if roots.get(target, target) == called:
            continue  # the file's own name already reaches this family
        if called not in table.text((source / read[caller]).read_text(encoding="utf-8", errors="surrogateescape"), file):
            continue  # the primary's row names the callee as its relocations do, which PAL's file does not
        if out.setdefault((here, called), carried) != carried:
            raise ValueError(f"misnamed_calls: two targets for {here} -> {called}")
    return ["\t".join(row) for row in out.values()]


def variant_calls(programs: Programs, split: list) -> list[tuple[str, list[str]]]:
    """(variant, the functions its code calls, by their own names) at its first place."""
    names = dict(programs.names)
    for _, variant, places in split:
        names.update(dict.fromkeys(places, variant))
    sizes = {name: size for name, size, _ in programs.table}
    out = []
    for name, variant, places in split:
        level, at = places[0]
        targets = [(w & 0x3FFFFFF) << 2 for w in words(programs.code[level], at, sizes[name]) or () if w >> 26 in (2, 3)]
        found = [names.get((level, to)) or programs.name(level, to) for to in targets if not at <= to < at + sizes[name]]
        out.append((variant, sorted({f for f in found if not f.startswith("?")})))
    return sorted(o for o in out if o[1])


def generate(source: Path, game: Path) -> dict[Path, str]:
    """Read the programs once and return each destination and its table for writing or checking."""
    with rac4_view.by_address(source.resolve()) as plain:
        return _generate(plain, game)


def _generate(source: Path, game: Path) -> dict[Path, str]:
    """generate's work on the decompilation by address (rac4_view.by_address)."""
    config = json.loads(game.read_text())
    programs = Programs(source, config.get("release", {}).get("version", "us"))
    folder = game.parent / "tables"
    out = {}
    split = programs.split()
    variants, copies = tables(programs)
    families = {name: set(places) | ({(MAIN, int(name[5:], 16))} if re.fullmatch(r"func_[0-9A-F]{8}", name) else set())
                for name, _, places in programs.table}
    parted = {name for name, *_ in split}
    for name, _, places in split:
        families.setdefault(name, set()).update(places)
    several = {name: places for name, places in families.items()
               if name in parted or len({level for level, _ in places}) < len(places)}
    folds = folded(programs, several)
    moved = (*config["relocate"], int(config["asm"]["gp"], 0))
    globals_ = data(programs, *moved)
    borrowed_ = set(borrowed(programs, source, *moved))
    # The C says the first release's addresses, which only its own programs can be asked about.
    if not config.get("release"):
        borrowed_ |= {row[:4] for row in strayed(programs, source, *moved)}
    else:
        first = json.loads(((game.parent / config["host_shared"][0]).resolve().parent / "hostgen.json").read_text())
        borrowed_ |= set(strayed_in(programs, strayed(Programs(source, "us"), source, *first["relocate"],
                                                      int(first["asm"]["gp"], 0)), moved[2]))
        known = {row[:2] for row in borrowed_}  # by what the code forms: surer than the level the C says
        borrowed_ |= {row for row in refiled(programs, source, *moved) if row[:2] not in known}
    borrowed_ = sorted(borrowed_)
    out[folder / "split_places.tsv"] = (f"# function\tvariant\tplaces -- {NAME}\n" + "".join(
        f"{name}\t{variant}\t{','.join(f'{level:02d}:{at:08X}' for level, at in places)}\n" for name, variant, places in split))
    out[folder / "variant_callees.tsv"] = (VARIANT_HEADER.replace("port/trespasser/translator/links/variant_callees.py", NAME)
                                          + "".join(row + "\n" for row in variants))
    out[folder / "call_copies.tsv"] = (f"# caller\tcallee\thome\tcanon\tsize\town\texe\twords -- {NAME}\n"
                                      + "".join(row + "\n" for row in copies))
    out[folder / "folded_calls.tsv"] = (f"# caller\tfunction\tk\thome\tcanon\tsize\town\texe\tcalls -- {NAME}\n" + "".join(
        f"{name}\t{function}\t{k}\t{home}\t{canon:08X}\t{size}\t{own:08X}\t{exe:08X}\t{calls}\n"
        for name, function, k, home, canon, size, own, exe, calls in folds))
    out[folder / "data_copies.tsv"] = (f"# Written by {NAME} from the level programs; do not edit.\n"
                                      + "".join(f"{name}\t{address:08X}\n" for name, address in globals_)
                                      + "".join(f"{name}\t{address:08X}\t{home}\t{own:08X}\n"
                                                      for name, address, home, own in borrowed_))
    if config.get("release"):
        primary = (game.parent / config["host_shared"][0]).resolve().parent / "tables/misnamed_calls.tsv"
        rows = misnamed(programs, source, primary.read_text(), split)
        found = aligned(Programs(source, "us"), programs, source, int(first["asm"]["gp"], 0), moved[2])
        out[folder.parent / "release/aligned.tsv"] = (
            f"# What functions whose code differs say of the addresses release/addresses.tsv has no run for -- {NAME}\n"
            "# program\tfirst\tlast\tshift\tfunctions\n" + "".join(f"{p}\t{a:08X}\t{b:08X}\t{shift:#x}\t{n}\n" for p, a, b, shift, n in found))
        out[folder.parent / "release/variant_calls.tsv"] = (
            f"# What each variant of split_places.tsv calls (release_rac4.py's check of its row) -- {NAME}\n# variant\tfunctions\n"
            + "".join(f"{name}\t{','.join(functions)}\n" for name, functions in variant_calls(programs, split)))
        out[folder / "misnamed_calls.tsv"] = (
            f"# Calls whose C names another function than the disc's code calls: the primary's, here -- {NAME}\n"
            "# caller\tcallee\thome\tcanon\tsize\town\texe\twords\n" + "".join(row + "\n" for row in rows))
    print(f"split_places: {len(split)} variants of {len({name for name, *_ in split})} functions; variant_callees: {len(variants)} rows; call_copies: {len(copies)} rows, "
          f"{len({r.split(chr(9))[0] for r in copies})} callers; data_copies: {len(globals_) + len(borrowed_)} rows", file=sys.stderr)
    return out


def main() -> int:
    """Writes the tables beside the game's hostgen.json."""
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--source", type=Path, required=True)
    ap.add_argument("--game", type=Path, required=True, help="the game's hostgen.json: its relocated range and $gp")
    args = ap.parse_args()
    for path, text in generate(args.source, args.game).items():
        path.parent.mkdir(exist_ok=True)
        path.write_text(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
