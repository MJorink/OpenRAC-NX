#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Compares every message of Deadlocked, as the running game has it, with the texts on the disc.

    python3 port/tools/game_checks/rac4/texts.py DISC found TEXTS [TEXTS ...]
    python3 port/tools/game_checks/rac4/texts.py DISC log MENU_LOG [MENU_LOG ...]
    python3 port/tools/game_checks/rac4/texts.py DISC calls DECOMP

DISC is the disc image. Each level's gameplay file holds eight blocks of texts, one a language, in
the header's words 3 to 10: a count, a size, then 16 bytes a text (its offset, its number, the
numbers of its variants, its speech), then the strings.

- found  TEXTS is what a run wrote with OPENRAC_RAC4_TEXTS (host/text_check.c): every number the
         game's own lookup finds in a level. All of a block's must be there, byte for byte, and
         nothing else.
- log    MENU_LOG is a run's OPENRAC_RAC4_MENU_LOG: every string the font printed. One is right when
         it is a text of the disc, a line of one, or made of words and numbers of them (a name, a
         sum, a filled-in form). Any other is rubbish or unknown and reported once, with its frame.
- calls  every number the C names in a call that shows a text must be one the disc has.

What is right and still reported goes into texts_allow.tsv beside this file with its reason. Exit
status 0 when nothing but that is found.
"""

from __future__ import annotations

import re
import struct
import sys
from collections import Counter
from pathlib import Path

ALLOW = Path(__file__).with_name("texts_allow.tsv")
BLOCKS = range(3, 11)          # the gameplay header's words, one a language
ENTRY = struct.Struct("<ihhhhHh")
ESCAPE = re.compile(rb"\\x([0-9A-F]{2})")
PRINT = re.compile(rb"(-?\d+),(-?\d+)\|([^\t]*)")
WORD = re.compile(rb"(?:[A-Za-z']|[\x80-\xff].|\x19)+", re.DOTALL)
PAIR = re.compile(rb"[\x80-\xff].", re.DOTALL)
FORM = re.compile(rb"%[-+ 0#]*\d*(?:\.\d+)?[a-zA-Z]")
# The calls that take a text's number: the function and which argument it is.
CALLS = {"func_0045E038": 0, "func_0045E080": 0, "func_00496CB0": 1, "func_0047B7F8": 2}
NUMBER = re.compile(r"0[xX][0-9A-Fa-f]+|\d+")


def block(data: bytes, at: int) -> dict[int, bytes | None]:
    """The texts of the block at AT by number; the first of a number counts, as in the game. None: a
    number without a text. Its offset is 0, so the game's pointer is the head of the table itself."""
    count, size = struct.unpack_from("<2i", data, at)
    start, texts = at + 8, {}
    if count < 0 or 16 * count > size or start + size > len(data):
        raise ValueError(f"no block of texts at {at:#x}")
    for i in range(count):
        offset, number = ENTRY.unpack_from(data, start + ENTRY.size * i)[:2]
        end = data.index(b"\0", start + offset)
        texts.setdefault(number, data[start + offset:end] if offset != 0 else None)
    return texts


def blocks(gameplay: bytes) -> list[dict[int, bytes]]:
    """A level's texts, one dict a language."""
    header = struct.unpack_from("<11I", gameplay)
    return [block(gameplay, header[word]) for word in BLOCKS]


class DiscTexts:
    """The texts of the disc at PATH, level by level as they are asked for."""

    def __init__(self, path: Path):
        sys.path.insert(1, str(Path(__file__).resolve().parents[4] / "extractor"))
        import level
        import wads
        from disc import Disc
        disc = Disc(path)
        version = wads.identify(disc)
        if version is None or version.game != "rac4":
            raise SystemExit(f"{path} is not a disc of Deadlocked")
        self.reader, self.source = level, wads.WadDisc(disc, version)
        self.entries = {e["id"]: e for e in self.source.levels() if "level" in e}
        self.known: dict[int, list[dict[int, bytes]]] = {}

    def level(self, number: int) -> list[dict[int, bytes]]:
        if number not in self.known:
            stored = self.reader.wad_level_data(self.source, self.entries[number])
            self.known[number] = blocks(self.reader.decoded(stored["gameplay_core"]))
        return self.known[number]


def shown(text: bytes | None) -> str:
    return "no text" if text is None else repr(text)[2:-1]


def check_found(lines, texts_of) -> tuple[list[str], Counter]:
    """The faults of a run's own texts (its LINES), and how many it had for each (level, language)."""
    found: dict[tuple[int, int], dict[int, bytes]] = {}
    for line in lines:
        level, language, number, *text = line.split(" ")
        text = text[0].strip() if text else ""
        found.setdefault((int(level), int(language)), {})[int(number)] = (
            None if text == "-" else bytes.fromhex(text))
    faults = []
    for (level, language), have in sorted(found.items()):
        want = texts_of(level)[language]
        for number in sorted(want.keys() | have.keys()):
            if want.get(number) != have.get(number):
                faults.append(f"level {level} language {language} text {number:#x}: "
                              f"{'nothing' if number not in have else shown(have[number])} for "
                              f"{'nothing' if number not in want else shown(want[number])}")
    return faults, Counter({key: len(have) for key, have in found.items()})


