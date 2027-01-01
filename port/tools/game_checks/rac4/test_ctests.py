# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""The standalone runner's choice of tests, build commands and failures."""

import io
import subprocess
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ctests  # noqa: E402


class Checks(unittest.TestCase):
    def test_cmake(self):
        tests = ctests.tests()
        for disc in ("ntsc", "pal"):
            movie = tests["rac4_movie_" + disc]
            self.assertIn("-Igame/rac4-" + disc + "/host", movie.flags)
        self.assertIn("openrac_runtime", tests["rac4_controls"].libraries)
        self.assertIn("openrac_words", tests["rac4_options"].libraries)
        words, _ = ctests.library("openrac_words", None)
        self.assertIn("mpui/words_table.cpp", words)
        self.assertIn("-fwrapv", tests["rac4_mp_match"].flags)
        self.assertIn("-fno-strict-aliasing", tests["rac4_mp_match"].flags)
        self.assertEqual(tests["frame_record"].sources, ["tests/frame_record_test.cpp"])
        self.assertIn("game/common/frontend/display_list.cpp", tests["display_list"].sources)
        self.assertIn("screen_effect", tests)
        self.assertIn("view_mobys", tests)
        self.assertIn("rac4_script", ctests.tests(Path("luau")))

    def test_coop_link_uses_the_three_seat_driver(self):
        name = "rac4_coop_link"
        test = ctests.tests()[name]
        if sys.platform == "win32":
            self.assertIn("-lws2_32", test.link)
        with tempfile.TemporaryDirectory() as folder, redirect_stdout(io.StringIO()):
            with patch.object(ctests, "command", return_value="") as command:
                self.assertEqual(ctests.run({name: test}, Path(folder), 1, False, False), 0)
            self.assertEqual(command.call_args.args[0], [
                sys.executable, ctests.PORT / "tests/rac4_coop_link.py", Path(folder) / name])

    def test_tether_links_only_the_functions_it_calls(self):
        """The placement and roster files also contain unrelated calls into the game."""
        tether = ctests.tests()["rac4_coop_tether"]
        strip = "-Wl,-dead_strip" if sys.platform == "darwin" else "-Wl,--gc-sections"
        self.assertIn(strip, tether.link)
        self.assertIn("game/rac4-ntsc/host/coop_place.c", tether.sources)
        self.assertIn("game/rac4-ntsc/host/coop_heroes.c", tether.sources)

    def test_loop_uses_its_own_items(self):
        self.assertEqual(ctests.expand_discs(
            "foreach(disc IN ITEMS one two three)run(${disc})endforeach()"),
            "run(one)\nrun(two)\nrun(three)")

    def test_no_silent_skips(self):
        for args in (["LIBS", "unknown"], ["SOURCES", "${files}"], ["NO_TEST"]):
            with self.assertRaises(ValueError):
                ctests.entry("rac4_new", True, args)
        with patch.object(sys, "argv", ["ctests.py", "rac4_misspelt"]), redirect_stderr(io.StringIO()):
            self.assertEqual(ctests.main(), 1)

    def test_jobs(self):
        """Reject an invalid worker count before starting any commands."""
        for jobs in (0, 9):
            with self.subTest(jobs=jobs), self.assertRaisesRegex(ValueError, "--jobs"):
                ctests.run({}, Path("."), jobs, False, False)

    def test_diagnostics(self):
        """Warnings, progress and linker summaries must not hide the first failure."""
        for output, expected in (
            ("In file included from io.c:5:\npad.c:7:5: warning: unused\n"
             "pad.c:8:5: fatal error: missing header\n1 error generated.",
             "pad.c:8:5: fatal error: missing header"),
            ('Undefined symbols for architecture arm64:\n  "_missing", referenced from:\n'
             '    _main in main.o\n  "_next", referenced from:', 'undefined symbol "_missing"'),
            ("ld: warning: ignoring duplicate libraries\nduplicate symbol '_twice' in:\na.o\nb.o",
             "duplicate symbol '_twice' in:"),
            ("/usr/bin/ld: in function main:\nmain.c: undefined reference to 'func'\n"
             "clang: error: linker command failed", "main.c: undefined reference to 'func'"),
            ("starting\nfile.cpp:8: check failed: value\n1 check(s) failed",
             "file.cpp:8: check failed: value"),
            ("[info] startup\nrac4 snow check failed at line 42", "rac4 snow check failed at line 42"),
            ("[info] drawing\nframe.c:1:4: runtime error: overflow\nSUMMARY: ...",
             "frame.c:1:4: runtime error: overflow"),
            ("==123==ERROR: AddressSanitizer: stack-buffer-overflow\nREAD of size 1",
             "==123==ERROR: AddressSanitizer: stack-buffer-overflow"),
            ("", "sample exited 1"),
        ):
            result = subprocess.CompletedProcess(["sample"], 1, "", "\n" + output)
            with self.subTest(output=output), patch("subprocess.run", return_value=result):
                self.assertEqual(ctests.command(["sample"]), expected)

    def test_archive_failure(self):
        """Each user of a broken archive gets the same diagnostic exactly once."""
        test = ctests.entry("sample", True, ["LIBS", "openrac_words"])
        # One user is in the early group, the other runs with the rest.
        programs = {"key_prompts": test, "second": test}
        errors = io.StringIO()
        calls = []

        def command(args, *unused):
            calls.append(args[0])
            return "archive error" if args[0] == "ar" else ""

        with tempfile.TemporaryDirectory() as folder, patch.object(ctests, "command", command):
            with redirect_stderr(errors), redirect_stdout(io.StringIO()):
                self.assertEqual(ctests.run(programs, Path(folder), 2, False, False), 1)
        self.assertEqual(calls.count("ar"), 1)
        self.assertEqual(errors.getvalue().splitlines(),
                         ["key_prompts: archive error", "second: archive error"])

    def test_failed_steps(self):
        # Two programs use the same source. Even a shared build failure counts against both.
        test = ctests.entry("sample", True, ["SOURCES", "same.c"])
        for failure in ("clang", "clang++", "first", ""):
            calls = []

            def command(args, *unused):
                calls.append(args)
                return "failed" if Path(args[0]).name == failure else ""

            with self.subTest(failure=failure), tempfile.TemporaryDirectory() as folder:
                output = io.StringIO()
                programs = {"first": test, "second": test}
                errors = io.StringIO()
                with patch.object(ctests, "command", command), redirect_stderr(errors), redirect_stdout(output):
                    result = ctests.run(programs, Path(folder), 1, True, False)
                self.assertEqual(result, int(bool(failure)))
                self.assertEqual(sum(args[0] == "clang" for args in calls), 1)
                for args in calls:
                    if args[0] in ("clang", "clang++"):
                        self.assertIn("-fsanitize=address,undefined", args)
                        self.assertIn("-fno-sanitize-recover=all", args)
                if failure == "first":
                    self.assertIn("1 ok, 1 bad", output.getvalue())
                    self.assertEqual(errors.getvalue(), "first: failed\n")
                elif failure:
                    self.assertIn("0 ok, 2 bad", output.getvalue())
                    self.assertEqual(errors.getvalue(), "first: failed\nsecond: failed\n")
                else:
                    self.assertEqual(errors.getvalue(), "")


if __name__ == "__main__":
    unittest.main()
