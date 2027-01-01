# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Every file of ours that a game's hostgen.json names is there, and in git (no game needed).

    python3 -m unittest discover -s port/trespasser/tests -p test_configured_files.py

hostgen stops at the first missing one while it loads the configuration, which no test without a decompilation does.
"""
import json
import re
import subprocess
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
GAMES = ROOT / "port/game"
FILE = re.compile(r"\.\./[\w./-]+|[\w./-]+\.(?:c|cpp|h|json|png|py|tsv|txt)")
# Not ours to have: the decompilation's, and the units that hostgen makes of a level module's bodies (modules.py).
DECOMP = ("baserom/", "build/", "config/", "include/", "modules/", "nonmatching/", "src/", "symbol_addrs/")


def named(value, key: str = ""):
    """(key, file) of each file of the port the configuration names."""
    if isinstance(value, dict):
        for name, inner in value.items():
            yield from named(inner, f"{key}.{name}" if key else name)
    elif isinstance(value, list):
        for inner in value:
            yield from named(inner, key)
    elif isinstance(value, str) and FILE.fullmatch(value) and not value.startswith(DECOMP):
        yield key, value


def tracked() -> set[Path] | None:
    """The files git has (added is enough), or None outside a checkout."""
    try:
        out = subprocess.run(["git", "-C", str(ROOT), "ls-files", "-z", "port/game"], capture_output=True, check=True)
    except (OSError, subprocess.CalledProcessError):
        return None
    files = {ROOT / name for name in out.stdout.decode().split("\0") if name}
    return files | {folder for file in files for folder in file.parents}


class ConfiguredFiles(unittest.TestCase):
    def test_what_is_a_file_of_ours(self):
        cfg = {"skip": ["src/a.c"], "asm": {"wide": "mp/wide.json", "gp": "0x1"}, "host_shared": ["../rac4-ntsc/host"],
               "places": "config/us/functions.tsv", "about": "Written by port/x.py; do not edit."}
        self.assertEqual(list(named(cfg)), [("asm.wide", "mp/wide.json"), ("host_shared", "../rac4-ntsc/host")])

    def test_every_configuration(self):
        have = tracked()
        configurations = sorted(GAMES.rglob("hostgen.json"))
        self.assertGreater(len(configurations), 10)
        for path in configurations:
            for key, file in named(json.loads(path.read_text(encoding="utf-8"))):
                with self.subTest(game=path.parent.relative_to(GAMES).as_posix(), key=key, file=file):
                    place = (path.parent / file).resolve()

                    # The generated C includes this one by name, from a game's host folder.
                    if key == "protos_include" and not place.exists():
                        place = next(GAMES.glob(f"*/host/{file}"), place).resolve()

                    self.assertTrue(place.exists(), "there is no such file")
                    self.assertTrue(have is None or place in have, "the file is not in git: git add it")


if __name__ == "__main__":
    unittest.main()
