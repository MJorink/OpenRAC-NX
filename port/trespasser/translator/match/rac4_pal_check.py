#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Check Deadlocked's PAL port against both sets of retail programs without building or running the port.

    python3 port/trespasser/translator/match/rac4_pal_check.py --source <decomp> [--full] [--evidence <file.tsv>]

The short check needs config and baserom/{us,pal}. --full also replays the relocation fields
(build/obj), the copy and release generators (src, include) and the unpacked files (both images).
An inferred match is weaker than a direct field. Neither proves that the C uses a datum correctly.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import struct
import sys
from collections import Counter, defaultdict
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.links import copy_tables_rac4 as copies  # noqa: E402
from translator.match import rac4_pal60 as times  # noqa: E402
from translator.match import release_rac4 as rel  # noqa: E402
from translator.catalogue import version_relocs_rac4 as objects  # noqa: E402

PAL, US = rel.RELEASE, rel.PRIMARY
TABLES = PAL / "release"


def require(ok, message):
    if not ok:
        raise ValueError(message)


def compare(files: dict[Path, str]):
    for path, expected in files.items():
        actual = path.read_text(encoding="utf-8")
        if actual != expected:
            line = next((i for i, (a, b) in enumerate(zip(actual.splitlines(True), expected.splitlines(True)), 1)
                         if a != b), min(len(actual.splitlines()), len(expected.splitlines())) + 1)
            raise ValueError(f"{path}:{line}: differs from the discs or primary tables")


def programs(source: Path, version: str):
    """Check even the aliases against the dump manifests. Return the distinct programs, indexed as in the runtime."""
    config = source / "config" / version
    files = [(rel.program_number(name), source / path, digest, entry, None)
             for name, path, digest, _, entry, _ in rel.rows(config / "programs.tsv") if entry != "-"]
    files += [(int(level), source / "baserom" / version / "levels" / (name + ".elf"), digest, entry, int(first))
              for level, name, _, digest, _, entry, _, first in rel.rows(config / "levels.tsv")]
    code, entries, digests = {}, {}, {}
    for level, path, digest, entry, first in files:
        data = path.read_bytes()
        require(hashlib.sha1(data).hexdigest() == digest, f"{path}: different dump")
        pc, = struct.unpack_from("<I", data, 24)
        require(pc == int(entry, 16), f"{path}: e_entry {pc:08X}")
        if first is not None and level != first:
            require(digests[first] == digest, f"{path}: different from level {first}")
            continue
        digests[level], entries[level] = digest, pc
        elf = objects.Elf(data)
        code[level] = [(sec[3], elf.bytes(i)) for i, sec in enumerate(elf.sections) if sec[1] == 1 and sec[3]]
        if level == rel.MAIN:
            text = elf.sections[elf.names.index(".text")]
            entries["MENU_TEXT"], entries["MENU_TEXT_SIZE"] = text[3], text[5]
    return code, entries


def catalogue(source, version):
    """Include the front-end aliases as seen by the shared C."""
    names = {("main", int(row[1], 16)): row[0] for line in rel.rac4_view.executable(source, version).splitlines()
             if (row := line.split("\t"))}
    for line in rel.rac4_view.catalogue(source, version).splitlines():
        if line.startswith("#"):
            continue
        name, *_, places = line.split("\t")
        for place in places.split(","):
            names[program(int(place[:2])), int(place[3:], 16)] = name
    sites = defaultdict(list)
    for place, name in names.items():
        sites[name].append(place)
    return names, sites


def call_sites(source):
    """The copies after splitting, by PAL's names."""
    names = {(rel.program_number(p), a): name for (p, a), name in catalogue(source, "pal")[0].items()}
    for _, variant, places in rel.rows(PAL / "tables/split_places.tsv"):
        for place in places.split(","):
            names[int(place[:2]), int(place[3:], 16)] = variant
    sites = defaultdict(list)
    for place, name in names.items():
        sites[name].append(place)
    return names, sites


