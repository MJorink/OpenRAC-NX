#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 the OpenRAC contributors
"""Deadlocked's catalogue for the mod SDK: its levels, weapons, weapon mods, missions and moby classes, with the
numbers a mod names them by.

    python3 sdk/tools/catalogue_rac4.py write DISC.iso [--decomp DIR]   # regenerate sdk/catalogue/rac4/
    python3 sdk/tools/catalogue_rac4.py check                           # the files agree with each other (no disc)

Where rac1's catalogue (catalogue.py) reads the decompilation alone, this one reads the player's own disc (NTSC-U)
through the extractor: the tables are the game's own. It writes, in sdk/catalogue/rac4/ (shipped with the SDK):

    levels.tsv    each level: its number, its name, whose program it runs
    weapons.tsv   each item: its number, its name in the game, its max ammo and prices
    mods.tsv      each alpha mod, omega mod and special mode, and the weapons that take it
    missions.tsv  each mission: its level and number there, its name, its reward and what it asks for
    skill_points.tsv  each skill point: its key, its level, its name and its bolts
    classes.tsv   each moby class: the levels that have it, its joints, animations and sounds, and the function that
                  updates it (by the decompilation's names, with --decomp)

Only numbers and names go out: no model, sound, text or program of the disc.

It lives with the SDK because it writes the SDK's files, but it reads the disc through extractor/, in this one
direction, as catalogue.py does. Everything but `write` runs without either.
"""
from __future__ import annotations

import argparse
import re
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "sdk" / "catalogue" / "rac4"

# The table of contents' pair of the texts' file, from the boot header's sector (func_00437EB0).
TEXT_BASE, TEXT_FILE = 0x64c, 0x688
# The program's tables, by NTSC-U's addresses: address, bytes a row, rows.
WEAPONS = (0x3df150, 0xb0, 20)       # weapon_defs (func_00548D28)
ALPHA_MODS = (0x3e52b8, 0x38, 9)     # alpha_mod_defs (func_00549AE8); row 0 is no mod
OMEGA_MODS = (0x3e54b0, 0x38, 9)     # omega_mod_defs (func_00549B00)
SPECIAL_MODS = (0x3e56a8, 0x28, 7)   # func_00549B18
MISSION_SETS = (0x3dff68, 0x38, 13)  # a level's missions, first and last (func_0054A980)
MISSIONS = (0x3e0240, 0x60, 120)     # func_0054A998
SKILL_POINTS = (0x3e2f48, 0x30, 189)  # func_0054A9B0
MEDALS = 5                           # a mission can ask for so many medals of one of five kinds (func_0054ADC8)

LEVEL_COLUMNS = ("level", "name", "program")
WEAPON_COLUMNS = ("item", "name", "constant", "gun", "max_ammo", "online_max_ammo", "price", "ammo_price")
MOD_COLUMNS = ("kind", "mod", "name", "weapons", "price")
MISSION_COLUMNS = ("mission", "level", "number", "name", "bolts", "dread_points", "needs_points", "needs_medals",
                   "needs_mission", "unused")
SKILL_POINT_COLUMNS = ("key", "level", "name", "bolts")
CLASS_COLUMNS = ("class", "name", "levels", "missions_only", "joints", "animations", "frames", "sounds", "update")

NO_CLASS = 0xffffffff


def program_of(level: int) -> int:
    """The level whose program LEVEL runs: the two-player story's are the story's, every match's is the first's."""
    return level if level < 20 else level - 20 if level < 41 else 41


def words(data: bytes, at: int = 0, count: int = 1) -> tuple[int, ...]:
    return struct.unpack_from(f"<{count}i", data, at)


def halves(data: bytes, at: int, count: int = 1) -> tuple[int, ...]:
    return struct.unpack_from(f"<{count}H", data, at)


def constant(name: str) -> str:
    """A name as a C constant writes it: "B6-Obliterator" -> B6_OBLITERATOR."""
    return re.sub(r"[^A-Z0-9]+", "_", name.upper()).strip("_")


# ---- The program's tables ----