class Known:
    """What a printed string may be made of: the texts of BLOCKS and the words in them."""

    def __init__(self, languages: list[dict[int, bytes]]):
        every = {text for texts in languages for text in texts.values() if text is not None}
        self.all = b"\0" + b"\0".join(sorted(every)) + b"\0"
        self.words = {w.lower() for text in every for w in WORD.findall(FORM.sub(b" ", text))}

    def right(self, text: bytes) -> bool:
        if text.strip(b" ") == b"" or text in self.all:
            return True
        # Codes 0x00 to 0x07 mean nothing to the font but as a letter's second byte: only rubbish has them.
        if any(code < 8 for code in PAIR.sub(b"", text)):
            return False
        return all(word.lower() in self.words for word in WORD.findall(text))


def printed(line: bytes):
    """The strings of a menu log's LINE: (x, y, the bytes printed)."""
    for x, y, text in PRINT.findall(line):
        yield int(x), int(y), ESCAPE.sub(lambda m: bytes([int(m[1], 16)]), text)


def check_log(lines, known: Known, allowed: set[bytes]) -> tuple[list[str], int]:
    """The faults of a menu log and how many different strings it has."""
    seen: set[bytes] = set()
    faults = []
    for line in lines:
        fields = line.split(b"\t", 3)
        for x, y, text in printed(line):
            if text in seen:
                continue
            seen.add(text)
            if text not in allowed and not known.right(text):
                faults.append(f"frame {fields[0].decode()} {fields[2].decode()} at {x},{y}: {shown(text)}")
    return faults, len(seen)


def arguments(source: str, at: int) -> list[str]:
    """The arguments of the call whose bracket opens at AT."""
    depth, start, result = 0, at + 1, []
    for i in range(at, len(source)):
        c = source[i]
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
        if depth == 0 or (depth == 1 and c == ","):
            result.append(source[start:i].strip())
            start = i + 1
            if depth == 0:
                break
    return result


def check_calls(files: dict[str, str], known: dict[int, bytes], names=None) -> tuple[list[str], set[int]]:
    """The calls in FILES (name -> C) that name a text KNOWN has not, and every number they name."""
    names = names or CALLS
    call = re.compile(r"\b(" + "|".join(names) + r")\s*\(")
    faults, numbers = [], set()
    for name, source in sorted(files.items()):
        for match in call.finditer(source):
            values = arguments(source, match.end() - 1)
            place = names[match[1]]
            if place >= len(values):
                continue
            # A choice names each of its texts: c ? 1 : 2.
            for value in values[place].split("?", 1)[-1].split(":"):
                value = value.strip()
                if NUMBER.fullmatch(value):
                    number = int(value, 0)
                    # 0 asks for no text in the prompts' own list.
                    if number == 0:
                        continue
                    numbers.add(number)
                    if known.get(number) is None:
                        faults.append(f"{name}: {match[1]} names text {number:#x}, which the disc has not")
    return faults, numbers


def allowed_texts(path: Path = ALLOW) -> set[bytes]:
    rows = [line.split("\t") for line in path.read_text().splitlines() if line and line[0] != "#"]
    return {ESCAPE.sub(lambda m: bytes([int(m[1], 16)]), row[0].encode()) for row in rows}


def main(arguments_: list[str]) -> int:
    if len(arguments_) < 3 or arguments_[1] not in ("found", "log", "calls"):
        print(__doc__)
        return 2
    disc, kind, paths = DiscTexts(Path(arguments_[0])), arguments_[1], arguments_[2:]
    faults: list[str] = []
    if kind == "found":
        for path in paths:
            with open(path) as lines:
                more, counts = check_found(lines, disc.level)
            faults += more
            for (level, language), count in sorted(counts.items()):
                print(f"{path}: level {level} language {language}: {count} texts")
    elif kind == "log":
        known = Known(disc.level(1) + disc.level(0) + [dict(enumerate(allowed_texts()))])
        for path in paths:
            with open(path, "rb") as lines:
                more, count = check_log(lines, known, allowed_texts())
            print(f"{path}: {count} different strings, {len(more)} wrong")
            faults += [f"{path}: {fault}" for fault in more]
    else:
        files = {str(f.relative_to(paths[0])): f.read_text(errors="replace")
                 for part in ("game", "overlays", "net", "frontbin")
                 for f in (Path(paths[0]) / "src" / part).rglob("*.c")}
        more, numbers = check_calls(files, disc.level(1)[0])
        print(f"{len(numbers)} texts named in the C")
        faults += more
    print("\n".join(faults) or "every text is the disc's")
    return 1 if faults else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
