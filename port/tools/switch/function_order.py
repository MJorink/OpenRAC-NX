#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
#
# Writes the Switch link's function order (platform/switch/function_order/<game>.ld, used by
# cmake/Games.cmake) from a profile: the functions OPENRAC_PC_SAMPLES hit, the most sampled first,
# the game thread's before the pose pool's and the render worker's.
#
#   aarch64-none-elf-nm openrac-<game>.elf > SYMBOLS      (the build that was sampled, not demangled)
#   function_order.py SYMBOLS pc-samples.txt ORDER.ld
import bisect
import collections
import re
import sys

HEADER = """/* Made by port/tools/switch/function_order.py from a profile; see cmake/Games.cmake.
   The start-up code stays first: the loader enters the program at address 0. */
"""


def main():
    symbols, samples, out = sys.argv[1:4]
    names = collections.defaultdict(list)
    with open(symbols, errors="replace") as lines:
        for line in lines:
            p = line.split()
            if len(p) == 3 and p[1] in "TtWw" and not p[2].startswith("$"):
                names[int(p[0], 16)].append(p[2])
    starts = sorted(names)
    hits = {t: collections.Counter() for t in ("window", "pool", "render")}
    current = None
    with open(samples) as lines:
        for line in lines:
            m = re.match(r"window (\d+) thread (\S+)", line)
            if m:
                # The first window is the boot and the level load.
                current = hits.get(m[2]) if int(m[1]) >= 1 else None
            elif current is not None and line.startswith("pc "):
                _, address, n = line.split()
                current[starts[bisect.bisect_right(starts, int(address, 16)) - 1]] += int(n)
    order = {}
    for counts in hits.values():
        for start, _ in counts.most_common():
            for name in names[start]:
                if re.fullmatch(r"[A-Za-z0-9_.$]+", name):
                    order.setdefault(name)
    with open(out, "w", newline="\n") as f:
        f.write(HEADER + ".text : {\n  *(.crt0)\n")
        f.writelines(f"  *(.text.{name})\n" for name in order)
        f.write("}\n")
    print(f"{len(order)} functions")


if __name__ == "__main__":
    main()
