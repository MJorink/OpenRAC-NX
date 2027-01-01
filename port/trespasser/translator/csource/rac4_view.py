# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""rac4-decomp as hostgen reads it: the front end as one more level program (decomp_view.py).

Deadlocked's main image carries the front end's code linked at its own addresses. frontbin, the program
loaded when a level is left, is the same code linked a second time over it, and 3,500 of its functions
are in each level's program too. So frontbin is to the main image what a level is, and hostgen's level
relocation (guest.h) serves it as it stands. The view gives it a level's number, 99, which no level has:

- `func_FB_X` and `D_FB_X` are `func_L99_X` and `D_L99_X`, and src/frontbin/FB_X.c is
  src/levels/99_front_end/L99_X.c;
- src/overlays/ is src/levels/, where hostgen looks for level files;
- config/us/functions.tsv, the level catalogue, also has frontbin's places (99:X), from
  config/us/frontend_pairs.tsv, and rows for the functions that only the main image and frontbin
  have, or frontbin alone, from config/us/inventory.tsv;
- config/us/library_names.h has the library functions' names, each a macro for its address name.

PAL's program (rac4-pal, release_rac4.py) is read through the same view: src/pal/overlays/ and src/pal/frontbin/
move alike, and config/pal/ gets the same tables from its own; the library's names are NTSC-U's addresses there too,
which the release's names replace as they do any other.

rac4-decomp gives its functions, globals and files readable names, and keeps what they are: config/names.tsv has the
addresses (its tools/names.py puts them back into the C) and config/file_names.tsv the path each file had when it was
called after its function's address. The port's tables go by those addresses and paths, as rac3's do (decomp_view.py),
so that no name the decompilation changes touches them: by_address is the checkout as it is without its names, and the
view, and every tool that reads the decompilation itself, is made from that.

    python3 port/trespasser/translator/csource/rac4_view.py games/rac4/decomp OUT   # the checkout by address, in the new folder OUT
