# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Tests for discgate.py's reading of verdicts, its allow list and its choice between ways to run. No disc.

    python3 -m unittest port/trespasser/tests/test_discgate.py
"""
from __future__ import annotations

import contextlib
import io
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))

from translator.proof import discgate  # noqa: E402

CASE = "@case\tfunc_00100000\t{same}\t{wrong}\t{nan}\t{last}\t2\t9\t10\t+4..+4\t0/0/1\t{lane}\n"


def said(**counts) -> str:
    return CASE.format(**{"same": 0, "wrong": 0, "nan": 0, "last": 0, "lane": 0} | counts)


class Discgate(unittest.TestCase):
    def test_the_worst_kind_of_a_functions_trials_is_its_verdict(self):
        def verdict(**counts):
            return discgate.verdict_of("func_00100000", -1, said(**counts), "host").verdict
        self.assertEqual(verdict(same=9), "same")
        self.assertEqual(verdict(same=9, last=1), "last")
        self.assertEqual(verdict(same=9, last=1, lane=1), "lane")
        self.assertEqual(verdict(same=9, lane=1, nan=1), "nan")
        self.assertEqual(verdict(same=9, nan=1, wrong=1), "wrong")
        self.assertEqual(verdict(), "unrun")
        self.assertEqual(discgate.verdict_of("func_00100000", -1, "", "host").verdict, "unrun")

    def test_the_next_way_runs_only_what_differs_and_the_best_counts(self):
        with tempfile.TemporaryDirectory() as t:
            cases = [Path(t) / f"func_0010000{i}.so" for i in range(3)]
            for c in cases:
                c.with_suffix(".hash").write_text("abc")
            answers = {"host": ("same", "wrong", "wrong"), "ps2": ("wrong", "last", "wrong")}
            ran = []

            def run_cases(game, runner, overlay, left, args, how):
                ran.append((how, len(left)))
                return [discgate.Verdict(c.stem, overlay, answers.get(how, ("wrong",) * 3)[cases.index(c)], adder=how) for c in left]
            with mock.patch.object(discgate, "run_cases", run_cases):
                found = discgate.judged(None, None, 1, cases, None)
        self.assertEqual([(v.verdict, v.adder, v.c) for v in found],
                         [("same", "host", "abc"), ("last", "ps2", "abc"), ("wrong", "host", "abc")])
        self.assertEqual(ran[:2], [("host", 3), ("ps2", 2)])

    def test_what_differs_is_the_deciding_runs(self):
        text = ("  RAM at 01800000: disc 00000001, C 00000002\n  the next is trial 1 with a zero for each denormal it loaded\n"
                "  result word 1: disc 00000001, C 00000000\n  call 0, disc: 00200000( 1f7ff00 3f800000 5 )\n"
                "  call 0, C: 00200000( 1f7ff80 3f800001 6 )\n  ^ wrong\n  RAM at 01800000: disc 3f800000, C 3f800001\n  ^ last place\n")
        self.assertEqual(discgate.parts_of(text), {"result2", "arg2"})

    def test_check_wants_a_row_for_every_difference_and_no_stale_one(self):
        with tempfile.TemporaryDirectory() as t:
            game = SimpleNamespace(work=Path(t), game=Path(t))
            (Path(t) / "checks").mkdir()
            discgate.save(game, [discgate.verdict_of("func_00100000", -1, said(same=1, wrong=1), "host"),
                                 discgate.verdict_of("func_00100010", 3, said(same=5, last=1), "host")])

            def check(*rows: str) -> int:
                (Path(t) / "checks/discgate.tsv").write_text("# name\tprogram\tverdict\treason\n" + "".join(rows))
                with contextlib.redirect_stdout(io.StringIO()):
                    return discgate.report(game, True)
            row = "func_00100000\t-1\twrong\ta reason\n"
            self.assertEqual(check(), 1)
            self.assertEqual(check(row), 0)
            self.assertEqual(check(row.replace("a reason", "")), 1)
            self.assertEqual(check(row, "func_00100010\t3\twrong\tfixed since\n"), 1)
            self.assertEqual(check(row.replace("-1", "*")), 0)
            # A row with its last column allows a difference in that alone.
            whole = "func_00100000\t-1\twrong\ta reason\tread\t"
            text = "  call 0, disc: 00200000( 1 2 3 )\n  call 0, C: 00200000( 1 2 4 )\n  trial 1, arguments:\n  ^ wrong\n"
            (Path(t) / "said").mkdir(exist_ok=True)
            (Path(t) / "said/func_00100000.-1").write_text(text)
            self.assertEqual(check(whole + "arg2 ram\n"), 0)
            self.assertEqual(check(whole + "result\n"), 1)
            # The port's own C with a seed file is discdiff.py's.
            (Path(t) / "hand").mkdir()
            (Path(t) / "hand/checks.tsv").write_text("func_00100000\t0\tp\tseeds.h\n")
            self.assertEqual(check(), 0)


if __name__ == "__main__":
    unittest.main()
