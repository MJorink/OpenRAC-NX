#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Size Matters' port of one release, written from its port of the first release.

rac5-sm-decomp has one C for both releases: every name in it states a place of the USA release, and its
tables of another release (config/versions/pal) say where each of them went. So the release's port is the
primary's at the release's addresses. This writes all of it that states an address:

    release/release_names.json  the boot program's names that state an address, and the release's
    tables/symbols.txt          the names that state none, with the release's addresses (symbols.py's table)
    tables/modules/             module_names.py's tables, from the release's modules and objects
    hostgen.json                the primary's, with the release's sources, modules and names
    libraries.tsv, hand/, checks/  the primary's rows in the release's names; the C itself stays the primary's
    host/rac5_names.tsv, host/rac5_version.h  the names and the offsets that the shared host C uses
                                (a function that only the release has is in its own C beside them)

    python3 port/trespasser/translator/match/release_carry_rac5.py --game port/game/rac5-pal/release/release.json \\
        --source <rac5-sm-decomp with the release's gate run> --objects <that gate's folder of objects>
    ... --check        # only say whether the files are what this would write

Only release/release.json is written by hand. A name or an offset with no place in the release stops this:
nothing is guessed.
"""
from __future__ import annotations

import argparse
import importlib.util
import json
import re
import sys
from bisect import bisect_right
from collections.abc import Iterable, Iterator
from pathlib import Path

sys.path.insert(1, str(next(p for p in Path(__file__).resolve().parents if (p / "tools/openrac_common").is_dir()) / "tools"))
from openrac_common import resources, tables  # noqa: E402

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.catalogue import modules as module_view  # noqa: E402
from translator.match import module_names  # noqa: E402
from translator.match.release_hand import strip_comments  # noqa: E402

SECTOR = 0x800
BOOT_BODIES = ("usa_address", "size", "source", "state", "pal_address", "pal_size")
MADE = "Written by port/trespasser/translator/match/release_carry_rac5.py; do not edit."
# A name of the boot program that states its address, and one of a module at the place the game loads it at.
BOOT_NAME = re.compile(r"\b(func|D)_(?:PAL_)?0?(1[EF][0-9A-F]{5})(?![0-9A-Za-z])")
MODULE_NAME = re.compile(r"\b(func|D)_L(\d\d)_([0-9A-F]{8})")
# A unit of the modules' C: modules/levels/01_pokitaru/1EA410.c.
MODULE_UNIT = re.compile(r"modules/levels/(\w+)/([0-9A-F]{6})\.c")
# What the shared host C reads of a module: RAC5_AT(01, 0x0022BB80u), or of the two that it reads most.
OFFSET = re.compile(r"\bRAC5_(?:AT\((\d\d), |(LEVEL_DATA)\(|(FRONT_END)\()(0x[0-9A-F]+u)\)")


class CarryError(Exception):
    """Something of the primary's port has no place in the release."""


class Map:
    """Where the USA release's places went: stretches of (first, last, its place there)."""

    def __init__(self, what: str, stretches: Iterable[tuple[int, int, int]]):
        self.what, self.stretches = what, sorted(stretches)
        self._firsts = [first for first, _last, _there in self.stretches]

    def __call__(self, place: int) -> int:
        """The release's place. Between two stretches that moved as far, a place moved with them."""
        i = bisect_right(self._firsts, place) - 1
        if i >= 0:
            first, last, there = self.stretches[i]
            after = self.stretches[i + 1] if i + 1 < len(self.stretches) else None
            if place <= last or (after is not None and after[2] - after[0] == there - first):
                return place - first + there
        raise CarryError(f"nothing says where 0x{place:X} of {self.what} is")