def calls(code: dict, rows: list[list[str]], table: str, catalogue=None) -> int:
    """Each row needs a witness at home. Its words are the union across copies, used to check argument shapes."""
    count = 0
    for caller, callee, home, canon, size, target, exe, places in rows:
        body = copies.words(code[int(home)], int(canon, 16), int(size))
        start = f"{table}: {caller} -> {callee}, {home}:{canon}"
        require(body, f"{start}: missing body")
        main = copies.exe_copy(code[rel.MAIN], int(caller[5:], 16), int(size), body) if int(exe, 16) else None
        found = False
        for i in map(int, places.split(",")):
            require(0 <= i < len(body) and copies.jal_target(body[i]), f"{start}: no jal at word {i}")
            if copies.jal_target(body[i]) == int(target, 16) and (
                    not int(exe, 16) or main and copies.jal_target(main[i]) == int(exe, 16)):
                found = True
            else:
                # An explicit misnamed row records only the caller's own jal positions.
                require(catalogue, f"{start}: word {i} does not call {target}")
                names, sites = catalogue
                require(any(names.get((p, copies.jal_target(word))) == callee
                            for p, at in sites[caller] if p != rel.MAIN
                            if (word := objects.word(code[p], at + 4 * i)) is not None),
                        f"{start}: no copy calls this function at word {i}")
            count += 1
        require(found, f"{start}: no call of {target} with main target {exe}")
    return count


def folded_calls(code, rows, names, families):
    """Recount the calls to each family in the home program, including split variants."""
    for caller, callee, k, home, canon, size, target, exe, count in rows:
        p = int(home)
        body = copies.words(code[p], int(canon, 16), int(size))
        where = f"folded_calls: {caller} -> {callee}, {home}:{canon}"
        require(body, f"{where}: missing body")
        hits = []
        for i, word in enumerate(body):
            if address := copies.jal_target(word):
                name = names.get((p, address))
                if families.get(name, name) == callee:
                    hits.append((i, address))
        require(len(hits) == int(count) and 0 <= int(k) < len(hits), f"{where}: wrong count or ordinal")
        i, address = hits[int(k)]
        require(address == int(target, 16), f"{where}: wrong target at word {i}")
        if int(exe, 16):
            main = copies.exe_copy(code[rel.MAIN], int(caller[5:], 16), int(size), body)
            require(main and copies.jal_target(main[i]) == int(exe, 16), f"{where}: wrong main target")


def data_copies(code, rows, sites, sizes, gp):
    """A four-column override must be formed by the specified level, even for a shared symbol."""
    for caller, address, *override in rows:
        p = int(override[0]) if override else int(caller[6:8])
        target = int(override[1] if override else address, 16)
        for level, at in sites[caller]:
            if level != p:
                continue
            size = sizes[program(p)].get(at, 0)
            body = copies.words(code[p], at, size) if size else None
            if body and target in copies.formed(body, gp).values():
                break
        else:
            raise ValueError(f"data_copies: {caller} does not form {target:08X} in {program(p)}")


def chunks(parts: list, start: int):
    """Read the save descriptor list as the game's 00468B40 does."""
    records, total = {}, 16
    for i in range(256):
        row = copies.words(parts, start + i * 16, 16)
        require(row, f"missing save descriptor at {start + i * 16:08X}")
        address, size, key, _ = row
        if not address:
            return records, total
        require(key not in records, f"duplicate save chunk {key}")
        records[key] = size
        total += 8 + ((size + 3) & ~3)
    raise ValueError("unterminated save descriptor list")


def structures(us, pal, host):
    addresses = rel.Addresses(rel.rows(TABLES / "addresses.tsv"), {})
    saves = []
    for folder, parts, shift in ((US, us, 0), (PAL, pal, 0x40)):
        records, total = chunks(parts, 0x3D80F0 + shift)
        header = (folder / "host/rac4_version.h").read_text()
        require(f"#define RAC4_SAVE_GLOBAL_SIZE {total}u" in header and len(records) == 29, f"{folder}: save size")
        require(chunks(parts, 0x3D82D0 + shift) == ({7009: 0x304}, 796), f"{folder}: level save")
        saves.append(records)
    require(saves[0] | {16: saves[0][16] + 12} == saves[1], "unexpected PAL save chunk change")
    for base, count, stride in [(0x3DF150, 20, 0xB0), (0x3E52B8, 9, 56), (0x3E54B0, 9, 56), (0x3E56A8, 7, 40)]:
        moved = translate(host, base)
        for i in range(count):
            a, b = copies.words(us, base + stride * i, stride), copies.words(pal, moved + stride * i, stride)
            require(a and b, f"missing item or mod table at {base:08X}")
            if stride == 0xB0:
                require(addresses.at(rel.MAIN, a[40]) == b[40], f"item {i}: wrong code pointer")
                a, b = (row[:40] + row[41:] for row in (a, b))  # +0xA0 is a code pointer
            require(a == b, f"item or mod {base:08X} row {i} differs")