"""
from __future__ import annotations

import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from collections.abc import Iterator
from contextlib import contextmanager
from functools import cache
from pathlib import Path

sys.path.insert(1, str(next(p for p in Path(__file__).resolve().parents if (p / "tools/openrac_common").is_dir()) / "tools"))
from openrac_common import files  # noqa: E402

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.csource import rac4_campaign  # noqa: E402

FRONT_END = 99
_OWN = re.compile(r"\b(func|D)_FB_(?=[0-9A-F]{8})")
# A function of the resident program (below 0x00200000) called by a level's name for it: there is one, which no level
# replaces (L00_007182D0.c's func_L00_0015DB80 is 0x0015DB80, the placement new).
_RESIDENT = re.compile(r"\bfunc_L\d\d_(?=00[01][0-9A-F]{5}\b)")
_PAST = re.compile(r"\b(?P<name>func_(?P<prefix>L(?P<level>\d\d)_)?(?P<at>[0-9A-F]{8}))(?P<close>\)*)"
                   r"\s*\+\s*(?P<past>0x[0-9A-Fa-f]+|\d+)\b")
# Globals a file both releases share names by PAL's address (`D_0021EC9C__pal`), where US's address for the name is
# another global: US's address, read in the disc's code of the function that uses it. The decompilation's match leaves
# addresses out, so nothing there says it.
US_DATA = {"D_0021EC9C": 0x0021F35C,  # func_0048A9A8's serial number
           **{f"D_{at:08X}": at - 0xA0 for at in range(0x00220A60, 0x00220A70, 4)},  # func_004FA100's colour
           "D_00220F98": 0x00220ED0,  # func_L00_00727530's empty text
           **{f"D_{at:08X}": at - 0x100 for at in range(0x00222188, 0x002221D0, 8)}}  # func_0054B938's texts
# The console's timer in ticks (func_0012E370) fills 32 bits in 15 seconds. The disc's code divides all of it into
# milliseconds; where the C calls the result an s32, which changes no instruction, an online menu's time runs backwards
# from then on.
_TICKS = ((re.compile(r"\bs32 (?=func_0012E370\()"), "s64 "),
          (re.compile(r"(?<=\bfunc_0012FEB0\()s32(?=,)"), "s64"),
          (re.compile(r"\bs32 (?=(\w+);\s*\1 = func_0012E370\()"), "s64 "))
# The menu script checks for zero itself. For INT64_MIN and -1, the disc's __divdi3 and
# __moddi3 divide unsigned magnitudes, giving INT64_MIN and 0. A host divide can trap.
_SCRIPT_DIVISION = (("*result = x / y;", "*result = y == -1 ? (long)(-(unsigned long)x) : x / y;"),
                    ("*result = x % y;", "*result = y == -1 ? 0 : x % y;"))
_POINT_ONE_LINE = (("vu0_q all; }; vu0_q all; } Point;", "}; vu0_q all; } Point;"),)
_POINT = (("                };\n                vu0_q all;\n            };", "                };\n            };"),)
# Faults of single files the match cannot show: what the file has and what the disc does.
CORRECTED = {
    # A carrier sends what it lets go a speed, a climb and a size, and the disc's code never writes the size (sp+0x18):
    # it was what the stack held, -2754 once, bounds past the objects' grid, and its trap. 1.0 is the class's own size.
    "src/overlays/shared/L01_0048EEF8.c": (("    s32 pad8;", "    f32 size;"),
                                           ("    extra.scale = 1.0f;", "    extra.scale = 1.0f;\n    extra.size = 1.0f;")),
    "src/overlays/l00_multiplayer_menu/L00_00552AC8.c": _SCRIPT_DIVISION,
    "src/pal/overlays/l00_multiplayer_menu/L00_00552FC8.c": _SCRIPT_DIVISION,
    # The command menu's place, flash and reset routines hand the player's context to level 41's 00540020 and
    # use its result as the menu's index. Only this file leaves the context out.
    "src/overlays/shared/L41_0040E150.c": (
        ("s32 func_L00_005C8380(void)", "s32 func_L00_005C8380(s32)"),
        ("= func_L00_005C8380()", "= func_L00_005C8380(context)")),
    # The second set of $vf15, which its comment says leaves no code: each turn changes the register, so the disc's
    # third and fourth joints go on from there.
    "src/overlays/shared/L02_004C9E30.c": (("""        vu0_vf15 = word;
        vu0_turn_axis_held_by(""", "        vu0_turn_axis_held_by("),),
    # Damage: its position in $a3, which func_L00_005E8490's code stores whole (sq), and its amount in $f12.
    "src/overlays/shared/L00_005E85D0.c": (("s32 position, u128 v)", "u128 position, u128 v, f32 amount)"),
                                           ("s32 a2, s32 position)", "s32 a2, u128 position, f32 amount)"),
                                           ("position, record);", "position, record, amount);")),
    # A point has its vector under one name twice, which GCC 2.95 takes: only the outer one is used.
    "src/overlays/shared/L01_00522AB8.c": _POINT_ONE_LINE,
    "src/pal/overlays/shared/L01_00524D60.c": _POINT_ONE_LINE,
    "src/overlays/shared/L01_00558F50.c": _POINT,
    "src/pal/overlays/shared/L01_0055BAE8.c": _POINT,
    # The header's prototype has bytes for the owner. Taking the definition's type over there leaves the header with
    # a type only this file has.
    "src/overlays/shared/L01_0056C7E8.c": (("u8 *target, Owner *owner)", "u8 *target, u8 *owner)"),
                                           ("owner->unk_180", "((Owner *)owner)->unk_180")),
    # The branch on prot3w's result tests 64 bits: the position's w and, above it, its z.
    "src/overlays/shared/L00_00610A58.c": (
        ("vec_w_word(position) != 0", "(vec_w_word(position) | vu0_word(vec_z(position))) != 0"),),
    # An object and the point it turns to, still in $a0 and $a1: func_L01_004674E0 gives them, and the callee
    # (func_L01_005AB208's code, not level 0's func_L00_0061E448) reads the point's x and y from $a1.
    "src/overlays/shared/L01_00468F08.c": (
        ("#include \"common.h\"\n", "#include \"common.h\"\n\ntypedef int u128 __attribute__((mode(TI)));\n"),
        ("func_L00_0061E448(f32, f32)", "func_L01_005AB208(void *, u128, f32, f32)"),
        ("func_L01_00468F08(f32 yaw)", "func_L01_00468F08(void *moby, u128 goal, f32 yaw)"),
        ("    func_L00_0061E448(", "    func_L01_005AB208(moby, goal, ")),
}
_PAL_DATA = re.compile(r"\b(D_[0-9A-F]{8})__pal\b")
VERSIONS = ("us", "pal")
CATALOGUE = "config/{}/functions.tsv"
PAIRS = "config/{}/frontend_pairs.tsv"
INVENTORY = "config/{}/inventory.tsv"
MAP = "config/{}/map.tsv"
FILE_NAMES = "config/file_names.tsv"  # key, the path by address, the path now
# The tables of the names, and a generated list of them that no C includes: not in the checkout by address.
NAMES = ("config/names.tsv", "config/pal/names.tsv", "include/bytematch_names.h")
NAMES_TOOL = "tools/names.py"
COPIED = ("src", "include", "config")  # what has names in it; the rest is linked to
# Tables of library functions: the path, and the columns of the name and the address. The C calls and defines these
# functions by their names (`powf`, src/libm's `floorf`) and by their addresses (`func_001359A8`): ALIASES makes one
# function of each.
LIBRARY_NAMES = (("config/library_callees.tsv", 0, 1), ("config/libgcc.tsv", 1, 2), ("config/libm.tsv", 1, 2))
EXECUTABLE = "config/{}/executable.tsv"  # written by the view: hostgen.json's catalogue
ALIASES = "config/us/library_names.h"  # written by the view: hostgen.json's "aliases"
# The names the game's compiler writes an instruction for (abs.s, sqrt.s; sqrtf itself is called after that only for
# the error of a result that is no number). They are the library's functions in the library itself and in a file built
# without those (`-fno-builtin` in its flags); anywhere else they stay what C says they are.
INSTRUCTIONS = ("fabs", "fabsf", "sqrtf")
_TYPE = re.compile(r"\btypedef\b[^;{}]*\(\s*\*\s*(\w+)\s*\)\s*\(")
_CALLED = re.compile(r"\A/\* cflags:[^\n]*-fno-builtin")


def is_rac4(source: Path) -> bool:
    """Whether SOURCE is rac4-decomp with its level catalogue, and not the view of it."""
    return (source / PAIRS.format("us")).is_file() and (source / "src/overlays").is_dir()


def has_names(source: Path) -> bool:
    """Whether SOURCE is a checkout of rac4-decomp with readable names."""
    return is_rac4(source) and (source / FILE_NAMES).is_file() and (source / NAMES[0]).is_file()


def first_paths(source: Path) -> dict[str, str]:
    """Each file of a checkout with names -> its path by address, where that is another one."""
    out = {}
    for line in (source / FILE_NAMES).read_text(encoding="utf-8").splitlines()[1:]:
        _key, first, now = line.split("\t")
        if (source / now).is_file() and not (source / first).exists():
            out[now] = first
    return out


def present_paths(source: Path) -> dict[str, str]:
    """Each file of the checkout SOURCE -> its path in the view."""
    first = first_paths(source) if has_names(source) else {}
    if not first:
        return paths(source)
    out = {}
    for top in ("src/overlays", "src/pal/overlays", "src/frontbin", "src/pal/frontbin"):
        for path in (source / top).rglob("*"):
            if path.is_file():
                rel = path.relative_to(source).as_posix()
                out[rel] = viewed(first.get(rel, rel))
    return {**{now: viewed(old) for now, old in first.items()}, **out}


def _with_lf(source: Path, out: Path) -> Path:
    """What by_address reads of the checkout SOURCE, under OUT with LF line ends. Git for Windows checks files out with
    CRLF, and there the decompilation's tool finds no header of names: it would leave every name in place."""
    scripts = (source / NAMES_TOOL).parent.glob("*.py")  # (the tool imports the others beside it)
    for path in (*scripts, *(p for top in COPIED for p in (source / top).rglob("*"))):
        if path.is_file():
            copy = out / path.relative_to(source)
            copy.parent.mkdir(parents=True, exist_ok=True)
            copy.write_bytes(path.read_bytes().replace(b"\r\n", b"\n"))
    return out


def _write_by_address(source: Path, out: Path) -> None:
    """Write the checkout SOURCE under OUT, a new folder, without its names and their tables. What the C is, the types'
    and fields' names in it included, stays."""
    with tempfile.TemporaryDirectory(prefix="rac4-plain-") as directory:
        plain, moved = Path(directory) / "plain", first_paths(source)
        crlf = b"\r\n" in (source / NAMES[0]).read_bytes()
        read = _with_lf(source, Path(directory) / "lf") if crlf else source
        # The decompilation's own tool: only it knows which header a name is of. (-B: the checkout is read-only.)
        subprocess.run([sys.executable, "-B", str(read / NAMES_TOOL), "--address-view", str(plain)],
                       check=True, stdout=subprocess.DEVNULL)
        maps = {MAP.format(version) for version in VERSIONS}
        out.mkdir()
        for top in sorted(source.iterdir()):
            if top.name.startswith("."):
                continue
            if top.is_dir() and (top.is_symlink() or top.name not in COPIED):
                files.link_folder(top.resolve(), out / top.name)
                continue
            if top.is_symlink():
                files.link_or_copy(top.resolve(), out / top.name)
                continue
            base = read if top.is_dir() else source
            for path in sorted((base / top.name).rglob("*")) if top.is_dir() else [top]:
                rel = path.relative_to(base).as_posix()
                if not path.is_file() or rel in (*NAMES, FILE_NAMES) or rel.startswith("include/names/"):
                    continue
                copy = out / moved.get(rel, rel)
                copy.parent.mkdir(parents=True, exist_ok=True)
                if rel in maps:
                    rows = [line.split("\t") for line in path.read_text(encoding="utf-8").splitlines()]
                    copy.write_text("".join("\t".join(moved.get(c, c) for c in row) + "\n" for row in rows),
                                    encoding="utf-8", newline="\n")
                else:
                    files.link_or_copy(plain / rel if (plain / rel).is_file() else path, copy)
        found = subprocess.run(["git", "rev-parse", "--absolute-git-dir"], cwd=source, capture_output=True, text=True)
        if found.returncode == 0 and (source / ".git").exists():
            (out / ".git").write_text(f"gitdir: {found.stdout.strip()}\n", encoding="utf-8")


@contextmanager
def by_address(source: Path) -> Iterator[Path]:
    """The checkout SOURCE with every file at its path by address and every name spelled by its address, for as long as
    the context lasts: SOURCE itself when it has no names."""
    if not has_names(source):
        yield source
        return
    yield _kept(source.resolve())


KEPT = Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache") / "openrac/rac4-addresses"


def _kept(source: Path) -> Path:
    """The checkout SOURCE by address, written once for each state of its files (half a minute's work) and kept under
    KEPT. One that no tool opened for a day goes when the next is written. Its files are not to be changed."""
    state = hashlib.sha256(str(source).encode())
    for path in (Path(__file__), source, *sorted(p for p in source.iterdir() if not p.name.startswith("."))):
        inside = sorted(path.rglob("*")) if path.name in COPIED and path.is_dir() else []
        for file in (path, *inside):
            info = file.stat()
            state.update(f"{file}\0{file.is_dir() or (info.st_size, info.st_mtime_ns)}\n".encode())
    state.update(str((source / NAMES_TOOL).stat().st_mtime_ns).encode())
    out = KEPT / state.hexdigest()[:24]
    if not out.is_dir():
        KEPT.mkdir(parents=True, exist_ok=True)
        for old in KEPT.iterdir():
            if old.stat().st_mtime < time.time() - 86400:
                shutil.rmtree(old, ignore_errors=True)
        with tempfile.TemporaryDirectory(prefix="new-", dir=KEPT) as directory:
            _write_by_address(source, Path(directory) / "decomp")
            try:
                (Path(directory) / "decomp").rename(out)
            except OSError:  # another tool wrote the same one meanwhile
                if not out.is_dir():
                    raise
    os.utime(out)
    return out


def own_name(text: str) -> str:
    """TEXT with frontbin's own names spelled as level 99's."""
    return _OWN.sub(rf"\1_L{FRONT_END}_", text)


def viewed(file: str) -> str:
    """The path in the view of a file by its address path."""
    file = re.sub(r"^(src/(?:pal/)?)overlays/(?:l(?=\d\d_))?", r"\1levels/", file)
    return re.sub(r"^(src/(?:pal/)?)frontbin/FB_(\w+\.c)$", rf"\1levels/{FRONT_END}_front_end/L{FRONT_END}_\2", file)


@cache
def _present(source: Path, written: tuple[int, ...]) -> tuple[dict[str, str], dict[str, str]]:
    """Each file of the view -> the checkout's, and each address's name -> its readable one. WRITTEN: when the tables
    were, so that a checkout that changes is read again."""
    names = _rows(source / NAMES[0]) if has_names(source) else []
    return {there: now for now, there in present_paths(source).items()}, {row[0]: row[1] for row in names}


def spelled_now(source: Path, file: str, name: str) -> tuple[Path, str]:
    """Where the checkout SOURCE has FILE of the view, and how that C spells the function NAME of the view."""
    tables = (source / table for table in (NAMES[0], FILE_NAMES))
    files_, names = _present(source, tuple(t.stat().st_mtime_ns if t.is_file() else 0 for t in tables))
    name = name.replace(f"func_L{FRONT_END}_", "func_FB_")
    return source / files_.get(file, file), names.get(name, name)


def paths(source: Path) -> dict[str, str]:
    """Each file the view moves -> its path there."""
    out = {}
    for top in ("src", "src/pal"):
        for path in (source / top / "overlays").rglob("*"):
            if path.is_file():
                rel = path.relative_to(source / top / "overlays").as_posix()
                # l01_dreadzone_station/ as 01_dreadzone_station/, as rac3-decomp's levels are.
                out[f"{top}/overlays/{rel}"] = f"{top}/levels/" + re.sub(r"^l(\d\d_)", r"\1", rel)
        for path in (source / top / "frontbin").glob("FB_*.c"):
            out[f"{top}/frontbin/{path.name}"] = f"{top}/levels/{FRONT_END}_front_end/L{FRONT_END}_{path.name[3:]}"
    return out


def _rows(path: Path) -> list[list[str]]:
    return [line.split("\t") for line in path.read_text(encoding="utf-8").splitlines()
            if line.strip() and not line.startswith("#")]


def catalogue(source: Path, version: str = "us") -> str:
    """The level catalogue of a disc with frontbin's places."""
    pairs, inventory, functions = (source / table.format(version) for table in (PAIRS, INVENTORY, CATALOGUE))
    sizes = {(program, int(address, 16)): size for program, _section, address, size, *_ in _rows(inventory)}
    remnants = {(program, int(address, 16)) for program, _section, address, _size, kind in _rows(inventory)
                if kind == "remnant"}
    twin = {}      # a main image function -> frontbin's address of it
    for theirs, ours in _rows(pairs):
        at = int(theirs.removeprefix("func_FB_"), 16)
        if ("frontbin", at) not in remnants:
            twin[ours] = at
    lines = [line for line in functions.read_text(encoding="utf-8").splitlines() if line.startswith("#")]
    seen, placed = set(), set(twin.values())
    for name, kind, size, fingerprint, remnant, levels, where in _rows(functions):
        if remnant == "1":
            continue  # bytes the linker left behind a function it dropped: nothing calls them
        at = twin.get(name)
        if name.startswith("func_FB_"):
            at = int(name.removeprefix("func_FB_"), 16)
            placed.add(at)
        if at is not None:
            where = f"{FRONT_END}:{at:08X},{where}"
            levels = str(int(levels) + 1)
        seen.add(name)
        lines.append("\t".join([own_name(name), kind, size, fingerprint, remnant, levels, where]))
    for name, at in sorted(twin.items()):
        if name not in seen:
            size = sizes.get(("main", int(name.removeprefix("func_"), 16))) or sizes.get(("frontbin", at), "")
            lines.append("\t".join([name, "main", size, "-", "0", "1", f"{FRONT_END}:{at:08X}"]))
    for (program, at), size in sorted(sizes.items()):
        if program == "frontbin" and at not in placed and (program, at) not in remnants:
            lines.append("\t".join([f"func_L{FRONT_END}_{at:08X}", "level", size, "-", "0", "1", f"{FRONT_END}:{at:08X}"]))
    return "\n".join(lines) + "\n"


def executable(source: Path, version: str = "us") -> str:
    """The main image's functions: name, address, size (without the linker's remnants)."""
    return "".join(f"func_{int(address, 16):08X}\t0x{int(address, 16):08X}\t{size}\n"
                   for program, _section, address, size, kind in _rows(source / INVENTORY.format(version))
                   if program == "main" and kind != "remnant")


def library_functions(source: Path) -> dict[str, str]:
    """The names in LIBRARY_NAMES -> the main image's function at the address."""
    own = {int(address, 16) for program, _section, address, _size, kind in _rows(source / INVENTORY.format("us"))
           if program == "main" and kind != "remnant"}
    return {row[name]: f"func_{int(row[address], 16):08X}"
            for table, name, address in LIBRARY_NAMES if (source / table).is_file()
            for row in _rows(source / table) if int(row[address], 16) in own}


def called_by_address(path: str, text: str, functions: dict[str, str]) -> str:
    """TEXT of a file at PATH with the INSTRUCTIONS it calls, or defines, by the library's addresses."""
    if not path.startswith("src/libm/") and not _CALLED.match(text):
        return text
    text, renamed = re.subn(rf"\b(?:{'|'.join(INSTRUCTIONS)})\b", lambda m: functions.get(m[0], m[0]), text)
    if not renamed:
        return text
    # The compiler knows what fabsf takes and returns without a declaration, and nothing of func_00135960: its result
    # was an int's then (asinf, powf and atanf went on with 0).
    declared = "".join(f"extern {'double' if name == 'fabs' else 'float'} {functions[name]}"
                       f"({'double' if name == 'fabs' else 'float'});\n"
                       for name in INSTRUCTIONS if name in functions and re.search(rf"\b{functions[name]}\b", text))
    first = _CALLED.match(text)
    at = text.index("\n", first.end()) + 1 if first else 0
    return text[:at] + declared + text[at:]


def types_apart(text: str, functions: dict[str, str]) -> str:
    """TEXT with a function type that has a library function's name (003FB200.c: `typedef void *(*memset)(...)`) under
    one of its own: ALIASES would make it the function."""
    for name in {m[1] for m in _TYPE.finditer(text)} & {*functions, "memset", "memcpy"}:
        text = re.sub(rf"\b{name}\b", f"{name}_type", text)
    return text


def starts(source: Path, version: str = "us") -> set[tuple[int, int]]:
    """Where the disc's functions start, without what the linker left of dropped ones: (program, address), -1 the
    main image."""
    out = {(-1, int(address, 16)) for program, _section, address, _size, kind in _rows(source / INVENTORY.format(version))
           if program == "main" and kind != "remnant"}
    for _name, _kind, _size, _fingerprint, remnant, _levels, where in _rows(source / CATALOGUE.format(version)):
        if remnant != "1":
            out |= {(int(level), int(address, 16)) for level, address in (place.split(":") for place in where.split(","))}
    return out


def past_remnants(text: str, functions: set[tuple[int, int]]) -> str:
    """TEXT with a function's own name where it has `(u8 *)func_X + 8`, func_X being the remnant the linker left in
    front of it in the program the name is of. The two are not side by side in the other programs, where the sum is
    another function's address or none's (L00_006088B8.c's table of 49 callbacks, in every level but 0)."""
    renamed = {}

    def own(m: re.Match) -> str:
        program, address = int(m["level"] or -1), int(m["at"], 16)
        target = address + int(m["past"], 0)
        if (program, address) in functions or (program, target) not in functions:
            return m[0]
        name = f"func_{m['prefix'] or ''}{target:08X}"
        renamed[m["name"]] = name
        return f"{name}{m['close'] or ''} + 0"

    out = _PAST.sub(own, text)
    for old, new in renamed.items():
        declared = re.search(rf"^extern\b[^;{{}}]*\b{old}\b[^;{{}}]*;[^\n]*\n", out, re.M)
        if declared and not re.search(rf"^extern\b[^;{{}}]*\b{new}\b", out, re.M):
            out = out[:declared.start()] + declared[0].replace(old, new) + out[declared.start():]
    return out


_CALLED_DATUM = re.compile(r"(?m)^(?!extern\b).*?(?<![\w&])D_(?P<at>[0-9A-F]{8})\(")


def called_data(text: str, functions: set[tuple[int, int]]) -> str:
    """TEXT with the function's name where it calls code of the main image by a global's (001399E0.c's D_001294F0):
    no function has that name, so the call did nothing."""
    for at in {m["at"] for m in _CALLED_DATUM.finditer(text) if (-1, int(m["at"], 16)) in functions}:
        text = re.sub(rf"\bD_{at}\b", f"func_{at}", text)
    return text


def us_data(path: str, text: str) -> str:
    """TEXT of a file at PATH with US's addresses for the globals it names by PAL's (US_DATA)."""
    if path.startswith(("src/pal/", "include/pal/")):
        return text
    for name in sorted({name for name in _PAL_DATA.findall(text) if name not in US_DATA}):
        print(f"rac4_view: {path} names {name}__pal, whose US address is not in US_DATA: PAL's is taken", file=sys.stderr)
    return _PAL_DATA.sub(lambda m: f"D_{US_DATA[m[1]]:08X}" if m[1] in US_DATA else m[0], text)


def whole_ticks(text: str) -> str:
    """TEXT with the timer's ticks in 64 bits wherever they are taken (_TICKS)."""
    if "func_0012E370" in text:
        for narrow, wide in _TICKS:
            text = narrow.sub(wide, text)
    return text


def corrected(path: str, text: str) -> str:
    """TEXT of the file at PATH without the faults CORRECTED lists. One the file does not have any more
    stops the run: left at a warning, a new pin that only renames a variable would bring the fault back."""
    for old, new in CORRECTED.get(path, ()):
        if old not in text:
            raise SystemExit(f"rac4_view: {path} no longer has {old!r}: the decompilation mended it, and its row of "
                             "CORRECTED can go, or it spells it differently now, and the row has to follow")
        text = text.replace(old, new)
    return text


def export(source: Path, folder: Path) -> None:
    """Writes the files the view changes under FOLDER, by their paths in SOURCE."""
    functions = library_functions(source)
    code = starts(source)
    gone = [path for path in CORRECTED if not (source / path).is_file()]
    if 0 < len(gone) < len(CORRECTED):  # (none of them: a test's few files)
        raise SystemExit(f"rac4_view: CORRECTED has rows for {', '.join(gone)}, which the decompilation does not have")
    for top in ("src", "include"):
        for path in (source / top).rglob("*.[ch]"):
            given = path.read_bytes().decode("utf-8", "surrogateescape")
            text = own_name(given) if "_FB_" in given else given
            text = rac4_campaign.redirect(path.relative_to(source).as_posix(), text)
            text = corrected(path.relative_to(source).as_posix(), text)
            text = us_data(path.relative_to(source).as_posix(), _RESIDENT.sub("func_", text))
            text = types_apart(text, functions)
            text = whole_ticks(text)
            text = called_data(text, code)
            text = past_remnants(text, code) if path.relative_to(source).parts[:2] != ("src", "pal") else text
            text = called_by_address(path.relative_to(source).as_posix(), text, functions)
            if text != given:
                out = folder / path.relative_to(source)
                out.parent.mkdir(parents=True, exist_ok=True)
                out.write_bytes(text.encode("utf-8", "surrogateescape"))
    for version in VERSIONS:
        if (source / CATALOGUE.format(version)).is_file():
            out = folder / CATALOGUE.format(version)
            out.parent.mkdir(parents=True, exist_ok=True)
            out.write_text(catalogue(source, version), encoding="utf-8", newline="\n")
            (folder / EXECUTABLE.format(version)).write_text(executable(source, version), encoding="utf-8", newline="\n")
    (folder / ALIASES).write_text("".join(f"#define {name} {function}\n" for name, function in functions.items()
                                         if name not in INSTRUCTIONS), encoding="utf-8", newline="\n")


def main() -> int:
    """Write a checkout by address."""
    ap = argparse.ArgumentParser(description="rac4-decomp without its readable names.")
    ap.add_argument("source", type=Path, help="the checkout")
    ap.add_argument("out", type=Path, help="a folder that does not exist yet")
    args = ap.parse_args()
    if not has_names(args.source):
        raise SystemExit(f"{args.source} is no checkout of rac4-decomp with names")
    _write_by_address(args.source.resolve(), args.out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