def text_table(data: bytes) -> dict[int, str]:
    """The texts of one language's unpacked block, by id: rows of 16 bytes (the string's offset, its id, ...) up to the
    first string (func_00437CD8). The game takes the first row of an id."""
    out: dict[int, str] = {}
    for i in range(words(data)[0] >> 4):
        at, ident = struct.unpack_from("<IH", data, 16 * i)
        out.setdefault(ident, data[at:data.index(b"\0", at)].decode("latin-1"))
    return out


def rows_of(program, table: tuple[int, int, int]) -> list[bytes]:
    address, size, count = table
    data = program.at(address, size * count)
    if len(data) != size * count:
        raise ValueError(f"the table at {address:#x} is cut short")
    return [data[i * size:(i + 1) * size] for i in range(count)]


def weapon_rows(program, texts: dict[int, str]) -> list[dict]:
    """The items: +8 the name's text, +0x28 whether it takes ammo and levels up, +0x42 and +0x44 the most it holds,
    +0x50 the price, +0x58 a round's."""
    out = []
    for item, row in enumerate(rows_of(program, WEAPONS)):
        if not item:
            continue  # item 0 is an empty hand
        name = texts.get(halves(row, 8)[0], "")
        ammo, online = halves(row, 0x42, 2)
        out.append({"item": item, "name": name, "constant": constant(name), "gun": int(row[0x28] != 0),
                    "max_ammo": ammo, "online_max_ammo": online, "price": words(row, 0x50)[0],
                    "ammo_price": halves(row, 0x58)[0] if row[0x28] else 0})
    # The game has two Gravity Boots: a constant names one item.
    seen: dict[str, int] = {}
    for w in out:
        seen[w["constant"]] = seen.get(w["constant"], 0) + 1
        if seen[w["constant"]] > 1:
            w["constant"] += f"_{seen[w['constant']]}"
    return out


def mod_rows(program, texts: dict[int, str]) -> list[dict]:
    """The weapon mods. An alpha mod's record: +0xD the ten weapons that take it, +0x20 its name, +0x30 its price. An
    omega mod's: +9, +0x18 and +0x30 (func_004E6048 reads both prices). A special mode's: +9 its one weapon, +0x14 its
    name; it is not sold."""
    out = []
    for kind, table, weapons, count, name, price in (("alpha", ALPHA_MODS, 0xd, 10, 0x20, 0x30),
                                                     ("omega", OMEGA_MODS, 9, 10, 0x18, 0x30),
                                                     ("special", SPECIAL_MODS, 9, 1, 0x14, None)):
        for mod, row in enumerate(rows_of(program, table)):
            if not mod:
                continue
            fits = sorted(set(row[weapons:weapons + count]) - {0})
            out.append({"kind": kind, "mod": mod, "name": texts.get(halves(row, name)[0], ""),
                        "weapons": ",".join(map(str, fits)), "price": words(row, price)[0] if price else 0})
    return out


def mission_rows(program, texts: dict[int, str]) -> list[dict]:
    """The missions of each level's set. A mission's record: +0 its set, +8 its name, +0x18 1 for one the game does not
    offer, +0x1C the Dread Points and +0x20 the bolts it pays, +0x38 the points, +0x3C the kind and +0x44 the count of
    the medals and +0x48 the mission it asks for (0 or -1 none)."""
    missions, out = rows_of(program, MISSIONS), []
    for row in rows_of(program, MISSION_SETS)[1:]:
        level, first, last = words(row)[0], *words(row, 0x10, 2)
        for ident in range(first, min(last, len(missions) - 1) + 1):
            m = missions[ident]
            name = texts.get(halves(m, 8)[0], "").strip()
            unused, points, bolts = words(m, 0x18, 3)
            asks, kind, medals, _, before = words(m, 0x38, 5)
            out.append({"mission": ident, "level": level, "number": ident - first,
                        "name": "" if name == "#" else name, "bolts": bolts, "dread_points": points,
                        "needs_points": asks, "needs_medals": f"{kind}:{medals}" if 0 < kind <= MEDALS else "",
                        "needs_mission": before if before > 0 else "", "unused": int(unused != 0)})
    return out


