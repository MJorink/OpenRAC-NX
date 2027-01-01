#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""
Whether OpenRAC still reads a decomp with a change that is not in it yet: the decomp's own CI asks before
the change lands (docs/SOURCES.md, "Changing a decomp").

  python3 tools/decomp_check.py rac4/decomp --source DIR [--base REV]

Takes the commit checked out in DIR (a git checkout of the decomp), applies OpenRAC's patches to a copy
and translates every program made from it, without a disc. The pin and games/ stay as they are.

--base is DIR's commit before the change. When the change fails, that one is translated too: what it fails
on as well is not the change's doing. So a decomp that is already ahead of OpenRAC can still take changes.

Exit status: 0 OpenRAC reads it, or fails only as it does on --base; 1 the change breaks something.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

import sources
from openrac_common import paths, proc

ROOT = paths.repo_root()
SHOWN = 60  # lines of a program's problems in the log


def programs(rel: str, root: Path = ROOT) -> list[Path]:
    """The hostgen.json of every program made from the decomp in the folder REL (games/rac4/decomp)."""
    game = root / "port/game"
    return [path for path in sorted([*game.glob("*/hostgen.json"), *game.glob("*/*/hostgen.json")])
            if json.loads(path.read_text(encoding="utf-8"))["source"] == rel]


def take(source: Path, rev: str, dest: Path) -> None:
    """The commit REV of the checkout SOURCE in the new folder DEST, a repository of its own (SOURCE may be shallow)."""
    commit = proc.git(source, "rev-parse", "--verify", f"{rev}^{{commit}}").strip()
    dest.mkdir()
    for args in (("init", "-q"), ("fetch", "-q", "--no-tags", "--depth=1", source.resolve().as_uri(), commit),
                 ("-c", "advice.detachedHead=false", "-c", "core.autocrlf=false", "checkout", "-q", "FETCH_HEAD")):
        proc.git(dest, *args)


def hunks(patch: str) -> list[str]:
    """PATCH in parts of one hunk each, every one a patch of its own (a part without a hunk: a file moved or emptied)."""
    out = []
    for part in re.split(r"^(?=diff --git )", patch, flags=re.M)[1:]:
        head, *rest = re.split(r"^(?=@@ )", re.split(r"^-- $", part, flags=re.M)[0], flags=re.M)
        out += [head + hunk for hunk in rest] or [head]
    return out


def fit(tree: sources.Tree, patch: Path) -> list[str]:
    """Apply PATCH without the hunks the decomp already has itself: it took the change over. The files where one doesn't fit."""
    def git(text: str, *args: str) -> bool:
        return not subprocess.run(["git", "apply", "--whitespace=nowarn", *args], cwd=tree.dir, capture_output=True,
                                  input=text.encode("utf-8", "surrogateescape")).returncode

    text = patch.read_bytes().decode("utf-8", "surrogateescape")
    if git(text):
        return []
    bad = []
    for hunk in hunks(text):
        if not git(hunk) and not git(hunk, "--check", "--reverse"):
            bad.append(re.match(r"diff --git a/(\S+)", hunk).group(1))
    if not bad:
        print(f"{tree.key}: {patch.name} is in the decomp already, in part or whole", flush=True)
    return sorted(set(bad))


def patched(key: str, folder: Path) -> list[str]:
    """Apply OpenRAC's patches of the decomp KEY in FOLDER, and copy its files. The problems."""
    tree = sources.trees()[key]
    tree.dir = folder
    for patch in tree.patch_list():
        if bad := fit(tree, patch):
            return [f"{key}: {patch.name} does not apply to {name}" for name in bad]
    for rel in tree.file_list():
        (folder / rel).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(tree.patches / "files" / rel, folder / rel)
    return []


def said(output: str) -> list[str]:
    """The lines of a translator's OUTPUT, without how far it is and what it runs on."""
    progress = re.compile(r"hostgen: (?:\d+ workers |reads \d|writes \d)")
    return [line.rstrip() for line in output.splitlines() if line.strip() and not progress.match(line)]


def translate(program: Path, folder: Path, out: Path) -> list[str]:
    """Translate PROGRAM from the decomp in FOLDER. What it says when it fails, or nothing."""
    done = subprocess.run([sys.executable, str(ROOT / "port/trespasser/translate.py"), "--game", str(program),
                           "--source", str(folder), "--out", str(out), "--quiet"],
                          cwd=ROOT, env={**os.environ, "OPENRAC_HOSTGEN_NO_DISC": "1"},
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace")
    if not done.returncode:
        return []
    return said(done.stdout) or [f"exit status {done.returncode}"]


def problems(key: str, source: Path, rev: str) -> dict[str, list[str]]:
    """What stops OpenRAC on the commit REV: program (or "patches") -> its lines. Empty when nothing does."""
    found = {}
    with tempfile.TemporaryDirectory(prefix="decomp-check-") as tmp:
        folder = Path(tmp, "decomp")
        take(source, rev, folder)
        if lines := patched(key, folder):
            return {"patches": lines}  # the port reads the patched C: nothing further to learn
        for program in programs(sources.trees()[key].rel):
            name = program.parent.relative_to(ROOT / "port/game").as_posix()
            print(f"{name} ...", flush=True)
            if lines := translate(program, folder, Path(tmp, "gen", name.replace("/", "."))):
                found[name] = lines
    return found


def plain(line: str) -> str:
    """LINE without what differs between two runs of one fault: the temporary folder, line numbers and counts."""
    line = re.sub(r"^hostgen: \d+ ", "hostgen: N ", line)
    line = re.sub(r"^\s*\d+ (?:\| |(?:warning|error)s? )", "N ", line)  # Clang's quote of a line, and its last one
    return re.sub(r":\d+", ":N", re.sub(r"\S*decomp-check-[^/\s]*/", "", line))


def new_problems(now: dict[str, list[str]], before: dict[str, list[str]]) -> dict[str, list[str]]:
    """The lines of NOW that BEFORE does not have in the same program."""
    out = {}
    for name, lines in now.items():
        old = {plain(line) for line in before.get(name, [])}
        if new := [line for line in lines if plain(line) not in old]:
            out[name] = new
    return out


def show(found: dict[str, list[str]]) -> None:
    for name, lines in found.items():
        print(f"\n{name}:")
        print("\n".join(f"  {line}" for line in lines[-SHOWN:]))
        if len(lines) > SHOWN:
            print(f"  (the last {SHOWN} of {len(lines)} lines)")


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("decomp", choices=sorted(sources.trees()), metavar="DECOMP")
    parser.add_argument("--source", type=Path, required=True, metavar="DIR")
    parser.add_argument("--base", metavar="REV")
    args = parser.parse_args(argv)
    now = problems(args.decomp, args.source, "HEAD")
    if not now:
        print(f"OpenRAC reads {args.decomp} with this change")
        return 0
    if args.base:
        print(f"OpenRAC stops. The same on {args.base[:10]}, before the change:", flush=True)
        new = new_problems(now, problems(args.decomp, args.source, args.base))
        if not new:
            show(now)
            print(f"\nwarning: OpenRAC does not read {args.decomp}, but it did not before this change either")
            return 0
        now = new
    show(now)
    print(f"\nOpenRAC does not read {args.decomp} with this change")
    return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
