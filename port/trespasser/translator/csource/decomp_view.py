# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""A decompilation by address: its files and names as the port's tables spell them.

rac2-decomp and rac3-decomp give their files readable names and keep where each one's code is as its
key (config/file_names.tsv); rac3-decomp's functions and data have theirs in config/names.tsv (rac2's
are C macros, include/names.h, which hostgen reads as "aliases"). rac4-decomp has both tables, and
macros (include/names/): rac4_view.by_address takes them out. hostgen and the port's tables go by
the keys: a level file's says which level it is for, and they stay the same when a readable name
changes. address_view makes a copy of the checkout with them put back.

    python3 port/trespasser/translator/csource/decomp_view.py rac3 L01_0041BFE8.c   # the file an address names
    python3 port/trespasser/translator/csource/decomp_view.py rac3 src/levels/shared/ui/load_stashed_hud_banks.c   # its address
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
from pathlib import Path

sys.path.insert(1, str(next(p for p in Path(__file__).resolve().parents if (p / "tools/openrac_common").is_dir()) / "tools"))
from openrac_common import files  # noqa: E402

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator import reuse  # noqa: E402
from translator.csource import prep, rac4_view  # noqa: E402

# The games whose decompilation names its files.
GAMES = ("rac2", "rac3", "rac4")
# The generated folders, which hold no C of the decompilation: the copy points at them.
LINKED = ("asm", "baserom", "build")
# A file the levels share says which level its addresses are of by its key only.
SHARED = ("src/levels/shared", "src/us/levels/shared", "src/pal/levels/shared", "src/us2/levels/shared")
_LEVEL_FILE = re.compile(r"(?:func_)?L\d\d_[0-9A-F]{8}")
_FIRST_FUNCTION = re.compile(r"(?:localdecomp:start\s+|(?:INCLUDE_ASM|ASM_FUNC)\([^,]*,\s*)func_(L\d\d_[0-9A-F]{8})\b")


def address_paths(source: Path) -> dict[str, str]:
    """Each source file named for what it holds -> the path its address gives it. A checkout from
    before the files had names has none."""
    table = source / "config/file_names.tsv"
    if rac4_view.is_rac4(source):
        return rac4_view.present_paths(source)
    if not table.is_file():
        return {}
    out = {}
    for line in table.read_text(encoding="utf-8").splitlines():
        # The path by address, then the path now (rac3-decomp writes the key before them).
        cols = line.split("\t")[-2:]
        if line.startswith("#") or len(cols) < 2:
            continue
        keyed, present = cols
        if (source / present).is_file() and not (source / keyed).exists():
            out[present] = keyed
    # A shared file added since under its name: its first function's address, as the table's are.
    taken = set(out.values())
    for folder in SHARED:
        for path in sorted((source / folder).rglob("*.c")):
            rel = path.relative_to(source).as_posix()
            if rel in out or _LEVEL_FILE.match(path.name):
                continue
            first = _FIRST_FUNCTION.search(path.read_text(encoding="utf-8", errors="replace"))
            keyed = f"{folder}/{first.group(1)}.c" if first else None
            if keyed and keyed not in taken and not (source / keyed).exists():
                out[rel] = keyed
                taken.add(keyed)
    return out


def _exporter(source: Path) -> Path:
    """The decompilation's own tool that puts its names back (rac3-decomp's)."""
    return source / "tools/rename.py"


def _export_names(source: Path, folder: Path) -> None:
    """Write the files whose names the decompilation can put back to addresses under FOLDER."""
    folder.mkdir()
    if rac4_view.is_rac4(source):
        rac4_view.export(source, folder)
        return
    exporter = _exporter(source)
    if exporter.is_file():
        # The decompilation's own exporter: only it knows which spellings are a program's and which
        # keep a caller's suffix. (-B: the checkout is read-only, Python's bytecode cache included.)
        subprocess.run([sys.executable, "-B", str(exporter), "--address-view", str(folder)],
                       check=True, stdout=subprocess.DEVNULL)


def _macro_names(source: Path, exported: Path, units: dict[Path, bytes]) -> None:
    """Restores address names in #define bodies the exporter leaves alone, using each file's own headers."""
    headers = {}
    for rel, data in units.items():
        path = exported / rel
        if not path.is_file():
            continue
        aliases = {}
        for name in re.findall(rb'^#include "(names/[\w/]+\.h)"', data, re.M):
            if name not in headers:
                header = source / "include" / name.decode()
                headers[name] = prep.read_aliases(prep.read_alias_header(header)) if header.is_file() else {}
            aliases.update(headers[name])
        text = path.read_text(encoding="utf-8", errors="surrogateescape")
        fixed = prep.unalias(text, aliases, macros_only=True)
        if fixed != text:
            path.write_text(fixed, encoding="utf-8", errors="surrogateescape", newline="\n")


KEPT = Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache") / "openrac/exported-names"