def palettes(us, pal, host):
    """The 41= entries must agree with the host's level-41 bases and the bytes there."""
    from translator.csource import wide_c
    rooms = [wide_c.rooms(json.loads((folder / "mp/wide.json").read_text()), {},
                          wide_c.read_hand(folder / "mp/wide_c.tsv")) for folder in (US, PAL)]
    for name, row in rooms[0].tables.items():
        if not name.startswith("COLOR_") or 41 not in row.at:  # (COLOR_INDEX is a number, no table)
            continue
        a, b = row.at[41], rooms[1].tables[name].at[41]
        require(translate(host, a) == b, f"{name}: mp_wide.h and wide.json disagree")
        size = row.stride * rooms[0].players
        data = copies.words(us, a, size)
        require(data and data == copies.words(pal, b, size), f"{name}: different colours")


def translate(table, address):
    key = f"0x{address:08X}"
    return int(table.get(key, key), 16)


def lobby_address(folder):
    text = (folder / "host/rac4_version.h").read_text()
    m = re.search(r"^#define RAC4_LOBBY_DATA (0x[0-9A-F]+)u$", text, re.M)
    require(m, f"{folder}: missing lobby flag")
    return int(m[1], 16)


def menu_operands(us, pal, host):
    """The lobby byte and main's glow buffer size share a US address. Check both programs separately."""
    for folder, code, gp, manager, message, lobby, glow in (
            (US, us, 0x22597F, 0x707F28, 0x707FD0, 0x707778, 0x448F98),
            (PAL, pal, 0x2259FF, 0x70BCE8, 0x70BD90, 0x70B538, 0x4495D8)):
        table = host if folder == PAL else {}
        for p, start, positions, expected in (
                (0, manager, (16,), translate(table, 0x220D14)),
                (0, message, (0, 5, 121, 124, 127), translate(table, 0x2209A4)),
                (0, lobby, (1, 175), lobby_address(folder)),
                (rel.MAIN, glow, (46,), translate(table, 0x2209BC))):
            words = copies.words(code[p], start, 4 * (max(positions) + 1))
            operands = copies.formed(words or (), gp)
            for i in positions:
                require(operands.get(i) == expected, f"{folder}: {start:08X} word {i} should form {expected:08X}")


def program(home):
    return "main" if home == rel.MAIN else "frontbin" if home == rel.rac4_view.FRONT_END else f"level_{home:02}"


