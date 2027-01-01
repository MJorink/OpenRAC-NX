# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""source_times.py: only files whose contents are as at the last build get their old time back."""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import source_times  # noqa: E402

OLD, NEW, NEWER = 1_000_000_000_000_000_000, 1_100_000_000_000_000_000, 1_200_000_000_000_000_000


class SourceTimes(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name, "repo")
        self.listed = Path(folder.name, "times.json")

    def write(self, name, text, time):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        os.utime(path, ns=(time, time))

    def time(self, name):
        return (self.root / name).stat().st_mtime_ns

    def restore(self):
        return source_times.restore(self.root, self.listed)

    def test_unchanged_files_get_their_time_back(self):
        self.write("a.c", "a", OLD)
        self.write("games/x/b.h", "b", OLD)
        self.assertEqual((0, 2), self.restore())
        self.write("a.c", "a", NEW)
        self.write("games/x/b.h", "changed", NEW)
        self.write("c.c", "c", NEW)
        self.assertEqual((1, 3), self.restore())
        self.assertEqual([OLD, NEW, NEW], [self.time(n) for n in ("a.c", "games/x/b.h", "c.c")])

    def test_contents_that_come_back_keep_the_new_time(self):
        # The build between made objects of other contents: the old time would hide that.
        for text, time in (("one", OLD), ("two", NEW), ("one", NEWER)):
            self.write("a.c", text, time)
            self.restore()
        self.assertEqual(NEWER, self.time("a.c"))

    def test_build_and_git_folders_are_left_alone(self):
        for name in (".git/x", "port/build/x.o", "build/y", "launcher/node_modules/z", "port/src/build/k.c"):
            self.write(name, "x", OLD)
        self.assertEqual(["port/src/build/k.c"], list(source_times.sources(self.root)))

    def git(self, folder, *command):
        subprocess.run(["git", "-C", str(folder), "-c", "user.name=t", "-c", "user.email=t@example.com",
                        "-c", "protocol.file.allow=always", *command], check=True, capture_output=True)

    def test_a_clone_is_read_only_where_it_differs_from_git(self):
        origin, inner = Path(self.listed.parent, "origin"), Path(self.listed.parent, "inner")
        for repo, files in ((inner, ("in.c", "patched.c")), (origin, ("a.c", "b.c"))):
            repo.mkdir()
            self.git(repo, "init", "-q")
            for name in files:
                (repo / name).write_text(name)
            self.git(repo, "add", ".")
            self.git(repo, "commit", "-qm", "one")
        self.git(origin, "submodule", "add", "-q", str(inner), "games/x")
        self.git(origin, "commit", "-qm", "two")
        for number, time in enumerate((OLD, NEW)):
            self.root = Path(self.listed.parent, f"clone{number}")
            self.git(origin, "clone", "-q", "--recursive", str(origin), str(self.root))
            self.write("games/x/patched.c", "patched", time)
            self.write("made.c", "made", time)
            self.write("b.c", f"b{number}", time)
            read, whole = [], source_times.digest
            with mock.patch.object(source_times, "digest", lambda path: read.append(path.name) or whole(path)):
                same, count = self.restore()
            self.assertEqual({"patched.c", "made.c", "b.c"}, set(read) - {".git"})
        self.assertEqual((OLD, OLD, NEW), tuple(map(self.time, ("games/x/patched.c", "made.c", "b.c"))))
        self.assertEqual(self.time("a.c"), (self.root.with_name("clone0") / "a.c").stat().st_mtime_ns)
        self.assertEqual(count - 1, same)

    def test_of_a_decomp_that_is_a_link_only_the_patched_files_are_listed(self):
        inner, folder = Path(self.listed.parent, "inner"), Path(self.listed.parent, "kept")
        inner.mkdir()
        self.git(inner, "init", "-q")
        for name in ("in.c", "patched.c", "gone.c"):
            (inner / name).write_text(name)
        self.git(inner, "add", ".")
        self.git(inner, "commit", "-qm", "one")
        self.git(inner, "clone", "-q", str(inner), str(folder))
        self.root.mkdir()
        self.git(self.root, "init", "-q")
        self.git(self.root, "submodule", "add", "-q", str(inner), "games/x")
        shutil.rmtree(self.root / "games/x")
        (self.root / "games/x").symlink_to(folder, target_is_directory=True)
        (folder / "gone.c").unlink()
        for time in (OLD, NEW):
            self.write("games/x/patched.c", "patched", time)
            self.write("games/x/made.c", "made", time)
            self.restore()
        self.assertEqual([OLD, OLD], [self.time(f"games/x/{n}.c") for n in ("patched", "made")])
        self.assertEqual({"games/x/patched.c", "games/x/made.c", ".gitmodules"}, set(source_times.read(self.listed)))

    def test_a_damaged_list_is_no_list(self):
        self.write("a.c", "a", NEW)
        for text in ("{", "[]", '{"a.c": 3}'):
            self.listed.write_text(text)
            self.assertEqual((0, 1), self.restore())


if __name__ == "__main__":
    unittest.main()