def _exported_names(source: Path, folder: Path) -> Path:
    """What _export_names writes for SOURCE, kept under KEPT for as long as its files hold what they do: the
    exporter took half a minute of each translation. FOLDER: where to write it for a decompilation without an
    exporter. One that nothing used for a day goes when the next is written. Its files are not to be changed."""
    # Deadlocked's export also depends on the port's corrections, outside the checkout hashed below.
    if rac4_view.is_rac4(source) or not _exporter(source).is_file():
        _export_names(source, folder)
        return folder
    paths = sorted(str(p) for top in source.iterdir() if not top.name.startswith(".") and top.name not in LINKED
                   for p in ([top] if top.is_file() else top.rglob("*")) if "__pycache__" not in p.parts and p.is_file())
    state = hashlib.sha256(Path(__file__).read_bytes() + Path(prep.__file__).read_bytes())
    macros = {}
    for path, data in reuse.read_all(paths).items():
        if path.endswith(".c") and b'"names/' in data and b"define" in data:
            macros[Path(path).relative_to(source)] = data
        state.update(f"{os.path.relpath(path, source)}\0{len(data)}\0".encode("utf-8", "surrogateescape") + data)
    out = KEPT / state.hexdigest()[:24]
    if not out.is_dir():
        KEPT.mkdir(parents=True, exist_ok=True)
        for old in KEPT.iterdir():
            if old.stat().st_mtime < time.time() - 86400:
                shutil.rmtree(old, ignore_errors=True)
        with tempfile.TemporaryDirectory(prefix="new-", dir=KEPT) as directory:
            _export_names(source, Path(directory) / "exported")
            _macro_names(source, Path(directory) / "exported", macros)
            try:
                (Path(directory) / "exported").rename(out)
            except OSError:  # another translation wrote the same one meanwhile
                if not out.is_dir():
                    raise
    os.utime(out)
    return out


def _point_at_commit(source: Path, view: Path) -> None:
    """The copy's HEAD is the checkout's: the tables say which commit they were made from."""
    found = subprocess.run(["git", "rev-parse", "--absolute-git-dir"], cwd=source, capture_output=True, text=True)
    if found.returncode == 0 and (source / ".git").exists():
        (view / ".git").write_text(f"gitdir: {found.stdout.strip()}\n", encoding="utf-8")


@contextmanager
def address_view(source: Path, game: str) -> Iterator[Path]:
    """A read-only copy of GAME's checkout with every file and name spelled by its address, for as
    long as the context lasts. The checkout itself for a game that has no names, and for a commit
    from before it had them."""
    named = (_exporter(source).is_file() or (source / "config/file_names.tsv").is_file()
             or rac4_view.is_rac4(source))
    if game not in GAMES or not named:
        yield source
        return
    if rac4_view.has_names(source):
        with rac4_view.by_address(source) as plain, address_view(plain, game) as view:
            yield view
        return
    with tempfile.TemporaryDirectory(prefix=f"{game}-addresses-") as directory:
        exported, view = _exported_names(source, Path(directory) / "exported"), Path(directory) / "view"
        view.mkdir()
        _point_at_commit(source, view)
        moved = address_paths(source)
        links: list[tuple[Path, Path]] = []
        for top in sorted(source.iterdir()):
            if top.name.startswith("."):
                continue
            if top.is_dir() and top.name in LINKED:
                files.link_folder(top.resolve(), view / top.name)
                continue
            for path in sorted(top.rglob("*")) if top.is_dir() else [top]:
                if path.is_file():
                    rel = path.relative_to(source).as_posix()
                    changed, copy = exported / rel, view / moved.get(rel, rel)
                    links.append((changed if changed.is_file() else path, copy))
        # What the exporter adds beside the decompilation's own files (rac4_view.EXECUTABLE).
        for path in exported.rglob("*"):
            rel = path.relative_to(exported)
            if path.is_file() and not (source / rel).exists():
                links.append((path, view / rel))
        files.link_all(links)
        yield view


def main() -> int:
    """Print the file each address path names, or the address path of each file."""
    ap = argparse.ArgumentParser(description="A decompilation's file by its address, or the address of a file.")
    ap.add_argument("game", choices=GAMES)
    ap.add_argument("path", nargs="+", help="L01_0041BFE8.c, with or without its folders, or the file it is now")
    ap.add_argument("--source", type=Path, help="the checkout (default: games/<game>/decomp)")
    args = ap.parse_args()
    source = args.source or Path(__file__).resolve().parents[4] / "games" / args.game / "decomp"
    moved = address_paths(source.resolve())
    present = {address: rel for rel, address in moved.items()}
    # The port's comments and documents often give the file's name alone.
    present |= {address.rpartition("/")[2]: rel for address, rel in present.items()}
    for path in args.path:
        print(present.get(path) or moved.get(path) or path)
    return 0


if __name__ == "__main__":
    sys.exit(main())