def skill_point_rows(program, texts: dict[int, str]) -> list[dict]:
    """The skill points. A record: +0 its key, 30 a level (func_L01_0064FAF0), of which 15 are its own; +0xC its name,
    +0x24 its bolts, which the game rounds down to hundreds. The level's and the game's completion have key -1."""
    out = []
    for row in rows_of(program, SKILL_POINTS):
        key, name, bolts = words(row)[0], halves(row, 0xc)[0], words(row, 0x24)[0]
        if key >= 0 and key % 30 < 15:
            out.append({"key": key, "level": key // 30 + 1, "name": texts.get(name, ""), "bolts": bolts // 100 * 100})
    return out


# ---- The levels' moby classes ----

@dataclass
class ClassFacts:
    joints: int
    frames: list[int]                 # each animation's keyframes; 0 for an empty slot
    sounds: int


@dataclass
class ClassRow:
    facts: ClassFacts | None = None
    levels: set[int] = field(default_factory=set)
    own: bool = False                 # in some level's own table, not a mission's alone
    updates: set[str] = field(default_factory=set)


def class_facts(blob: bytes) -> ClassFacts:
    """What a class's header says: +8 its joints, +0xC its animations, listed at +0x48 (a sequence's frame count is its
    byte +0x10), +0xD its sounds."""
    offsets = words(blob, 0x48, blob[0xc]) if blob[0xc] else ()
    frames = [blob[at + 0x10] if 0 < at < len(blob) - 0x10 else 0 for at in offsets]
    return ClassFacts(blob[8], frames, blob[0xd])


def update_table(sections: list[dict], data: bytes) -> dict[int, int]:
    """class -> the address of its update, from a level's program: the section of rows (class, update, record) that
    ends with class -1, its records in the section itself (func_00488BC8). 0: the class has none."""
    for s in sections:
        out: dict[int, int] = {}
        for at in range(s["offset"], s["offset"] + s["bytes"] - 11, 12):
            class_id, update, record = struct.unpack_from("<3I", data, at)
            if class_id == NO_CLASS:
                if out:
                    return out
                break
            if class_id > 0xffff or not s["address"] <= record < s["address"] + s["bytes"]:
                break
            out[class_id] = update
    return {}


class Names:
    """The decompilation's functions by their place in a level, with readable names where it has them."""

    def __init__(self, decomp: Path | None):
        self.symbols: dict[tuple[int, int], str] = {}
        self.readable: dict[str, str] = {}
        if decomp is None:
            return
        for line in (decomp / "config" / "us" / "functions.tsv").read_text().splitlines():
            columns = line.split("\t")
            if line.startswith("#") or len(columns) < 7:
                continue
            for place in columns[6].split(","):
                level, _, address = place.partition(":")
                if level.isdigit():
                    self.symbols[int(level), int(address, 16)] = columns[0]
        table = decomp / "config" / "names.tsv"
        for line in table.read_text().splitlines() if table.is_file() else ():
            columns = line.split("\t")
            if not line.startswith("#") and len(columns) > 1:
                self.readable[columns[0]] = columns[1]

    def update(self, level: int, address: int) -> str:
        return self.symbols.get((program_of(level), address), "")

    def of_class(self, updates: set[str]) -> str:
        """The class's name: its update's, without `_update`; none when its levels' updates disagree."""
        names = {re.sub(r"_update(?:_l\d+)?$", "", self.readable[u]) for u in updates if "_update" in self.readable.get(u, "")}
        return names.pop() if len(names) == 1 else ""


def class_rows(found: dict[int, ClassRow], names: Names) -> list[dict]:
    """The rows of classes.tsv. A function that updates several classes names none of them."""
    shared: dict[str, int] = {}
    for row in found.values():
        for u in row.updates:
            shared[u] = shared.get(u, 0) + 1
    out = []
    for class_id, row in sorted(found.items()):
        facts = row.facts or ClassFacts(0, [], 0)
        out.append({"class": class_id, "name": names.of_class({u for u in row.updates if shared[u] == 1}),
                    "levels": ",".join(map(str, sorted(row.levels))), "missions_only": int(not row.own),
                    "joints": facts.joints, "animations": len(facts.frames),
                    "frames": ",".join(map(str, facts.frames)), "sounds": facts.sounds,
                    "update": ",".join(sorted(row.updates))})
    return out


def read_classes(source, names: Names) -> list[dict]:
    from formats import overlay_sections
    from level import decoded, load_wad_level
    from moby_class import MISSION_CLASSES

    found: dict[int, ClassRow] = {}
    for entry in source.levels():
        level = load_wad_level(source, entry)
        overlay = level.stored["overlay"]
        overlay = decoded(overlay) if overlay[:3] == b"WAD" else overlay
        updates = update_table(overlay_sections(overlay)["sections"], overlay)
        blobs = {class_id: blob for class_id, (blob, _) in level.scene_classes.items() if class_id < MISSION_CLASSES}
        own = {words(row, 4)[0]: words(row)[0] for row in level.table(0x18, 32)}
        blobs.update({class_id: level.block(at) for class_id, at in own.items() if at})
        for class_id in blobs.keys() | own.keys():
            row = found.setdefault(class_id, ClassRow())
            row.levels.add(level.id)
            row.own |= class_id in own
            if class_id in blobs and row.facts is None:
                row.facts = class_facts(blobs[class_id])
            symbol = names.update(level.id, updates.get(class_id, 0))
            if symbol:
                row.updates.add(symbol)
        print(f"level {level.id}: {len(blobs)} classes", file=sys.stderr)
    return class_rows(found, names)


# ---- The files ----

def render(columns: tuple[str, ...], rows: list[dict], about: str) -> str:
    lines = [f"# {line}" for line in about.splitlines()] + ["# " + "\t".join(columns)]
    return "\n".join(lines + ["\t".join(str(row[c]) for c in columns) for row in rows]) + "\n"


def parse(text: str) -> list[dict]:
    lines = text.splitlines()
    comments = [line for line in lines if line.startswith("# ")]
    columns = comments[-1][2:].split("\t")
    return [dict(zip(columns, line.split("\t"), strict=True)) for line in lines if line and not line.startswith("#")]


ABOUT = {
    "levels.tsv": "Deadlocked's levels (sdk/tools/catalogue_rac4.py). program: the level whose program it runs; a\n"
                  "level's function is one hook point in all of them.",
    "weapons.tsv": "Deadlocked's weapons and gadgets (NTSC-U; sdk/tools/catalogue_rac4.py). item: the number the hook\n"
                   "points and an inventory use. constant: OPENRAC_RAC4_ITEM_<constant> in openrac/games/rac4.h.\n"
                   "gun: 1 for one that takes ammo and levels up. price 0: not sold.",
    "mods.tsv": "Deadlocked's weapon mods (NTSC-U; sdk/tools/catalogue_rac4.py). weapons: the items that take it.\n"
                "price 0: not sold.",
    "missions.tsv": "Deadlocked's missions (NTSC-U; sdk/tools/catalogue_rac4.py). number: its number on its level, as\n"
                    "rac4.mission.start takes it. bolts, dread_points: what it pays the first time.\n"
                    "needs_medals: a kind and a count. unused: 1 for one the game never offers.",
    "skill_points.tsv": "Deadlocked's skill points (NTSC-U; sdk/tools/catalogue_rac4.py). key: the number\n"
                        "rac4.skill_point.complete takes.",
    "classes.tsv": "Deadlocked's moby classes (NTSC-U; sdk/tools/catalogue_rac4.py). name: from the function that\n"
                   "updates it, when that is its own (the decompilation's name: it can change).\n"
                   "missions_only: 1 for one only missions bring. animations: its count, frames: the keyframes of\n"
                   "each, 0 for an empty number. sounds: how many it has, from 0 (openrac_api.moby_sound_play).\n"
                   "update: the function or functions, by the decompilation's address names.",
}
COLUMNS = {"levels.tsv": LEVEL_COLUMNS, "weapons.tsv": WEAPON_COLUMNS, "mods.tsv": MOD_COLUMNS,
           "missions.tsv": MISSION_COLUMNS, "skill_points.tsv": SKILL_POINT_COLUMNS,
           "classes.tsv": CLASS_COLUMNS}


def write(disc: Path, decomp: Path | None, out: Path = OUT) -> None:
    sys.path.insert(0, str(ROOT / "extractor"))
    from extract import open_later
    from level import decoded
    from pictures import Program

    _, source = open_later(disc)
    if (source.version.game, source.version.key) != ("rac4", "ntsc"):
        raise SystemExit(f"{disc}: Deadlocked's NTSC-U disc is needed")
    program = Program(source.executable())
    file = source.global_file(TEXT_BASE, TEXT_FILE)
    texts = text_table(decoded(file[words(file)[0]:]))
    import games
    tables = {
        "levels.tsv": [{"level": e["id"], "name": games.RAC4.level_name(e["id"]), "program": program_of(e["id"])}
                       for e in sorted(source.levels(), key=lambda e: e["id"])],
        "weapons.tsv": weapon_rows(program, texts),
        "mods.tsv": mod_rows(program, texts),
        "missions.tsv": mission_rows(program, texts),
        "skill_points.tsv": skill_point_rows(program, texts),
        "classes.tsv": read_classes(source, Names(decomp)),
    }
    out.mkdir(parents=True, exist_ok=True)
    for name, rows in tables.items():
        (out / name).write_text(render(COLUMNS[name], rows, ABOUT[name]), encoding="utf-8")


def problems(folder: Path = OUT, header: Path | None = None) -> list[str]:
    """What the files, and the C header's item constants, disagree on."""
    tables, out = {}, []
    for name, columns in COLUMNS.items():
        path = folder / name
        if not path.is_file():
            return [f"{path} is missing"]
        tables[name] = parse(path.read_text(encoding="utf-8"))
        if tables[name] and tuple(tables[name][0]) != columns:
            out.append(f"{name}: its columns are not {', '.join(columns)}")
    levels = {r["level"] for r in tables["levels.tsv"]}
    items = {r["item"] for r in tables["weapons.tsv"]}
    for name, key in (("levels.tsv", "level"), ("weapons.tsv", "item"), ("weapons.tsv", "constant"),
                      ("missions.tsv", "mission"), ("skill_points.tsv", "key"), ("classes.tsv", "class")):
        values = [r[key] for r in tables[name]]
        out += [f"{name}: {key} {v} is there twice" for v in sorted({v for v in values if values.count(v) > 1})]
    out += [f"levels.tsv: level {r['level']} runs the program of {r['program']}, which is no level"
            for r in tables["levels.tsv"] if r["program"] not in levels]
    out += [f"missions.tsv: mission {r['mission']} is on level {r['level']}, which is no level"
            for r in tables["missions.tsv"] if r["level"] not in levels]
    out += [f"skill_points.tsv: {r['key']} is on level {r['level']}, which is no level"
            for r in tables["skill_points.tsv"] if r["level"] not in levels]
    out += [f"mods.tsv: {r['kind']} mod {r['mod']} fits {w}, which is no item"
            for r in tables["mods.tsv"] for w in r["weapons"].split(",") if w not in items]
    out += [f"classes.tsv: class {r['class']} is in level {v}, which is no level"
            for r in tables["classes.tsv"] for v in r["levels"].split(",") if v not in levels]
    out += [f"classes.tsv: class {r['class']} has {r['animations']} animations but other frames"
            for r in tables["classes.tsv"] if len([f for f in r["frames"].split(",") if f]) != int(r["animations"])]
    header = header or ROOT / "sdk" / "include" / "openrac" / "games" / "rac4.h"
    defined = dict(re.findall(r"^#define OPENRAC_RAC4_ITEM_(\w+) (\d+)$", header.read_text(encoding="utf-8"), re.M))
    named = {r["constant"]: r["item"] for r in tables["weapons.tsv"]}
    out += [f"rac4.h: OPENRAC_RAC4_ITEM_{n} is not the item weapons.tsv says" for n in sorted(defined.keys() ^ named.keys())]
    out += [f"rac4.h: OPENRAC_RAC4_ITEM_{n} is {defined[n]}, weapons.tsv says {named[n]}"
            for n in sorted(defined.keys() & named.keys()) if defined[n] != named[n]]
    return out


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("what", choices=("write", "check"))
    ap.add_argument("disc", nargs="?", type=Path, help="write: the image of your own NTSC-U disc")
    ap.add_argument("--decomp", type=Path, help="write: rac4-decomp's checkout, for the updates' names")
    args = ap.parse_args(argv)
    if args.what == "write":
        if args.disc is None:
            ap.error("write needs the disc's image")
        write(args.disc, args.decomp)
    found = problems()
    print("\n".join(found), file=sys.stderr) if found else None
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
