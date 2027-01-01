#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""
The sources' file times, kept beside a build folder that stays on a CI agent
(.crow/scripts/dev-build.sh, keep_build_trees). A fresh clone gives every file a new time, so
Ninja would compile everything again. This gives each file whose contents are the same as at the
last build the time it had then; a new or changed file keeps its new time.

  python tools/source_times.py FILE

FILE is the list of the last build: read, then written for this one. Run it after the decomps and
their patches are in place and before the build. The list is written before the build, not after:
a build that fails halfway leaves objects of these contents, which the next run must know about.
Standard library only.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
# Never a source: git's own data, CI's folders and what builds make.
SKIPPED = {".git", ".crow-out", ".crow-cache", "node_modules", "__pycache__", "target"}
THREADS = min(32, (os.cpu_count() or 4) * 2)
SKIPPED_PATHS = {"build", "port/build"}


def linked(folder: Path) -> bool:
    return folder.is_symlink() or folder.is_junction()


def kept(root: Path):
    """The patched and added files of the decomps whose folders stay on the agent (dev-build.sh,
    keep_decomps). Git writes only what changed there, so the others have their old times."""
    if not (root / ".git").exists():
        return
    for entry in git(root, "ls-files", "-s", "-z", "games"):
        about, _, path = entry.partition("\t")
        if about.startswith("160000 ") and linked(root / path):
            for name in {*git(root / path, "diff-files", "--name-only", "--diff-filter=d", "-z"),
                         *git(root / path, "ls-files", "--others", "-z")}:
                yield f"{path}/{name}"


def sources(root: Path):
    """Every source file under ROOT but in linked folders, as a path relative to it with forward slashes."""
    for folder, names, files in os.walk(root):
        where = os.path.relpath(folder, root).replace(os.sep, "/")
        prefix = "" if where == "." else where + "/"
        names[:] = [n for n in names if n not in SKIPPED and prefix + n not in SKIPPED_PATHS]
        # A decomp kept on the agent (linked). os.walk itself goes into a junction or not, by Python's version.
        names[:] = [n for n in names if not linked(Path(folder, n))]
        for name in files:
            if not os.path.islink(os.path.join(folder, name)):
                yield prefix + name


def digest(path: Path) -> str:
    with open(path, "rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def repositories(root: Path) -> list[str]:
    """ROOT and the submodules checked out in it, as prefixes of their files' names."""
    found = [""]
    for prefix in found:
        for entry in git(root / prefix, "ls-files", "-s", "-z"):
            mode, _, rest = entry.partition(" ")
            if mode == "160000":
                inner = prefix + rest.partition("\t")[2] + "/"
                if (root / inner / ".git").exists() and not linked(root / inner):
                    found.append(inner)
    return found


def git(folder: Path, *command: str) -> list[str]:
    done = subprocess.run(["git", "-C", str(folder), *command], capture_output=True, check=True)
    return os.fsdecode(done.stdout).split("\0")[:-1]


def checked_out(root: Path) -> dict[str, str]:
    """The files that are as git checked them out, with git's own hash of each. Reading all 160,000
    took c4130 7 minutes; git compares only sizes and times. Empty where ROOT is no clone."""
    known: dict[str, str] = {}
    try:
        if not (root / ".git").exists():
            return {}
        for prefix in repositories(root):
            changed = set(git(root / prefix, "diff-files", "--name-only", "-z", "--ignore-submodules"))
            for entry in git(root / prefix, "ls-files", "-s", "-z"):
                about, _, name = entry.partition("\t")
                if name not in changed:
                    known[prefix + name] = "git:" + about.split(" ")[1]
    except (OSError, subprocess.CalledProcessError):
        return {}
    return known


def read(path: Path) -> dict:
    try:
        kept = json.loads(path.read_text(encoding="utf-8"))
        return {name: (str(sha), int(time)) for name, (sha, time) in kept.items()}
    except (OSError, ValueError, TypeError, AttributeError):
        return {}


def restore(root: Path, listed: Path) -> tuple[int, int]:
    """Gives the unchanged files their old times and writes the new list: (unchanged, all)."""
    before = read(listed)
    names, known = sorted({*sources(root), *kept(root)}), checked_out(root)
    with ThreadPoolExecutor(max_workers=THREADS) as pool:
        digests = list(pool.map(lambda name: known.get(name) or digest(root / name), names))

    def settle(name: str, sha: str) -> tuple[bool, int]:
        """The file's time, the old one where its contents are the same."""
        path, old = root / name, before.get(name)
        time = path.stat().st_mtime_ns
        if not old or old[0] != sha:
            return False, time
        if old[1] != time:
            os.utime(path, ns=(old[1], old[1]))
        return True, old[1]

    with ThreadPoolExecutor(max_workers=THREADS) as pool:
        times = list(pool.map(settle, names, digests))
    now = {name: (sha, time) for name, sha, (_, time) in zip(names, digests, times)}
    same = sum(kept for kept, _ in times)
    part = listed.with_name(listed.name + ".part")
    part.write_text(json.dumps(now), encoding="utf-8")
    os.replace(part, listed)
    return same, len(names)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("file", type=Path, help="the list kept beside the build folder")
    args = parser.parse_args()
    same, count = restore(ROOT, args.file)
    print(f"source times: {same} of {count} files are as at the last build")
    return 0


if __name__ == "__main__":
    sys.exit(main())
