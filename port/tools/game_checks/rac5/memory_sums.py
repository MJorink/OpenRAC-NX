#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Where two runs of Size Matters part: compares what OPENRAC_MEMORY_SUMS=PREFIX[@BLANK] wrote.

    memory_sums.py A B                    the first blank at which each 64 KB differ
    memory_sums.py A B --words [MOST]     the words that differ in the two memories (PREFIX.ram)

A and B are the two prefixes. Two runs of one build with the same buttons should have no difference."""
import argparse
import struct
import sys
from pathlib import Path

BLOCK = 0x10000  # the bytes a checksum stands for (host/state_sums.c)
BLOCKS = 0x02000000 // BLOCK
ROW = (BLOCKS + 2) * 4  # the main memory's, the scratchpad's, the threads'
SCRATCHPAD = 0x70000000
GAP = 16  # words nearer than this are told together


def name_of(block: int) -> str:
    """What checksum `block` of a row stands for."""
    if block < BLOCKS:
        return f"{block * BLOCK:07X}"

    return ("scratchpad", "threads")[block - BLOCKS]


def first_differences(a: bytes, b: bytes) -> dict[int, tuple[int, int, int]]:
    """For each checksum that differs: the first blank, the last, and how many blanks."""
    found: dict[int, tuple[int, int, int]] = {}

    for blank in range(min(len(a), len(b)) // ROW):
        ours, theirs = a[blank * ROW:(blank + 1) * ROW], b[blank * ROW:(blank + 1) * ROW]

        if ours == theirs:
            continue

        for block in range(BLOCKS + 2):
            if ours[block * 4:block * 4 + 4] != theirs[block * 4:block * 4 + 4]:
                first, _, count = found.get(block, (blank + 1, 0, 0))
                found[block] = (first, blank + 1, count + 1)

    return found


def word_runs(a: bytes, b: bytes) -> list[tuple[int, int]]:
    """The first and the last byte offset of each run of words that differ."""
    runs: list[tuple[int, int]] = []

    for page in range(0, min(len(a), len(b)), 4096):
        if a[page:page + 4096] == b[page:page + 4096]:
            continue

        for at in range(page, page + 4096, 4):
            if a[at:at + 4] == b[at:at + 4]:
                continue

            if runs and at - runs[-1][1] <= GAP:
                runs[-1] = (runs[-1][0], at)
            else:
                runs.append((at, at))

    return runs


def show_words(a: bytes, b: bytes, most: int) -> None:
    """Prints the runs of words that differ, the first eight words of each."""
    runs = word_runs(a, b)
    print(f"{len(runs)} places differ")

    for start, end in runs[:most]:
        address = start if start < 0x02000000 else SCRATCHPAD + start - 0x02000000
        words = range(start, min(end, start + 28) + 4, 4)
        print(f"{address:08X} to {address + end - start + 3:08X}")

        for memory in (a, b):
            print("    " + " ".join(f"{struct.unpack_from('<I', memory, at)[0]:08x}" for at in words))


def main() -> int:
    """Compares the two runs. 1 when they differ."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    parser.add_argument("a")
    parser.add_argument("b")
    parser.add_argument("--words", nargs="?", type=int, const=40, metavar="MOST")
    given = parser.parse_args()

    if given.words is not None:
        a, b = (Path(f"{name}.ram").read_bytes() for name in (given.a, given.b))
        show_words(a, b, given.words)
        return int(a != b)

    a, b = (Path(f"{name}.sums").read_bytes() for name in (given.a, given.b))
    print(f"{len(a) // ROW} and {len(b) // ROW} blanks")
    found = first_differences(a, b)

    for block, (first, last, count) in sorted(found.items(), key=lambda item: item[1]):
        print(f"  {name_of(block):>10}: from blank {first} to {last}, in {count}")

    if not found:
        print("  the same")

    return int(bool(found))


if __name__ == "__main__":
    sys.exit(main())
