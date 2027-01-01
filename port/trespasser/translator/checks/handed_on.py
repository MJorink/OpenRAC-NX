#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Short calls that hand on a caller's argument whose register the disc's code has written since.

    python3 port/trespasser/translator/checks/handed_on.py <hostgen out> <decomp> [--version us] [--all]

dropped_args.py's other blind spot. Where a call in C passes less than the callee takes, hostgen hands on the
caller's own argument of that register, which the register still held on the console... unless the code wrote it
in between. Deadlocked's func_L00_0071BA48 calls func_L00_00623B50(kind): $a1 holds a count loaded just before,
which the C does not say, and the port passed the function's own second argument, -1.

From hostgen's report ("arguments_handed_on") and the disc's code: each such argument whose register, at every call
of that callee in the caller, cannot hold the caller's argument any more, and what wrote it last. "call": only the
calls made before could have, so nothing sensible was passed. Only those the callee's code reads, but with --all.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.checks.left_args import FLOATS, INTS, Programs, switch, written  # noqa: E402

REGS = {**{r: f"${n}" for r, n in zip(INTS, ("a0", "a1", "a2", "a3", "t0", "t1", "t2", "t3"))},
        **{100 + f: f"$f{f}" for f in FLOATS}}
ENTRY, CALL = -1, -2


def at_calls(words: list[int], base: int) -> dict[int, list[dict[int, frozenset]]]:
    """Target address -> for each jal to it in a function's WORDS (at BASE), where each argument register's value may
    come from: ENTRY, CALL (an earlier call may have left anything there) or the index of an instruction."""
    state: dict[int, dict[int, frozenset]] = {}
    seen: dict[int, dict[int, frozenset]] = {}
    todo = [(0, {r: frozenset((ENTRY,)) for r in REGS})]

    def step(live: dict, i: int) -> dict:
        if not 0 <= i < len(words):
            return live
        g, f = written(words[i])
        return {**live, **{r: frozenset((i,)) for r in (g, 100 + f) if r in REGS}}

    while todo:
        i, live = todo.pop()
        while 0 <= i < len(words):
            known = state.get(i)
            if known is not None:
                merged = {r: known[r] | live[r] for r in REGS}
                if merged == known:
                    break
                live = merged
            state[i] = live
            w = words[i]
            op, rs, rt, fn = w >> 26, w >> 21 & 31, w >> 16 & 31, w & 63
            if op == 0 and fn == 8:
                if rs != 31 and switch(words, i):
                    # A jump table's cases: anywhere in the function with what is known here.
                    after = step(live, i + 1)
                    todo += [(k, after) for k in range(i + 2, len(words)) if k not in state and case_start(words, k)]
                break
            if op in (2, 3) or (op == 0 and fn == 9):
                after = step(live, i + 1)
                if op in (2, 3):
                    target = (base + 4 * i & 0xF0000000) | (w & 0x3FFFFFF) << 2
                    if op == 2 and base <= target < base + 4 * len(words):
                        live, i = after, (target - base) // 4
                        continue
                    seen[i] = {"target": target, **after}
                    if op == 2:
                        break
                live, i = {r: frozenset((CALL,)) for r in REGS}, i + 2
                continue
            likely = op in (0x14, 0x15, 0x16, 0x17) or (op == 1 and rt in (2, 3)) or (op == 0x11 and rs == 8 and rt & 2)
            if op in (4, 5, 6, 7, 0x14, 0x15, 0x16, 0x17) or (op == 1 and rt in (0, 1, 2, 3)) or (op == 0x11 and rs == 8):
                offset = (w & 0xFFFF) - ((w & 0x8000) << 1)
                after = step(live, i + 1)
                todo.append((i + 1 + offset, after))
                if op == 4 and rs == rt:
                    break
                live, i = (live if likely else after), i + 2
                continue
            live, i = step(live, i), i + 1
    out: dict[int, list] = {}
    for _i, at in sorted(seen.items()):
        out.setdefault(at["target"], []).append(at)
    return out


def case_start(words: list[int], k: int) -> bool:
    """Whether a jump table's case may start at K: what comes before leaves (a jump or an always-taken branch and its
    delay slot)."""
    w = words[k - 2]
    return w >> 26 == 2 or (w >> 26 == 4 and w >> 21 & 31 == w >> 16 & 31) or (w >> 26 == 0 and w & 63 == 8)


def findings(report: dict, code, place, every: bool = False) -> list[dict]:
    """The arguments of REPORT's "arguments_handed_on" that the code contradicts. CODE(name): (address, words);
    PLACE(caller, callee): the callee's addresses in the caller's program."""
    out = []
    reads = report.get("c_argument_reads", {})
    for caller, given in sorted(report.get("arguments_handed_on", {}).items()):
        found = code(caller)
        if found is None:
            continue
        calls = at_calls(found[1], found[0])
        for callee, reg in sorted({tuple(g.split()) for g in given}):
            k = int(reg[1:])
            r = (100 + FLOATS[0] if reg[0] == "f" else INTS[0]) + k
            if r not in REGS:
                continue
            reads_it = callee not in reads or k < reads[callee][reg[0] == "f"]
            if not reads_it and not every:
                continue
            sites = [at for a in place(caller, callee) for at in calls.get(a, ())]
            if not sites or any(ENTRY in at[r] for at in sites):
                continue
            by = sorted({i for at in sites for i in at[r]})
            out.append({"caller": caller, "callee": callee, "register": REGS[r], "calls": len(sites),
                        "by": [("call" if i == CALL else f"{found[0] + 4 * i:08X}:{found[1][i]:08X}") for i in by]})
    return out


def main(argv: list[str] | None = None) -> int:
    """Print the findings, those with a value first."""
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("out", type=Path, help="hostgen's output")
    ap.add_argument("decomp", type=Path)
    ap.add_argument("--version", default="us")
    ap.add_argument("--all", action="store_true", help="those the callee's code does not read too")
    args = ap.parse_args(argv)
    report = json.loads((args.out / "report.json").read_text(encoding="utf-8"))
    programs = Programs(args.decomp, args.version)
    in_program: dict[str, dict[str, list[int]]] = {}
    for line in (args.decomp / "config" / args.version / "functions.tsv").read_text(encoding="utf-8").splitlines():
        row = line.split("\t")
        if line.startswith("#") or len(row) < 7:
            continue
        for spot in row[6].split(","):
            level, _, address = spot.partition(":")
            if address:
                in_program.setdefault(f"level_{level}", {}).setdefault(row[0], []).append(int(address, 16))

    def place(caller: str, callee: str) -> list[int]:
        program = programs.places[caller][0]
        own = in_program.get(program, {}).get(callee)
        if own:
            return own
        m = re.fullmatch(r"func_(?:L\d\d_)?([0-9A-F]{8})", callee)
        return [int(m[1], 16)] if m else []

    def code(name: str):
        words = programs.code(name)
        return None if words is None else (programs.places[name][1], words)

    found = findings(report, code, place, args.all)
    found.sort(key=lambda d: (d["by"] == ["call"], d["caller"]))
    for d in found:
        print(f"{d['caller']}\t{d['callee']}\t{d['register']}\t{d['calls']}\t{','.join(d['by'])}")
    print(f"handed_on: {len(found)}, {sum(d['by'] != ['call'] for d in found)} with a value the code puts there",
          file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