def raw(facts, addresses, entries, host):
    """Every raw operand in the shared C, including ones the rename tables leave unchanged."""
    yield "rac4_version.h", 0, lobby_address(US), lobby_address(PAL)
    files = [p for p in sorted((US / "host").glob("*.[ch]")) if not (PAL / "host" / p.name).is_file()]
    uses, report = [], {"host_unresolved": {}}
    rel.host_addresses(files + [US / "profile.cpp"], SimpleNamespace(programs=entries, addresses=addresses),
                       facts, report, uses)
    require(not report["host_unresolved"], str(report["host_unresolved"]))
    for file, home, a, b in sorted(set(uses)):
        require(translate(host, a) == b, f"{file}: {a:08X} should be {b:08X}")
        yield file, home, a, b
    config = json.loads((US / "hostgen.json").read_text())
    levels = {row[1]: int(row[0][6:8]) for key in ("hand", "overrides", "own_units")
              for row in rel.rows(US / config[key]) if row[0].startswith("func_L")}
    hand = rel.release_hand.read_names(PAL / "hand/names.tsv")
    for path in sorted((US / "hand").glob("*.c")):
        home = levels.get(path.name, rel.MAIN)
        for word in sorted(rel.release_hand.words(path.read_text())):
            if word.startswith("0x"):
                a = int(word, 16)
                b = translate(hand.get(path.name, {}), a)
                fixed = facts["host_addresses"].get(word)
                expected = int(fixed["is"], 16) if fixed else (a if a in rel.SEED_CONSTANTS else addresses.at(home, a))
                require(expected == b, f"{path.name}: unexpected translation {a:08X} -> {b:08X}")
                yield path.name, home, a, b

    for file in ("hand/hand.tsv", "hand/overrides.tsv"):
        for (name, body), (_, moved) in zip(rel.rows(US / file), rel.rows(PAL / file), strict=True):
            if not body.startswith('#include "port/'):
                continue
            home = int(name[6:8]) if name.startswith("func_L") else rel.MAIN
            old, new = (dict(re.findall(r"(\S+)=(0x[0-9A-Fa-f]+)", line)) for line in (body, moved))
            for key, value in old.items():
                a, b = int(value, 16), int(new[key], 16)
                if a in rel.MEMORY:
                    require(b == (a if a in rel.SEED_CONSTANTS else addresses.at(home, a)),
                            f"{file}: {name} replacement {key} -> {new[key]}")
                    yield f"{file}:{name}", home, a, b


def source_edits(source):
    """Apply the counted edits in memory. Generating the table does not check the old text is still there."""
    files = {rel.viewed(file): file for version in ("us", "pal")
             for _, file, *_ in rel.rows(source / f"config/{version}/map.tsv")}
    table = rel.release.Release.load(TABLES / "release_names.json")
    for unit in table.edits:
        text = (source / files[unit]).read_text()
        table.splice(rel.rac4_view.own_name(text), unit)
    return sum(n for edits in table.edits.values() for _, _, n in edits)


def definitions(source, table, twins, names):
    """Check retained shared definitions against the PAL match map, independently of the caller's spelling."""
    checked = 0
    for old, file, status, alias, where, *_ in rel.rows(source / "config/pal/map.tsv"):
        old, file = rel.rac4_view.own_name(old), rel.viewed(file)
        if status != "match" or where == "-" or where.startswith("loader:") or rel.own_tree(file):
            continue
        if not rel.NAME.fullmatch(old) or file in table.gone_in.get(old, ()):
            continue
        p, _, digits, _ = where.split(",")[0].split(":")
        want = names.get((p, int(digits, 16)), rel.rac4_view.own_name(alias))
        if old in twins:
            want = twins[old]["is"]
        actual = table.text(old, file)
        require(actual == want, f"{file}: {old} becomes {actual}, expected {want}")
        checked += 1
    return checked


