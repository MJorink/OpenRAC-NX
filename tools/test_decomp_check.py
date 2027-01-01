# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""tools/decomp_check.py: which programs a decomp makes, the commit it takes, and whose fault a failure is."""
import contextlib
import io
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import decomp_check
from openrac_common import proc


class DecompCheckTest(unittest.TestCase):
    def test_every_program_of_a_decomp_is_checked(self):
        names = {path.parent.relative_to(decomp_check.ROOT / "port/game").as_posix()
                 for path in decomp_check.programs("games/rac3/decomp")}
        self.assertTrue({"rac3-ntsc", "rac3-pal"} < names)  # and the multiplayer programs, a folder below
        self.assertEqual([path.parent.name for path in decomp_check.programs("games/rac1/ntsc-decomp")], ["rac1-ntsc"])

    def test_it_takes_the_commit_not_the_worktree(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp, "source")
            source.mkdir()
            proc.git(source, "init", "-q")
            for text in ("before", "after"):
                (source / "a.c").write_text(text)
                proc.git(source, "add", "a.c")
                proc.git(source, "-c", "user.name=t", "-c", "user.email=t@t", "commit", "-q", "-m", text)
            (source / "a.c").write_text("not committed")
            for rev, text in (("HEAD", "after"), ("HEAD^", "before")):
                decomp_check.take(source, rev, Path(tmp, text))
                self.assertEqual(Path(tmp, text, "a.c").read_text(), text)

    def run_with(self, now, before=None):
        said = io.StringIO()
        with mock.patch.object(decomp_check, "problems", side_effect=[now, before]), contextlib.redirect_stdout(said):
            status = decomp_check.main(["rac4/decomp", "--source", ".", *(["--base", "HEAD^"] if before is not None else [])])
        return status, said.getvalue()

    def test_counts_and_line_numbers_are_no_new_problem(self):
        self.assertEqual(decomp_check.said("hostgen: 4 workers (9266 MB free, 4 threads)\nhostgen: reads 9 of 9 units, the "
                                           "others are as they were\n\nhostgen: 1 source file(s)\n"),
                         ["hostgen: 1 source file(s)"])
        before = ["   12 | Moby *m;", "2 errors generated.",
                  "hostgen: 5 source file(s) Clang cannot read"]
        after = ["  114 | Moby *m;", "1 error generated.",
                 "hostgen: 4 source file(s) Clang cannot read"]
        self.assertEqual(self.run_with({"rac4-ntsc": after}, {"rac4-ntsc": before})[0], 0)
        self.assertEqual(self.run_with({"rac4-ntsc": ["  114 | Hero *m;"]}, {"rac4-ntsc": before})[0], 1)

    def test_a_hunk_the_decomp_took_over_is_left_out(self):
        old = [f"line {n}\n" for n in range(30)]
        with tempfile.TemporaryDirectory() as tmp:
            repo = Path(tmp)
            file, patch = repo / "a.c", repo / "0001-a.patch"
            proc.git(repo, "init", "-q")
            proc.git(repo, "config", "core.autocrlf", "false")
            file.write_text("".join(old), newline="")
            proc.git(repo, "add", "a.c")
            new = old[:]
            new[3], new[25] = "ours 3\n", "ours 25\n"
            file.write_text("".join(new), newline="")
            patch.write_text(proc.git(repo, "diff") + "\n-- \n2.43.0\n", newline="")
            tree = mock.Mock(dir=repo, key="rac4/decomp")
            for line, bad in (("ours 3\n", []), ("theirs 3\n", ["a.c"])):
                file.write_text("".join([*old[:3], line, *old[4:]]), newline="")
                with contextlib.redirect_stdout(io.StringIO()):
                    self.assertEqual(decomp_check.fit(tree, patch), bad)
                self.assertEqual(file.read_text(), "".join([*old[:3], line, *old[4:25], "ours 25\n", *old[26:]]))

    def test_a_patch_that_already_failed_is_no_new_problem(self):
        before = {"patches": ["rac3/decomp: 0001-a.patch does not apply to a.c"]}
        self.assertEqual(self.run_with({"patches": ["rac3/decomp: 0001-a.patch does not apply to a.c"]}, before)[0], 0)
        self.assertEqual(self.run_with({"patches": ["rac3/decomp: 0002-b.patch does not apply to a.c"]}, before)[0], 1)

    def test_a_change_fails_only_for_what_it_breaks(self):
        old = "/tmp/decomp-check-aa/decomp/src/a.c:12: unknown type name 'Moby'"
        same = "/tmp/decomp-check-bb/decomp/src/a.c:14: unknown type name 'Moby'"
        self.assertEqual(self.run_with({})[0], 0)
        self.assertEqual(self.run_with({"rac4-ntsc": [old]})[0], 1)
        self.assertEqual(self.run_with({"rac4-ntsc": [same]}, {})[0], 1)
        status, said = self.run_with({"rac4-ntsc": [same]}, {"rac4-ntsc": [old]})
        self.assertEqual(status, 0)
        self.assertIn("warning", said)
        status, said = self.run_with({"rac4-ntsc": [same, "src/b.c:1: new"]}, {"rac4-ntsc": [old]})
        self.assertEqual(status, 1)
        self.assertIn("src/b.c:1: new", said)
        self.assertNotIn("a.c", said)
        # The same words in another program are that program's.
        self.assertEqual(self.run_with({"rac4-pal": [same]}, {"rac4-ntsc": [old]})[0], 1)


if __name__ == "__main__":
    unittest.main()
