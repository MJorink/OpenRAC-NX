#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Deadlocked's PAL data at NTSC-U's 60 Hz: the words of its programs that hold a 50 Hz number.

PAL's port runs NTSC-U's code (release_rac4.py, at_60), so what is left of 50 Hz is what the programs hold as data:
speeds, rates and tick counts beside their code. Each word of NTSC-U's programs that is no code is read beside
PAL's (release/addresses.tsv, and by the same words around it throughout .lit and .data), and one is taken where the
two are in the ratio of the two rates: 6:5, or its square for a rate's rate; a whole count of ticks rounded, a word or two halfwords; and
0.99 a tick, which PAL has as 0.988. LAYOUT is what is in the ratio by chance.

    python3 port/trespasser/translator/match/rac4_pal60.py --source <rac4-decomp with its baserom> [--check]

The levels' instance files (the gameplay file and each mission's, in the disc images) are PAL's own too: 0.44 where NTSC-U has
0.36667 (a speed in the settings of the mobys, or an instance's own number), and the seven numbers of a vehicle's handling, as Up Your Arsenal's
(rac3_pal60.py). FILES are those numbers; every other unlike word of the files is a text, an offset, a texture or an
id (compared: all 47 levels, the durations of 755 of their classes' animations, which are the same).

writes port/game/rac4-pal/host/pal60_words.h, which host/pal60.c puts into game memory as a program or a file is loaded.
"""
from __future__ import annotations

import argparse
import bisect
import difflib
import json
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.match import release_rac4 as rel  # noqa: E402
from translator.catalogue import version_relocs_rac4 as relocs  # noqa: E402

OUT = rel.RELEASE / "host/pal60_words.h"
RATIOS = (1.2, 1 / 1.2, 1.44, 1 / 1.44)
LAYOUT = {(0.12, 0.1)}   # a page's height, in a row of others that differ by language (0x003D9254)
DAMPING = (0.99, 0.988)  # what a speed keeps a tick
# The files' numbers, PAL's words and NTSC-U's: 0.44 for 0.36667, and the handling of a vehicle as seven in a row (0.05 alone
# is a number of many other things).
FILES = {(0x3EE147AE,): (0x3EBBBBBC,),
         (0x3B24B5BE, 0x3B24B5BE, 0x3E00ADFD, 0x3A9D4952, 0x3A9D4952, 0x3D75C28F, 0x3C03126F):
         (0x3AE4C389, 0x3AE4C389, 0x3DD67750, 0x3A5A740E, 0x3A5A740E, 0x3D4CCCCD, 0x3BB60B61)}
IMAGES = ("SCUS_974.65.iso", "SCES_532.85.iso")
NEAR, NOISE = 64, 6      # so many unlike words within so many bytes are ciphertext or a program's own table


def number(word: int) -> float:
    return struct.unpack("<f", struct.pack("<I", word))[0]


def ticks(us: int, pal: int) -> bool:
    """Whether PAL is NTSC-U's count of ticks at 50 Hz, rounded either way."""
    return 0 < pal < us < 0x8000 and abs(pal - us * 5 / 6) < 1


def kind(us: int, pal: int) -> str:
    """How two unlike words differ: "time", "number" (another number of the same size) or "other"."""
    a, b = number(us), number(pal)
    if 1e-7 < abs(a) < 1e7 and 1e-7 < abs(b) < 1e7:
        pair = round(a, 6), round(b, 6)
        if pair in LAYOUT:
            return "number"
        return "time" if pair == DAMPING or any(abs(b / a - r) < 3e-3 for r in RATIOS) else "number"
    if 0 < us < 1 << 16 and 0 < pal < 1 << 16:
        return "time" if ticks(us, pal) else "other"
    # Two halfwords (a weapon's waits, at 0x003DC07C and on), each the same or a count of ticks.
    halves = [(us & 0xFFFF, pal & 0xFFFF), (us >> 16, pal >> 16)]
    return "time" if us != pal and all(a == b or ticks(a, b) for a, b in halves) else "other"


def between(us: list[int], pal: list[int]) -> list[tuple[int, int]]:
    """The indexes of the words that stand for each other in two stretches, where the same words are around them."""
    out = []
    for tag, i1, i2, j1, j2 in difflib.SequenceMatcher(None, us, pal, autojunk=len(pal) > 1024).get_opcodes():
        if tag == "replace" and i2 - i1 == j2 - j1:
            out += zip(range(i1, i2), range(j1, j2))
    return out


def differing(base: int, data: bytes, there: int, other: bytes, at) -> list[tuple[int, int, int, int]]:
    """Differences supported by address runs or the words between them, within one data section."""
    pal = [(there, other)]
    out = []
    last = gap = None
    for i in range(0, len(data) - 3, 4):
        a = base + i
        b = at(a)
        if b is None:
            gap = gap or (last and (last[0] + 4, last[1] + 4))
            continue
        if gap and 0 < b - gap[1] < 0x20000:
            words = [struct.unpack_from("<I", data, x - base)[0] for x in range(gap[0], a, 4)]
            theirs = [relocs.word(pal, x) for x in range(gap[1], b, 4)]
            if None not in theirs:
                moved = [(at(w) if w in rel.MEMORY else None) or w for w in words]
                out += [(gap[0] + 4 * x, gap[1] + 4 * y, words[x], theirs[y]) for x, y in between(moved, theirs)]
        last, gap = (a, b), None
        word, = struct.unpack_from("<I", data, i)
        theirs = relocs.word(pal, b)
        if theirs is not None and theirs != word and at(word) != theirs:
            out.append((a, b, word, theirs))
    return out


def timed(rows: list[tuple[int, int, int, int]]) -> list[tuple[int, int, int]]:
    """(PAL's address, PAL's word, NTSC-U's) of the rows that are times, outside what only looks like it."""
    rows = sorted(rows)
    kinds = [kind(us, pal) for *_, us, pal in rows]
    where = [r[0] for r in rows]
    out = []
    for (a, b, us, pal), k in zip(rows, kinds):
        near = range(bisect.bisect_left(where, a - NEAR), bisect.bisect_right(where, a + NEAR))
        if k == "time" and sum(kinds[i] == "other" for i in near) < NOISE:
            out.append((b, pal, us))
    return sorted(out)


def section_times(us: bytes, pal: bytes, base: int, there: int, at) -> list[tuple[int, int, int]]:
    """Align a whole data section, including tables before the first or after the last known address.

    Ignore moved pointers for alignment. Compare the original words even inside
    equal blocks, since packed tick counts can look just like pointers. At an
    insertion take only consecutive times touching either unchanged edge.
    """
    def keys(words):
        return [-1 if 0x100000 <= x < 0x780000 and x % 4 == 0 else x for x in words]

    xs, ys = ([x for x, in struct.iter_unpack("<I", data)] for data in (us, pal))
    rows = set()
    for tag, i, j, k, l in difflib.SequenceMatcher(None, keys(xs), keys(ys)).get_opcodes():
        if j - i == l - k:
            for u, v in zip(range(i, j), range(k, l)):
                x, y = xs[u], ys[v]
                if x != y and at(x) != y and (tag != "equal" or kind(x, y) == "time"):
                    rows.add((base + 4 * u, there + 4 * v, x, y))
        elif tag == "replace":
            for left, right in ((range(i, j), range(k, l)), (range(j - 1, i - 1, -1), range(l - 1, k - 1, -1))):
                for u, v in zip(left, right):
                    x, y = xs[u], ys[v]
                    if kind(x, y) != "time" or at(x) == y:
                        break
                    rows.add((base + 4 * u, there + 4 * v, x, y))
    return timed(list(rows))


def data_sections(source: Path, version: str) -> dict[int, dict[str, tuple[int, bytes]]]:
    """The literal pools and initialized tables of each distinct overlay, without code or vtables."""
    path = source / "baserom" / version
    files = {rel.MAIN: path / "main.elf", rel.rac4_view.FRONT_END: path / "frontbin.elf"}
    for level, directory, *_, first in rel.rows(source / f"config/{version}/levels.tsv"):
        if level == first:
            files[int(level)] = path / "levels" / (directory + ".elf")
    out = {}
    for program, file in files.items():
        elf = relocs.Elf(file.read_bytes())
        out[program] = {name: (elf.sections[i][3], elf.bytes(i)) for i, name in enumerate(elf.names)
                        if name in (".lit", ".data")}
    return out


def words(source: Path) -> list[tuple[int, int, int, int]]:
    """(program, PAL's address, PAL's word, NTSC-U's) of every program."""
    us, pal = (data_sections(source, version) for version in ("us", "pal"))
    facts = json.loads((rel.RELEASE / "release/release.json").read_text(encoding="utf-8"))
    addresses = rel.Addresses(rel.rows(rel.RELEASE / "release/addresses.tsv"), facts.get("addresses", {}))
    out = {}
    for program, sections in us.items():
        def at(address, home=program):
            return addresses.at(home, address)

        for name, (base, data) in sections.items():
            there, other = pal[program][name]
            # Address evidence also finds runs of rates with no unchanged words in between.
            found = differing(base, data, there, other, at)
            for b, y, x in timed(found) + section_times(data, other, base, there, at):
                if out.setdefault((program, b), (y, x)) != (y, x):
                    raise ValueError(f"rac4_pal60: ambiguous time in {program} at {b:08X}")
    return sorted((*place, *pair) for place, pair in out.items())


def instance_files(image: Path) -> dict[tuple[int, int], bytes]:
    """{(level, mission): its instance file, unpacked}, -1 for the level's gameplay file."""
    sys.path.insert(0, str(rel.PORT.parent / "extractor"))
    from disc import Disc  # noqa: E402
    import level  # noqa: E402
    import wads  # noqa: E402
    out = {}
    with Disc(image) as disc:
        source = wads.WadDisc(disc, wads.identify(disc))
        for entry in source.levels():
            number = int(entry["id"])
            out[number, -1] = level.decoded(level.wad_level_data(source, entry)["gameplay_core"])
            out.update({(number, mission): level.decoded(data) for mission, data, _ in source.mission_files(entry) if data})
    return out


def places(data: bytes, words: tuple[int, ...]) -> list[int]:
    """Where DATA holds WORDS in a row."""
    out, find = [], struct.pack(f"<{len(words)}I", *words)
    at = data.find(find)
    while at >= 0:
        if at % 4 == 0:
            out.append(at)
        at = data.find(find, at + 1)
    return out


def file_words(us: dict[tuple[int, int], bytes], pal: dict[tuple[int, int], bytes]) -> list[tuple[int, int, int, int]]:
    """(size of PAL's file, offset in it, PAL's word, NTSC-U's) of the FILES numbers PAL's have in the place of
    NTSC-U's. A file is known by its size; two of one size have to agree."""
    found: dict[int, set] = {}
    for key, data in pal.items():
        table = set()
        for theirs, ours in FILES.items():
            twin = us[key]  # Only NTSC-U has mission 0 of level 41.
            at, was = places(data, theirs), places(twin, ours)
            own = places(twin, theirs)  # what NTSC-U's has too stays (the gameplay file of level 7)
            if len(at) != len(was) + len(own) or (own and was):
                raise SystemExit(f"rac4_pal60: level {key[0]}, mission {key[1]}: {len(at)} of {theirs[0]:08X} for "
                                 f"NTSC-U's {len(was)} of {ours[0]:08X}")
            table |= {(len(data), k + 4 * i, *pair) for k in at if was for i, pair in enumerate(zip(theirs, ours))}
        if found.setdefault(len(data), table) != table:
            raise SystemExit(f"rac4_pal60: two files of {len(data)} bytes with other numbers")
    return sorted(set().union(*found.values()))


def header(table: list[tuple[int, int, int, int]], files: list[tuple[int, int, int, int]]) -> str:
    return "\n".join([
        "/* SPDX-License-Identifier: GPL-3.0-or-later */", "/* Copyright (c) 2026 the OpenRAC contributors */", "",
        "/* Deadlocked's PAL data words that keep a 50 Hz number, and NTSC-U's. Generated by",
        " * port/trespasser/translator/match/rac4_pal60.py; never by hand. */", "#ifndef RAC4_PAL60_WORDS_H", "#define RAC4_PAL60_WORDS_H", "",
        "#include <stdint.h>", "", "/* A word of a program's data. */", "typedef struct {",
        "    int program;   /* its overlay (host/program.c), -1 the boot program */", "    uint32_t at;   /* its address */",
        "    uint32_t pal;  /* PAL's number */", "    uint32_t ntsc; /* NTSC-U's */", "} Pal60Word;", "",
        "/* In the order of the programs. */", "// clang-format off: one word a line, as the tool compares them.",
        "static const Pal60Word kProgramWords[] = {",
        *(f"    {{{program}, 0x{at:08X}u, 0x{pal:08X}u, 0x{us:08X}u}}," for program, at, pal, us in table),
        "};", "// clang-format on", "",
        "/* A word of a level's or a mission's instance file. */", "typedef struct {",
        "    uint32_t size; /* the file's, unpacked */", "    uint32_t at;   /* the word's offset */",
        "    uint32_t pal;  /* PAL's number */", "    uint32_t ntsc; /* NTSC-U's */", "} Pal60FileWord;", "",
        "/* In the order of the files' sizes. */", "// clang-format off: one word a line, as the tool compares them.",
        "static const Pal60FileWord kFileWords[] = {",
        *(f"    {{{size}u, 0x{at:06X}u, 0x{pal:08X}u, 0x{us:08X}u}}," for size, at, pal, us in files),
        "};", "// clang-format on", "", "#endif /* RAC4_PAL60_WORDS_H */", ""])


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--source", type=Path, required=True, help="rac4-decomp, with both discs' programs and images in baserom/")
    ap.add_argument("--check", action="store_true", help="write nothing; fail when the table is out of step")
    args = ap.parse_args(argv)
    table = words(args.source)
    files = file_words(*(instance_files(args.source / "baserom" / name) for name in IMAGES))
    text = header(table, files)
    stale = not OUT.is_file() or OUT.read_text(encoding="utf-8") != text
    if stale and not args.check:
        OUT.write_text(text, encoding="utf-8", newline="\n")
    print(f"{len(table)} words of {len({t[0] for t in table})} programs, {len(files)} of "
          f"{len({t[0] for t in files})} files{', out of step' if stale and args.check else ''}",
          file=sys.stderr)
    return 1 if stale and args.check else 0


if __name__ == "__main__":
    sys.exit(main())