def evidence(source, entries, host, direct):
    """Classify the evidence for each spelling in its program, including functions folded into another level."""
    facts = json.loads((TABLES / "release.json").read_text())
    addresses = rel.Addresses(rel.rows(TABLES / "addresses.tsv"), facts["addresses"], rel.rows(TABLES / "aligned.tsv"))
    order = {(p, int(x, 16), int(y, 16)) for p, x, y, _ in rel.rows(TABLES / "twins.tsv")}
    us_names, before = catalogue(source, "us")
    pal_names, after = catalogue(source, "pal")

    def reason(p, a, b):
        if (p, a, b) in direct:
            return "object field or placement"
        if (p, a, b) in order:
            return "instruction order"
        home = rel.program_number(p)
        if addresses.at(home, a) == b:
            if (home, a) in addresses.hand:
                return "manual"
            return "address range"
        return "review"

    for file, home, a, b in raw(facts, addresses, entries, host):
        p = program(home if rel.moves(a) else rel.MAIN)
        why = reason(p, a, b)
        if entries.get(a) == b and file in ("program.c", "boot_program.c"):
            why = "ELF"
        elif f"0x{a:08X}" in facts["host_addresses"] or a in rel.SEED_CONSTANTS:
            why = "constant or boundary"
        yield file, p, f"{a:08X}", f"{b:08X}", why

    table = rel.release.Release.load(TABLES / "release_names.json")
    count = definitions(source, table, facts["twins"], pal_names)
    print(f"{count} shared definitions checked", flush=True)
    for level, names in [(rel.MAIN, table.names), *((int(k), v) for k, v in table.names_in.items())]:
        for name, twin in names.items():
            m, n = rel.NAME.fullmatch(name), rel.NAME.fullmatch(twin)
            if not m or not n:
                yield "names", program(level), name, twin, "marked"
                continue
            x, y = int(m[3], 16), int(n[3], 16)
            p = program(int(m[2]) if m[2] else level if rel.moves(x) else rel.MAIN)
            places = [(p, x, y)]
            if m[1] == "func":
                # A name spelling one copy's address can refer to a whole family.
                canon = name if name in before else us_names.get((p, x))
                if canon in before and twin in after:
                    places = [(q, a, b) for q, a in before[canon] for r, b in after[twin] if q == r] or places
            ranked = [(reason(*place), place) for place in places]
            priority = ["object field or placement", "instruction order", "manual", "address range", "review"]
            why, (p, a, b) = min(ranked, key=lambda pair: priority.index(pair[0]))
            if name in facts["twins"]:
                why = "manual twin"
            yield "names", f"{p}:{a:08X}/{b:08X}", name, twin, why
    measured = {(rel.viewed(file), rel.rac4_view.own_name(old), rel.rac4_view.own_name(new))
                for file, old, new in rel.rows(TABLES / "measured_names.tsv")}
    for file, names in table.units.items():
        for old, new in names.items():
            why = "definition placement"
            if (file, old, new) in measured:
                why = "file relocation" if direct else "measured table"
            yield file, program(rel.unit_program(file)), old, new, why


def text_layout(data: bytes, records: int):
    """A gameplay file's eight language tables, each offset relative to the first record."""
    for at in struct.unpack_from("<8I", data, 12):
        count, = struct.unpack_from("<I", data, at)
        first = at + 8
        require(count == records and first + count * 16 <= len(data), f"invalid language table at {at:#x}")
        offsets = struct.iter_unpack("<I12x", memoryview(data)[first:first + count * 16])
        require(all(first + offset < len(data) for offset, in offsets), f"text outside file at {at:#x}")


def save_folder(template: bytes, header: bytes) -> str:
    """00465F38 (PAL 00466780) fills the folder template from sector 1000."""
    path = bytearray(template)
    region = header[0x12]
    if region in b"EPK":
        path[2] = ord("I") if region == ord("P") else region
    path[3:7] = header[16:20]
    path[8:11] = header[21:24]
    path[11:13] = header[25:27]
    return path[1:].decode("ascii")


def media(image: Path, files, records: int, version: str, address: int, folder: Path):
    """Check the layout read by the movie and streamed bank requests. Compare logical slots, since sectors move."""
    # instance_files has loaded the same extractor for this image.
    from disc import Disc
    import wads

    with Disc(image) as disc:
        source = wads.WadDisc(disc, wads.identify(disc))
        parts, _ = objects.program(image.parent / version / "main.elf")
        template = struct.pack("<5I", *copies.words(parts, address, 20))
        name = save_folder(template, disc.read(1000 * 2048, 2048))
        header = (folder / "host/rac4_version.h").read_text()
        require(f'#define RAC4_SAVE_FOLDER "{name}"' in header, f"{folder}: expected save folder {name}")
        require(f'programs/{image.stem}.records' in header, f"{folder}: boot record name")
        toc = source.toc
        length, base = struct.unpack_from("<II", toc)
        movies = []
        for i, (_, _, sector, size) in enumerate(struct.iter_unpack("<4I", toc[8:length])):
            if size:
                require((base + sector) * 2048 + size <= disc.size, f"{image}: movie {i} outside disc")
                movies.append(i)
        require(movies == list(range(25)), f"{image}: movie slots")
        base, = struct.unpack_from("<I", toc, 0x64C)
        first, sectors = struct.unpack_from("<II", toc, 0x690)
        banks = disc.read((base + first) * 2048, 0x248)
        for offset, size, number in struct.iter_unpack("<IIi", banks[:0x240]):
            if number != -1:
                require(0x248 <= offset and offset + size <= sectors * 2048, f"{image}: bank {number} outside file")
        slots = {}
        for entry in source.levels():
            level = entry["id"]
            slots[level] = (entry["slot"], tuple(len(entry[k]["header"]) for k in ("audio", "level", "scene") if k in entry))
            text_layout(files[level, -1], records)
        require(len(slots) == 47, f"{image}: level slots")
        return slots, banks[:0x240]


