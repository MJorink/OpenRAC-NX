#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Compare Deadlocked's translated references to each US overlay's instructions.

    python3 port/tools/game_checks/rac4/copies.py --source games/rac4/decomp \
        --gen build/games/rac4-ntsc/gen [--baserom /path/to/baserom/us]

Reads existing generated C, never regenerates it. No imports from the translator.
Pass --calls for a historical call_copies.tsv. TSV output identifies the program,
caller PC and zero-based instruction word. Nonzero status for mismatches. Rows
prefixed review- are unresolved, including native replacements, computed jumps,
and instructions with no corresponding reference left in C. They do not fail
the check. This checks static destinations, not arguments or reachability.
"""
from __future__ import annotations

import argparse
import re
import struct
import sys
from bisect import bisect_right
from collections import Counter, defaultdict
from functools import lru_cache
from pathlib import Path

MAIN, FRONT = -1, 99
LOW, HIGH, GP = 0x21E180, 0x780000, 0x22597F
GAME = Path(__file__).resolve().parents[3] / "game/rac4-ntsc"


def rows(path):
    for line in path.read_text().splitlines():
        if line and not line.startswith("#"):
            yield line.split("\t")


class Image:
    """Load segments of a little-endian ELF32, indexed by guest address."""

    def __init__(self, path):
        self.data = path.read_bytes()
        table, = struct.unpack_from("<I", self.data, 28)
        stride, count = struct.unpack_from("<HH", self.data, 42)
        self.segments = []
        for i in range(count):
            kind, off, addr, _, size = struct.unpack_from("<5I", self.data, table + i * stride)
            if kind == 1:
                self.segments.append((addr, addr + size, off - addr))
        self.segments.sort(reverse=True)

    def words(self, at, size):
        for base, end, delta in self.segments:
            if base <= at and at + size <= end:
                return struct.unpack_from(f"<{size // 4}I", self.data, at + delta)
        return ()


def catalogue(config, folder):
    images = {MAIN: Image(folder / "main.elf"), FRONT: Image(folder / "frontbin.elf")}
    aliases = {}
    for level, stem, _, _, _, entry, _, first in rows(config / "levels.tsv"):
        level, first = int(level), int(first)
        path = folder / "levels" / (stem + ".elf")
        if first == level:
            images[level] = Image(path)
        elif path.read_bytes() != images[first].data:
            raise ValueError(f"{path}: differs from program {first}")
        aliases[level] = first
    sizes = {}
    groups = defaultdict(list)
    for name, _, size, _, remnant, _, places in rows(config / "functions.tsv"):
        if remnant == "1":
            continue
        for p in places.split(","):
            key = int(p[:2]), int(p[3:], 16)
            groups[name].append(key)
            sizes[key] = int(size)
    twins = dict(rows(config / "frontend_pairs.tsv"))
    for program, section, addr, size, kind in rows(config / "inventory.tsv"):
        if kind == "remnant" or section != ".text" or program not in ("main", "frontbin"):
            continue
        key = MAIN if program == "main" else FRONT, int(addr, 16)
        name = ("func_" if program == "main" else "func_FB_") + addr
        groups[twins.get(name, name)].append(key)
        sizes[key] = int(size)
    shared = {p: n for n, ps in groups.items() if len(ps) > 1 for p in ps}
    return images, sizes, shared, aliases


def register(gen):
    names = {}
    places = defaultdict(lambda: defaultdict(list))
    for line in (gen / "functions.c").read_text().splitlines():
        if line.startswith("static const openrac_fn_entry"):
            level = MAIN if "k_exe" in line else int(line.split("overlay_")[1][:2])
        elif line.startswith("    {0x") and "(openrac_host_fn)" in line:
            addr = int(line[7:15], 16)
            name = line.split("host_fn)")[1].split(",")[0]
            names.setdefault((level, addr), name)
            places[name][level].append(addr)
    return names, places


# The emitted expressions have no user identifiers in their arguments. Read whole
# expressions, so a fallback in a code_formed or folded_address is not a second use.
DEFINITION = re.compile(r"^[\w *]+?\b((?:func_|game_)\w+)\([^;\n]*\)\s*\{", re.M)
TOKEN = re.compile(r"\b((?:func_|game_)\w+|OPENRAC_L?(?:CODE|DATA)|openrac_(?:(?:call|code|data)_in_copy|"
                   r"code_formed|folded_call|folded_address))\(|\b0x00[1-7][0-9A-F]{5}u\b")


def expressions(body):
    end = 0
    for m in TOKEN.finditer(body):
        if m.start() < end:
            continue
        name = m[1]
        if not name:
            yield "raw", int(m[0][2:-1], 16)
        elif name.startswith(("game_", "func_")):
            yield "direct", name
        else:
            end, depth = m.end(), 1
            while depth:
                depth += (body[end] == "(") - (body[end] == ")")
                end += 1
            args = body[m.end():end - 1]
            if name.startswith("openrac_folded"):
                members, rest = args.split("}", 1)
                family = tuple(int(s, 16) for s in re.findall("0x[0-9A-F]+", members))
                size, k = re.search(r", (\d+)u, (\d+)(?:,|$)", rest).groups()
                fallback = next(expressions(rest.split(", " + size + "u, " + k, 1)[1]), None)
                yield name[8:], (family, int(size), int(k), fallback)
            elif name.startswith("OPENRAC_"):
                address = int(re.search("0x[0-9A-F]+", args)[0], 16)
                yield name[-4:].lower(), (int(args.split(",")[0]) if name[8] == "L" else MAIN, address)
            else:
                home, canon, size, _, addr, *_ = args.split(", ")
                yield name[8:], (int(home), int(canon[:-1], 16), int(size[:-1]), int(addr[:-1], 16))


def translated(gen, wanted):
    bodies = {}
    for path in (gen / "units.txt").read_text().splitlines():
        if "/" not in path:
            continue
        text = (gen / path).read_text()
        local = {m[1].removesuffix("__game"): text[m.end():text.index("\n}", m.end())] for m in DEFINITION.finditer(text)}
        for name in local.keys() & wanted:
            pending, seen, found = [name], set(), []
            while pending:
                fn = pending.pop()
                if fn in seen:
                    continue
                seen.add(fn)
                for kind, arg in expressions(local[fn]):
                    if kind == "direct" and (arg.startswith("game_") or arg in local and arg not in wanted):
                        if arg in local:
                            pending.append(arg)
                    else:
                        found.append((kind, arg))
            bodies[name] = (path, found)
    return bodies


def decode(at, code):
    """Direct calls (including tail jumps) and address operands keyed by word.

    Follow upper halves, moves, gp-relative accesses and offsets from complete
    addresses. Forward branch targets inherit the delay slot's registers. A
    likely branch skips the slot on fallthrough. Keep the operand word, not
    just a set of values: two uses of the same symbol can diverge.
    """
    calls, data, fields = {}, {}, set()
    known = {28: (GP, False)}
    targets = {}
    branch = saved = None
    forget = -1
    for i, w in enumerate(code):
        if i == forget:
            known = {r: v for r, v in known.items() if 16 <= r <= 23 or 28 <= r <= 30}
        if branch and i == branch[0]:
            targets[branch[1]] = known.copy()
            branch = None
            if saved is not None:
                known, saved = saved, None
        if i in targets:
            known.update(targets.pop(i))
        op, s, t, rd, fn = w >> 26, w >> 21 & 31, w >> 16 & 31, w >> 11 & 31, w & 63
        imm = (w & 65535) - ((w & 32768) << 1)
        if op == 15:
            known[t] = (w & 65535) << 16, False
        elif op in (2, 3):
            dest = (w & 0x3FFFFFF) << 2
            if op == 3 or not at <= dest < at + len(code) * 4:
                calls[i] = dest
            if op == 3:
                forget = i + 2
        elif op == 1 or 4 <= op <= 7 or 20 <= op <= 23 or op == 17 and s == 8:
            if imm > 0:
                branch = i + 2, i + 1 + imm
                if 20 <= op <= 23 or op in (1, 17) and t & 2:
                    saved = known.copy()
        elif op in (0, 28):
            if not op and fn == 9:
                forget = i + 2
            if not op and fn in (33, 37, 45) and t == 0 and s in known and rd:
                known[rd] = known[s]
            else:
                known.pop(rd, None)
        elif op in (9, 13, 25, 30, 31, 49, 54, 55, 57, 62, 63) or 32 <= op < 48:
            if s in known:
                base, field = known[s]
                addr = base | (w & 65535) if op == 13 else base + imm
                if 0x100000 <= addr < HIGH:
                    data[i] = addr
                    if field:
                        fields.add(i)
                if op in (9, 13, 25):
                    known[t] = addr, True
                    continue
            if op in (9, 13, 25, 30, 55) or 32 <= op <= 39:
                known.pop(t, None)
        elif 8 <= op <= 14 or 24 <= op <= 27:
            known.pop(t, None)
    return calls, data, fields


def scan(images, sizes, shared):
    facts = {}
    for key in sorted(shared):
        level, at = key
        code = images[level].words(at, sizes[key])
        if not code:
            raise ValueError(f"no text at {key}")
        facts[key] = decode(at, code)
    return facts


def by_copy(code):
    """guest.cpp UpperHalves and nearest_in_copy use a simpler straight-line
    walk than the program-wide pair map. Save the high word to read in self.
    """
    upper, found = {}, {}
    for i, w in enumerate(code):
        op, s, t, rd, fn = w >> 26, w >> 21 & 31, w >> 16 & 31, w >> 11 & 31, w & 63
        if op == 15:
            upper[t] = i
        elif op == 0:
            if fn in (33, 37, 45) and t == 0 and s in upper and rd:
                upper[rd] = upper[s]
            elif fn not in (8, 12, 13, 17, 19) and not 24 <= fn <= 31:
                upper.pop(rd, None)
        else:
            if op in (9, 13, 30, 31, 49, 55, 57, 63) or 32 <= op <= 43:
                if s in upper or s == 28 and op != 13:
                    hi = upper.get(s)
                    found[i] = (complete(code, hi, i), hi)
            if 8 <= op <= 14 or 32 <= op <= 39 or op in (26, 27, 30, 55):
                upper.pop(t, None)
    return found


def complete(code, hi, i):
    base = GP if hi is None else (code[hi] & 65535) << 16
    low = code[i] & 65535
    return base | low if code[i] >> 26 == 13 else base + low - ((low & 32768) << 1)


def pairs(facts, names, places, sources, home, level):
    """guest.cpp pair_programs, in source address order. A direct pair
    supersedes an offset from a whole address. Unequal multiplicities require
    agreement of all copies. This is the common path before search_pair.
    """
    direct, derived = {}, {}
    for key in sources[home]:
        _, source, fields = facts[key]
        fn = places[names[key]]
        copies = fn.get(level, ())
        if not copies:
            continue
        if len(copies) == len(fn[home]):
            copies = [copies[fn[home].index(key[1])]]
        refs = [facts[level, a][1] for a in copies if (level, a) in facts]
        if not refs:
            continue
        for i, addr in source.items():
            if not LOW <= addr < HIGH or i not in refs[0]:
                continue
            target = refs[0][i]
            if len(refs) > 1 and any(d.get(i) != target for d in refs[1:]):
                continue
            (derived if i in fields else direct).setdefault(addr, target - addr)
    offsets = derived | direct
    return offsets, sorted(offsets)


def relocated(mapping, address):
    offsets, keys = mapping
    if address in offsets:
        return address + offsets[address]
    i = bisect_right(keys, address)
    if i and address - keys[i - 1] <= 256:
        return address + offsets[keys[i - 1]]
    return None


def switches(image, at, code, operands):
    """Absolute PC tables feeding jr. C switches keep the canonical case
    destinations. Compare destinations in words, including duplicate cases.
    """
    end = at + 4 * len(code)
    for i, word in enumerate(code):
        if word & 0xFC1FFFFF != 8 or word == 0x03E00008:
            continue
        for j in range(i - 1, max(-1, i - 25), -1):
            base = operands.get(j)
            if not base or base & 3:
                continue
            cases = []
            while True:
                entry = image.words(base + len(cases) * 4, 4)
                if not entry or not at <= entry[0] < end or entry[0] & 3:
                    break
                cases.append((entry[0] - at) // 4)
            if len(cases) >= 2:
                yield i, tuple(cases)
                break
        else:
            yield i, ()


def first_jal(code, target):
    return next((i for i, w in enumerate(code) if w == (3 << 26 | target >> 2)), None)


def folded(code, level, family, k, call):
    """The runtime counts matching instructions, not uses in the C."""
    choices = {a & 0xFFFFFF for a in family if a >> 24 in (0, level + 1)}
    high, hits = {}, []
    for i, w in enumerate(code):
        op, s, t = w >> 26, w >> 21 & 31, w >> 16 & 31
        if call and op == 3:
            addr = (w & 0x3FFFFFF) << 2
        elif not call and op in (9, 13) and s in high:
            addr = complete(code, high[s], i)
        else:
            if op == 15:
                high[t] = i
            continue
        if addr in choices:
            if len(hits) == k:
                return addr
            hits.append(addr)
    if call and len(set(hits)) == 1:
        return hits[0]
    return None


def nearest(level, at, family):
    """openrac_guest_nearest, including folded calls with no caller size."""
    here = [v & 0xFFFFFF for v in family if v >> 24 == level + 1]
    fallback = next((v for v in reversed(family) if v >> 24 == 0), family[0] & 0xFFFFFF)
    return min(here, key=lambda v: abs(v - at), default=fallback)


def home_of(name):
    if name.startswith("func_L"):
        return int(name[6:8])
    return FRONT if name.startswith("func_FB_") else MAIN


def hexaddr(value):
    if value is None:
        return "-"
    return f"{value:08X}" if isinstance(value, int) else value


class Audit:
    """The oracle is keyed by (program, PC, instruction index). Only the
    *observed* side uses registrations, generated expressions and table rows.
    """

    def __init__(self, images, sizes, facts, names, places, shared):
        self.images, self.sizes, self.facts = images, sizes, facts
        self.names, self.places = names, places
        self.shared = shared
        self.stats = Counter()
        self.errors = Counter()
        sources = defaultdict(list)
        for key, (_, operands, _) in facts.items():
            if operands and key in names:
                sources[key[0]].append(key)
        self.lookup = lru_cache(None)(lambda h, o: pairs(facts, names, places, sources, h, o))
        self.call_words = lru_cache(4096)(self.call_words)
        self.code = lru_cache(4096)(lambda h, at, size: images[h].words(at, size))
        self.refs = lru_cache(1024)(lambda h, at, size: by_copy(self.code(h, at, size)))

    def code_address(self, home, addr, level):
        if home == level or not LOW <= addr < HIGH:
            return addr
        ps = self.places.get(self.names.get((home, addr)), {})
        if level in ps:
            k = ps[home].index(addr) if len(ps[level]) == len(ps[home]) else 0
            return ps[level][k]
        if home == MAIN:
            target = addr + self.lookup(home, level)[0].get(addr, 0)
            if (level, target) in self.names:
                return target
        return addr

    def resolve(self, kind, value, level, at):
        if kind == "raw":
            return value
        if kind == "code":
            return self.code_address(*value, level)
        if kind.startswith("folded_"):
            family, size, k, fallback = value
            result = folded(self.code(level, at, size), level, family, k, kind == "folded_call")
            if result is None and fallback:
                return self.resolve(*fallback, level, at)
            if result is None and kind == "folded_call":
                return nearest(level, at, family)
            return result
        if kind == "data":
            home, addr = value
            if home == level or not LOW <= addr < HIGH:
                return addr
            mapping = self.lookup(home, level)
            result = relocated(mapping, addr)
            if result is None and home == MAIN and addr + 4095 in mapping[0]:
                return addr + mapping[0][addr + 4095]
            return result
        h, ca, size, addr = value
        canon = self.code(h, ca, size)
        mine = self.code(level, at, size)
        if not canon or not mine:
            return None
        if kind == "data_in_copy":
            refs = self.refs(h, ca, size)
            i = min(refs, key=lambda j: abs(refs[j][0] - addr), default=None)
            if i is not None and abs(refs[i][0] - addr) <= 256:
                base, hi = refs[i]
                return complete(mine, hi, i) + addr - base
            return self.resolve("data", (h, addr), level, at)
        if kind != "call_in_copy":
            fn = self.names.get((h, addr))
            for exact in (True, False):
                for i, (base, hi) in self.refs(h, ca, size).items():
                    if hi is None or canon[i] >> 26 not in (9, 13):
                        continue
                    if base == addr or not exact and fn and self.names.get((h, base)) == fn:
                        return complete(mine, hi, i)
        i = first_jal(canon, addr)
        if i is not None and mine[i] >> 26 == 3:
            return (mine[i] & 0x3FFFFFF) << 2
        return self.code_address(h, addr, level)

    def call_words(self, home, callee):
        """Do not take the table's word list as truth. The C may call two
        distinct getters which are aliases in the table's chosen overlay.
        Match the C name in the caller's own program before that collapse.
        """
        return [i for i, addr in self.facts[home][0].items()
                if self.shared.get((home[0], addr)) == callee
                or addr in self.places.get(callee, {}).get(home[0], ())]

    def check(self, name, home, key, body, labels, source_calls, skip=None):
        level, at = key
        code = self.code(level, at, self.sizes[key])
        calls, data, fields = self.facts[key]
        original = self.facts[home]
        found, pointers, direct, checked = set(), set(), set(), set()
        self.stats["placements"] += 1

        def report(kind, word="-", disc="-", port="-", detail="-"):
            self.errors[kind] += 1
            print(kind, name, level, hexaddr(at), word, hexaddr(disc), hexaddr(port), detail, sep="\t")

        if skip:
            report("review-" + skip)
        for i, cases in switches(self.images[level], at, code, data):
            if not cases:
                report("review-jr", i)
                continue
            self.stats["switches"] += 1
            ref = dict(switches(self.images[home[0]], home[1],
                                self.code(*home, self.sizes[home]), original[1])).get(i)
            if cases != ref:
                report("switch", i, cases, ref)
        if skip:
            return
        for kind, arg in body:
            if kind == "direct":
                direct.add(arg)
                found.update(self.places.get(arg, {}).get(level, ()))
                continue
            actual = self.resolve(kind, arg, level, at)
            self.stats[kind] += 1
            if actual is not None and kind not in ("call_in_copy", "folded_call"):
                # Several UI registrations spell function pointers as D_ symbols.
                pointers.add(actual)
            if kind == "call_in_copy":
                for callee in labels.get(arg, ()):
                    for i in self.call_words(home, callee):
                        if i in calls and calls[i] != actual:
                            report("slot", i, calls[i], actual, callee)
                            checked.add(i)
            if kind == "folded_address" and arg[-1] and arg[-1][0] == "code_in_copy":
                # Check the specific callback's formation even if a different
                # argument already supplied the same destination.
                h, ca, _, addr = arg[-1][1]
                original_addresses = self.facts.get((h, ca), ({}, {}))[1]
                matches = [i for i, a in original_addresses.items() if a == addr and i in data]
                if matches:
                    i = matches[min(arg[2], len(matches) - 1)]
                    if data[i] != actual:
                        report("callback", i, data[i], actual, f"{h}/{addr:08X}")
                        checked.add(i)
            if kind not in ("data", "data_in_copy", "raw"):
                if actual is None:
                    report("review-resolve", detail=kind)
                else:
                    found.add(actual)
                continue
            if kind == "raw":
                found.add(actual)
                (h, ca), addr = home, actual
            elif kind == "data":
                h, addr = arg
                ca = next(iter(self.places[name].get(h, ())), None)
            else:
                h, ca, _, addr = arg
            if (h, ca) not in self.facts:
                report("review-home", port=actual, detail=f"{h}/{addr:08X}")
                continue
            _, src, derived = self.facts[h, ca]
            indices = [i for i in src if i not in derived and src[i] == addr]
            if not indices and kind != "raw":
                # A struct can be named only by a field address (or end + 0xfff).
                near = min((a for i, a in src.items() if i not in derived and addr <= a <= addr + 4095),
                           default=None)
                indices = [i for i in src if i not in derived and src[i] == near]
            if not indices and kind != "raw" and actual not in data.values():
                report("review-symbol", port=actual, detail=f"{h}/{addr:08X}")
            for i in indices:
                self.stats["symbol-words"] += 1
                want = data[i] + addr - src[i] if i in data else None
                if actual != want:
                    uncertain = want is None or actual is None or addr != src[i] or kind == "raw"
                    report("review-data" if uncertain else "symbol", i, want, actual, f"{h}/{addr:08X}")

        for callee in sorted(direct):
            for i in self.call_words(home, callee) or labels.get(callee, ()):
                if i not in calls or not LOW <= calls[i] < HIGH:
                    continue  # resident core or network code
                if calls[i] in self.places.get(callee, {}).get(level, ()):
                    continue
                # Empty hooks have different names but identical effects.
                stub = (0x03E00008, 0)
                other = next(((o, aa[0]) for o, aa in self.places.get(callee, {}).items()), None)
                empty = (self.code(level, calls[i], 8) == stub and other and self.code(*other, 8) == stub)
                report("review-empty" if empty else "direct", i, calls[i], callee)
                checked.add(i)
        others = pointers - set(data.values()) - set(calls.values())
        for i, addr in calls.items():
            self.stats["jumps"] += 1
            target = self.names.get((level, addr), self.names.get((MAIN, addr)))
            if i not in checked and addr not in found and target not in direct:
                symbol = self.shared.get((home[0], original[0].get(i)))
                # A variant reuses another body's C. A tail jump can still
                # name the unsplit executable callee even in a one-place body.
                parent = self.shared[home]
                if parent != name and code[i] >> 26 == 2:
                    base = home_of(parent), int(parent[-8:], 16)
                    old = self.facts.get(base, ({},))[0].get(i)
                    used = self.names.get((base[0], old))
                    if used in direct:
                        report("tail", i, addr, used, target)
                        continue
                # A decompiler helper can inline the entire callee. Require
                # evidence of the named call in the matched source.
                if symbol in source_calls and symbol not in direct:
                    targets = {self.resolve(k, v, level, at) for k, v in body if k in ("call_in_copy", "code")}
                    report("call", i, addr, ",".join(sorted(map(hexaddr, targets))) or "-", symbol)
                else:
                    report("review-call", i, addr, "-", target)
        for i, addr in data.items():
            if i in fields or code[i] >> 26 not in (9, 13, 25) or (level, addr) not in self.names:
                continue
            self.stats["function-addresses"] += 1
            if addr not in pointers and i not in checked:
                # Fixed integer constants can happen to equal a function in one level.
                definite = (home[0], original[1].get(i)) in self.names and others
                report("pointer" if definite else "review-pointer", i, addr,
                       ",".join(map(hexaddr, sorted(others))), self.names[level, addr])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", required=True, type=Path)
    parser.add_argument("--baserom", type=Path)
    parser.add_argument("--gen", required=True, type=Path)
    parser.add_argument("--calls", type=Path, help="call_copies.tsv corresponding to --gen",
                        default=GAME / "tables/call_copies.tsv")
    args = parser.parse_args()
    config = args.source / "config/us"
    images, sizes, shared, aliases = catalogue(config, args.baserom or args.source / "baserom/us")
    names, places = register(args.gen)
    wanted = {n for n, ps in places.items() if any((o, a) in shared for o in ps for a in ps[o])}
    bodies = translated(args.gen, wanted)
    facts = scan(images, sizes, shared)
    audit = Audit(images, sizes, facts, names, places, shared)
    mapping = {r[0]: r[1] for r in rows(config / "map.tsv") if r[2] == "match"}
    stubs = {m[1] for m in DEFINITION.finditer((args.gen / "stubs.c").read_text())}
    hosts = {r[0] for r in rows(GAME / "libraries.tsv")}
    tables = defaultdict(dict)
    for caller, callee, h, ca, size, target, *_ in rows(args.calls):
        tables[caller][callee] = int(h), int(ca, 16), int(size), int(target, 16)
    print("kind\tcaller\tlevel\tpc\tword\tdisc\ttranslated\tdetail")
    for o, a in sorted(shared.keys() - names.keys()):
        print("missing", "-", o, hexaddr(a), "-", "-", "-", "-", sep="\t")
        audit.errors["missing"] += 1
    for name in sorted(wanted):
        ps = [(o, a) for o, aa in places[name].items() for a in aa if (o, a) in shared]
        home = (home_of(name), int(name[-8:], 16))
        if home not in ps:
            home = ps[0]
        body = dict.fromkeys(bodies[name][1]) if name in bodies else None
        source = (args.source / mapping[name]).read_text() if name in mapping else ""
        source_calls = set(re.findall(r"\b(func_\w+)\s*\(", source))
        skip = "opaque" if "DNAS_BEGIN" in source else None
        if body is None:
            skip = "stub" if name in stubs else "host" if name in hosts else "body"
        labels = defaultdict(list)
        for callee, expr in tables[name].items():
            h, ca, size, target = expr
            i = first_jal(audit.code(h, ca, size), target)
            if i is not None:
                labels[callee].append(i)
            if callee in source_calls:
                labels[expr].append(callee)
        for key in ps:
            audit.check(name, home, key, body, labels, source_calls, skip)
    print(f"{len(aliases)} levels, {len(images)} distinct programs including main/front, "
          f"{len(shared)} shared placements, {len(bodies)}/{len(wanted)} bodies", file=sys.stderr)
    print(dict(audit.stats), dict(audit.errors), file=sys.stderr)
    return int(any(not k.startswith("review-") for k in audit.errors))


if __name__ == "__main__":
    sys.exit(main())