class Release:
    """The release: its facts, the decompilation's tables of it, and where everything went."""

    def __init__(self, facts: Path, source: Path):
        self.folder, self.source = facts.parent.parent, source
        self.facts = json.loads(facts.read_text(encoding="utf-8"))
        self.primary = self.folder.parent / self.facts["primary"]
        self.tables = source / self.facts["tables"]
        self.config = json.loads((self.primary / "hostgen.json").read_text(encoding="utf-8"))
        self.programs = self.config["modules"]["programs"]
        self.boot = Map("the boot program", (
            (int(usa, 16), int(usa, 16), int(there, 16)) for usa, there in
            tables.read_tsv(self.tables / "boot/addresses.tsv", required=True) if usa != "usa_address"))
        by_file: dict[str, list[tuple[int, int, int]]] = {}
        for module, *run in tables.read_tsv(self.tables / "levels/addresses.tsv", required=True):
            if module != "module":
                by_file.setdefault(module, []).append(tuple(int(x, 0) for x in run))
        self.modules = {p["overlay"]: Map(p["file"], by_file[p["file"].rpartition("/")[2]]) for p in self.programs}
        self.bases = {p["overlay"]: int(p["base"], 16) for p in self.programs}
        self.new_bases = {p["overlay"]: self.base_of(p) for p in self.programs}
        # Each place of a function in the release -> the name its first module gives it (after module_names.py).
        self.homes: dict[tuple[int, int], tuple[int, int]] = {}

    def base_of(self, program: dict) -> int:
        """Where the game loads PROGRAM: the end of its file, a whole number of sectors, is where the heap's free
        memory ends."""
        def sectors(table: Path) -> int:
            size = next(int(r[1]) for r in tables.read_tsv(table, required=True) if r[0] == program["file"])
            return -(-size // SECTOR) * SECTOR
        end = int(program["base"], 16) + sectors(self.source / module_names.PINS)
        return end + self.facts["modules_end_moved"] - sectors(self.tables / "modules.tsv")

    # ---- Names -----------------------------------------------------------------------------------

    def boot_name(self, m: re.Match) -> str:
        """A boot name that states its address, as the release's."""
        own = "_PAL_" in m[0]
        return f"{m[1]}_{int(m[2], 16) if own else self.boot(int(m[2], 16)):08X}"

    def module_name(self, m: re.Match) -> str:
        """The name of a thing of a module, by its first place in the release."""
        module, place = int(m[2]), int(m[3], 16)
        if m[0] in self.facts["names"]:
            return f"{m[1]}_L{module:02d}_{self.new_bases[module] + int(self.facts['names'][m[0]]['offset'], 16):08X}"
        offset = self.modules[module](place - self.bases[module])
        home = self.homes.get((module, offset), (module, offset)) if m[1] == "func" else (module, offset)
        return f"{m[1]}_L{home[0]:02d}_{self.new_bases[home[0]] + home[1]:08X}"

    def unit(self, m: re.Match) -> str:
        """A unit of the modules' C, by its first place in the release."""
        module = next(p["overlay"] for p in self.programs if p["folder"] == m[1])
        place = (module, self.modules[module](int(m[2], 16)))
        home = self.homes.get(place, place)
        folder = next(p["folder"] for p in self.programs if p["overlay"] == home[0])
        return f"modules/levels/{folder}/{home[1]:06X}.c"

    def renamed(self, text: str) -> str:
        """TEXT with every name in it as the release's."""
        return MODULE_UNIT.sub(self.unit, MODULE_NAME.sub(self.module_name, BOOT_NAME.sub(self.boot_name, text)))

    def read_homes(self) -> None:
        """The functions' first places, from the release's table of them."""
        for row in tables.read_tsv(self.folder / "tables/modules" / module_view.FUNCTIONS, required=True):
            places = module_view.places_in(row[0]) + module_view.places_in(row[2] if len(row) > 2 else "")
            for place in places:
                self.homes[place] = places[0]


# ---- The files --------------------------------------------------------------------------------

def symbols(release: Release) -> dict[str, int]:
    """The names of the boot program and their addresses in the release (the primary's symbols.py)."""
    spec = importlib.util.spec_from_file_location("rac5_symbols", release.primary / "symbols.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    out = {}
    for name, address in module.symbols(release.source).items():
        try:
            out[BOOT_NAME.sub(release.boot_name, name)] = release.boot(address)
        except CarryError:
            # A name of the primary's executable alone.
            continue
    # A function that only the release has: its source has its name.
    rows = tables.read_tsv(release.tables / "boot/bodies.tsv", BOOT_BODIES, required=True)
    only = [int(row["pal_address"], 16) for row in rows if row["state"] == "pal_only"]
    changed = {Path(row["source"]).name for row in rows if row["state"] == "changed"}
    names = [p.stem for p in own_boot(release) if p.name not in changed]
    if len(names) != len(only) or len(only) > 1:
        raise CarryError(f"the release's own boot functions are {names}, at {len(only)} places")
    out.update(zip(names, only))
    return out


def own_boot(release: Release) -> list[Path]:
    """The release's own sources of the boot program."""
    folder = release.source / release.facts["own_sources"] / "boot"
    return sorted(p for p in folder.iterdir() if p.suffix in (".c", ".cc"))


def boot_names(release: Release) -> dict:
    """The release's view of the boot program's C (release.py): its names that state an address -> the release's.
    One written without its first zero is no name that the view knows by itself: those stand with their file."""
    names, units = {}, {}
    for path in boot_files(release):
        for m in BOOT_NAME.finditer(path.read_text(encoding="utf-8")):
            digits = m[0].rpartition("_")[2]
            new = release.boot_name(m)
            if len(digits) < 8:
                units.setdefault(path.relative_to(release.source).as_posix(), {})[m[0]] = new
            elif new != m[0]:
                names[m[0]] = new
    return {"about": MADE, "names": dict(sorted(names.items())),
            "units": {unit: dict(sorted(found.items())) for unit, found in sorted(units.items())}}


def boot_files(release: Release) -> list[Path]:
    """The files of the boot program's C, the release's own among them."""
    listed = [release.source / entry for entry in release.config["sources"]]
    found = [p for entry in listed for p in (sorted(entry.rglob("*")) if entry.is_dir() else [entry])]
    return [p for p in found if p.suffix in (".c", ".cc", ".h")] + own_boot(release)


def config(release: Release) -> dict:
    """The release's hostgen.json."""
    facts, primary = release.facts, f"../{release.facts['primary']}"
    old = json.loads(release.renamed(json.dumps(release.config)))
    own = [p.relative_to(release.source).as_posix() for p in own_boot(release)]
    changed = {row["source"] for row in tables.read_tsv(release.tables / "boot/bodies.tsv", BOOT_BODIES, required=True)
               if row["state"] == "changed"}
    out = {"about": MADE}
    out.update(old)
    out.update(id=facts["id"], title=facts["title"], serial=facts["serial"],
               frame_rate=facts["frame_rate"], tick_rate=facts["frame_rate"])
    # The decompilation's files keep their names, which are the USA release's.
    out["sources"] = [s for s in release.config["sources"] if s not in changed] + [
        f"{facts['own_sources']}/boot", *(p for p in own if p.endswith(".cc"))]
    out["skip"] = [s if s.startswith("src/") else new for s, new in zip(release.config["skip"], old["skip"])] + sorted(changed)
    out["modules"] = {"names": old["modules"]["names"],
                      "release": {"tables": f"{facts['tables']}/levels", "symbols": "tables/symbols.txt"},
                      "programs": [{**p, "base": f"0x{release.new_bases[p['overlay']]:08X}",
                                    "code_end": f"0x{end:06X}"} for p, end in zip(release.programs, code_ends(release))]}
    out["headers"] = f"{primary}/{old['headers']}"
    out["asm"]["retail"]["exe"] = f"baserom/{facts['version']}/{facts['serial']}"
    out["asm"]["leave"].update(facts["leave"])
    out["release"] = {"version": facts["version"], "table": "release/release_names.json"}
    out["hand_shared"] = {"dir": f"{primary}/hand", "names": "hand/names.tsv"}
    out["host_shared"] = [f"{primary}/host"]
    out["profile_shared"] = f"{primary}/profile.cpp"
    return out


def code_ends(release: Release) -> Iterator[int]:
    """Where each module's code ends: its last function's end, after which the linker put the data."""
    sys.path.insert(0, str(release.source / "tools"))
    sys.dont_write_bytecode = True
    from snr2_assembly import code_end_from_relocations

    for program in release.programs:
        yield code_end_from_relocations((release.source / "baserom" / release.facts["version"] / program["file"]).read_bytes())


def table(release: Release, name: str, about: str) -> str:
    """The primary's table NAME in the release's names."""
    return f"# {MADE}\n# {about}\n" + release.renamed((release.primary / name).read_text(encoding="utf-8"))


def hand_names(release: Release) -> str:
    """The names that each file of the primary's hand C uses, where the release has another."""
    out = [f"# {MADE}", "# What each file of the primary's hand C names, where this release has it under another name.",
           "# file\tthe primary's\tthe release's"]
    for path in sorted((release.primary / "hand").glob("*.c")):
        text = strip_comments(path.read_text(encoding="utf-8"))
        out += [f"{path.name}\t{name}\t{release.renamed(name)}" for name in names_of(text) if release.renamed(name) != name]
    return "\n".join(out) + "\n"


def names_of(text: str) -> list[str]:
    """The names in TEXT that state a place, once each."""
    return sorted({m[0] for pattern in (BOOT_NAME, MODULE_NAME) for m in pattern.finditer(text)})


def host_texts(release: Release) -> list[str]:
    """The shared host code."""
    folder = release.primary / "host"
    files = sorted(p for p in folder.iterdir() if p.suffix in (".c", ".cpp", ".h"))
    profile = release.primary / "profile.cpp"
    return [p.read_text(encoding="utf-8") for p in [*files, *([profile] if profile.is_file() else [])]]


def host_names(release: Release) -> str:
    """The functions that the shared host C names, and the release's names of them."""
    whole = re.compile(r"\bfunc_\w+\b")
    names = sorted({name for text in host_texts(release) for name in whole.findall(text)
                    if BOOT_NAME.match(name) or MODULE_NAME.match(name)})
    return "\n".join([f"# {MADE}", "# The functions that the shared host C names (../../rac5-ntsc/host), and this release's names of them.",
                      *(f"{name}\t{release.renamed(name)}" for name in names)]) + "\n"


def version_header(release: Release) -> str:
    """The offsets in the modules that the shared host C reads."""
    fields = release.facts["frame_rate"]
    uses = sorted({(int(m[1] or (1 if m[2] else 0)), m[4]) for text in host_texts(release) for m in OFFSET.finditer(text)})
    lines = [f"/* {MADE} */", "/* SPDX-License-Identifier: GPL-3.0-or-later",
             " * Copyright (c) 2026 the OpenRAC contributors", " *",
             f" * {release.facts['title']}: where the modules are, and the offsets that the shared host code",
             " * (port/game/rac5-ntsc/host) states as the USA release's. */",
             "#ifndef OPENRAC_RAC5_VERSION_H", "#define OPENRAC_RAC5_VERSION_H", "",
             f"#define RAC5_FIELDS_A_SECOND {fields}", f"#define RAC5_FIELD_MICROSECONDS {1_000_000 // fields}u",
             f"#define RAC5_STEPS_A_SECOND {fields // 2}", f'#define RAC5_COOP_FAMILY "rac5-{fields}-1"',
             *(f"#define {name} {fact['is']}" for name, fact in release.facts["defines"].items()),
             *(f"#define RAC5_BASE_{module:02d} 0x{release.new_bases[module]:08X}u" for module in (0, 1) if module in release.new_bases), "",
             "/* The place of the USA release's `offset` in the module `number` (two digits). */",
             "#define RAC5_AT(number, offset) RAC5_AT_(number, offset)",
             "#define RAC5_AT_(number, offset) RAC5_##number##_##offset", ""]
    lines += [f"#define RAC5_{module:02d}_{text} 0x{release.modules[module](int(text[:-1], 16)):08X}u" for module, text in uses]
    return "\n".join([*lines, "", "#endif /* OPENRAC_RAC5_VERSION_H */"]) + "\n"


def write(path: Path, text: str, check: bool) -> bool:
    """Write TEXT at PATH, or with CHECK say whether it is there already."""
    same = path.is_file() and path.read_text(encoding="utf-8") == text
    if not same and not check:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8", newline="\n")
    print(f"{path}: " + ("up to date" if same else "OUT OF DATE" if check else "written"))
    return same


def main(argv: list[str] | None = None) -> int:
    """Write the release's folder, or with --check compare it; the exit code."""
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game", type=Path, required=True, help="the release's release/release.json")
    ap.add_argument("--source", type=Path, required=True, help="the decompilation, with the release's modules in baserom/")
    ap.add_argument("--objects", type=Path, help="its gate's folder of objects; without it the modules' tables stay as they are")
    ap.add_argument("--check", action="store_true", help="write nothing: say whether the files are up to date")
    ap.add_argument("--jobs", type=int, default=0)
    args = ap.parse_args(argv)
    try:
        release = Release(args.game.resolve(), args.source.resolve())
        same = carried(release, args)
    except (CarryError, module_view.ModuleError, OSError) as e:
        print(f"release_carry_rac5: error: {e}", file=sys.stderr)
        return 1
    return 0 if same or not args.check else 1


def carried(release: Release, args: argparse.Namespace) -> bool:
    """Every file, the ones that the others are written from first."""
    out, as_json = release.folder, lambda d: json.dumps(d, indent=2, ensure_ascii=False) + "\n"  # noqa: E731
    known = symbols(release)
    same = write(out / "tables/symbols.txt", "\n".join(
        [f"// {MADE}", f"// The names of {release.facts['serial']}'s functions and data that rac5-sm-decomp's boot C uses.",
         *(f"{name} = 0x{address:08X};" for name, address in sorted(known.items(), key=lambda s: (s[1], s[0])))]) + "\n", args.check)
    same &= write(out / "release/release_names.json", as_json(boot_names(release)), args.check)
    if args.objects:
        # Its own configuration is enough of one for module_names.py: the names in it come after.
        write(out / "hostgen.json", as_json(config(release)), args.check)
        options = ["--game", str(out / "hostgen.json"), "--source", str(release.source), "--objects", str(args.objects)]
        status = module_names.main([*options, *(["--check"] if args.check else []), "--jobs", str(args.jobs or resources.hostgen_workers(1, 0))])
        if status and not args.check:
            raise CarryError("the modules' tables were not written")
        same &= not status
    release.read_homes()
    same &= write(out / "hostgen.json", as_json(config(release)), args.check)
    same &= write(out / "libraries.tsv", table(release, "libraries.tsv", "The rows are the primary release's, in this one's names.")
                  + "".join("\t".join(row) + "\n" for row in release.facts["libraries"]), args.check)
    same &= write(out / "checks/assembly_allow.tsv", table(release, "checks/assembly_allow.tsv", "The primary release's, in this one's names."), args.check)
    for name in ("overrides.tsv", "units.tsv"):
        same &= write(out / "hand" / name, table(release, f"hand/{name}", "The C is the primary release's, read in the names of names.tsv."), args.check)
    same &= write(out / "hand/names.tsv", hand_names(release), args.check)
    same &= write(out / "host/rac5_names.tsv", host_names(release), args.check)
    same &= write(out / "host/rac5_version.h", version_header(release), args.check)
    return same


if __name__ == "__main__":
    sys.exit(main())