def check_files(source):
    images = [source / "baserom" / name for name in times.IMAGES]
    us, pal = map(times.instance_files, images)
    layout = media(images[0], us, 6349, "us", 0x171848, US)
    require(layout == media(images[1], pal, 6370, "pal", 0x1718C8, PAL), "different level slots or streamed bank records")
    require(us.keys() - pal.keys() == {(41, 0)} and not pal.keys() - us.keys(), "different mission inventory")
    return times.file_words(us, pal)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", required=True, type=Path)
    parser.add_argument("--full", action="store_true", help="also replay every generator, including objects and images")
    parser.add_argument("--evidence", type=Path, help="write the evidence classification as TSV")
    args = parser.parse_args(argv)
    source = args.source
    us, before = programs(source, "us")
    pal, after = programs(source, "pal")
    host = dict(rel.rows(PAL / "host/rac4_names.tsv"))
    entries = {address: after[k] for k, address in before.items() if k != rel.MAIN}
    for a, b in entries.items():
        require(translate(host, a) == b, f"program.c: {a:08X} should be {b:08X}")
    structures(us[rel.MAIN], pal[rel.MAIN], host)
    palettes(us[41], pal[41], host)
    menu_operands(us, pal, host)
    names, sites = call_sites(source)
    count = calls(pal, rel.rows(PAL / "tables/call_copies.tsv"), "call_copies", (names, sites))
    count += calls(pal, rel.rows(PAL / "tables/misnamed_calls.tsv"), "misnamed_calls")
    folded = rel.rows(PAL / "tables/folded_calls.tsv")
    families = {variant: name for name, variant, _ in rel.rows(PAL / "tables/split_places.tsv")}
    folded_calls(pal, folded, names, families)
    data = rel.rows(PAL / "tables/data_copies.tsv")
    gp = int(json.loads((PAL / "hostgen.json").read_text())["asm"]["gp"], 0)
    data_copies(pal, data, sites, objects.inventory(source, "pal"), gp)
    print(f"{len(folded)} folded calls, {len(data)} data targets", flush=True)
    words = times.words(source)
    actual = [tuple(int(x, 0) for x in m) for m in re.findall(
        r"\{(-?\d+), (0x\w+)u, (0x\w+)u, (0x\w+)u\}", times.OUT.read_text())]
    require(words == actual, "stale PAL60 program words")
    print(f"{len(pal)} distinct programs, {count} calls, {len(words)} PAL60 program words", flush=True)
    direct = set()
    if args.full:
        out, _, _ = objects.generate(source, 1, direct)
        compare({TABLES / file: text for file, text in out.items()})
        objects.STATE.clear()
    rows = list(evidence(source, entries, host, direct))
    print("Evidence counts", dict(Counter(row[-1] for row in rows)), flush=True)
    unresolved = [row for row in rows if row[-1] == "review"]
    if args.evidence:
        args.evidence.write_text("file\tprogram\tprimary\tPAL\tevidence\n" + "".join("\t".join(row) + "\n" for row in rows))
    require(not unresolved, f"unpaired names: {unresolved[:5]}")
    if args.full:
        compare(copies.generate(source, PAL / "hostgen.json"))
        out, report = rel.generate(source)
        compare({PAL / file: text for file, text in out.items()})
        for key in ("hand_unresolved", "host_unresolved", "left_out", "without_c", "marked", "own_c_unused", "host_unused"):
            require(not report[key], f"{key}: {report[key]}")
        print(f"{source_edits(source)} source edits matched")
        files = check_files(source)
        compare({times.OUT: times.header(words, files)})
        print(f"Copy and release tables match, {len(files)} PAL60 file words")
    return 0


if __name__ == "__main__":
    sys.exit(main())
