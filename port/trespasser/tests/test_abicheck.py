# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""The ABI check follows generated copy helpers without guessing dynamic targets."""

import tempfile
import unittest
from pathlib import Path

import sys

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.checks import abicheck


def jal(address):
    return (3 << 26) | (address >> 2)


class Disc:
    def __init__(self):
        self.words = {
            (-1, 0x1000): jal(0x2000), (-1, 0x1004): 0, (-1, 0x1008): jal(0x2000),
            (0, 0x3000): jal(0x3100), (0, 0x3008): jal(0x3200),
            (1, 0x4000): jal(0x4100), (1, 0x4008): jal(0x4200),
        }

    def word(self, level, address):
        return self.words.get((level, address))


def hook(k):
    return f"openrac_hook_in_copy(0x1000u, 12u, 0, 0x3000u, 0x2000u, {k}u)"


class CopyTargets(unittest.TestCase):
    def setUp(self):
        self.disc = Disc()
        self.at = {(-1, 0x2000): ["stub"], (0, 0x3000): ["caller"], (1, 0x4000): ["caller"],
                   (0, 0x3100): ["one"], (0, 0x3200): ["two"],
                   (1, 0x4100): ["three"], (1, 0x4200): ["four"]}

    def test_canonical_code_address(self):
        self.assertEqual(abicheck.targets("(openrac_code_in_copy(2, 0x100u, 16u, self, 0x400u))", {0}),
                         [(2, 0x400)])
        self.assertEqual(abicheck.targets("openrac_code_formed(2, 0x100u, 16u, self, 0x400u, "
                                          "OPENRAC_LCODE(1, 0x800u))", {0}), [(2, 0x400)])
        self.assertIsNone(abicheck.targets("openrac_code_in_copy(2, 0x100u, 16u, self, callback)", {0}))

    def test_kth_and_merged_calls(self):
        self.assertEqual(abicheck.hook_targets(hook(1), self.at, self.disc), [(0, 0x3200), (1, 0x4200)])
        self.assertEqual(abicheck.hook_targets(hook(2), self.at, self.disc), [(0, 0x3100), (1, 0x4100)])
        self.disc.words[1, 0x4000] = 0
        self.assertEqual(abicheck.hook_targets(hook(0), self.at, self.disc), [(0, 0x3100), (-1, 0x2000)])

    def test_missing_or_ambiguous_evidence(self):
        self.assertIsNone(abicheck.hook_targets(hook(0), self.at, None))
        self.assertIsNone(abicheck.hook_targets(hook(0), {**self.at, (1, 0x5000): ["caller"]}, self.disc))
        del self.disc.words[1, 0x4000]
        self.assertIsNone(abicheck.hook_targets(hook(0), self.at, self.disc))

    def test_later_level_mismatch_without_all(self):
        with tempfile.TemporaryDirectory() as d:
            gen = Path(d)
            (gen / "functions.c").write_text("""
static const openrac_fn_entry k_overlay_00[] = {
    {0x3000u, (openrac_host_fn)caller, "caller"},
    {0x3100u, (openrac_host_fn)one, "one"},
};
static const openrac_fn_entry k_overlay_01[] = {
    {0x4000u, (openrac_host_fn)caller, "caller"},
    {0x4100u, (openrac_host_fn)three, "three"},
};
""")
            (gen / "game_protos.h").write_text("void one(int a);\nvoid three(float a);\n")
            (gen / "caller.c").write_text("void caller(void)\n{\n    GFN(void (*)(int), " + hook(0) + ")(1);\n}\n")
            self.assertEqual(abicheck.check(gen)[1]["unknown"], 1)
            errors, stats = abicheck.check(gen, disc=self.disc)
            self.assertEqual(stats["known"], 1)
            self.assertEqual(len(errors), 1)
            self.assertIn("calls three at L01:0x00004100", errors[0])


class CallDiagnostics(unittest.TestCase):
    def test_overlay_targets_and_parameter_reads(self):
        with tempfile.TemporaryDirectory() as d:
            gen = Path(d)
            (gen / "functions.c").write_text("""
static const openrac_fn_entry k_overlay_01[] = {
    {0x3000u, (openrac_host_fn)caller, "caller"},
    {0x3100u, (openrac_host_fn)reset, "reset"},
};
static const openrac_fn_entry k_overlay_02[] = {
    {0x4000u, (openrac_host_fn)caller, "caller"},
    {0x4100u, (openrac_host_fn)stub, "stub"},
};
static const gaddr k_places_01[] = {
    0x3100u,
};
static const gaddr k_places_02[] = {
    0x4100u,
};
""")
            (gen / "game_protos.h").write_text("void reset(gaddr a0);\nvoid stub(int a0, int a1);\n")
            (gen / "calls.c").write_text("""
void caller(void)
{
    GFN(void (*)(void), (OPENRAC_PLACE(0)))();
    GFN(void (*)(void), slot)();
    GFN(void (*)(), OPENRAC_PLACE(0))(get(1, 2), (int)value);
}
void reset(gaddr page)
{
    GREF(int, page) = 0;
}
void stub(int unused, int index)
{
    /* index */
}
""")
            diagnostics = []
            standard = abicheck.check(gen)
            self.assertEqual(abicheck.check(gen, diagnostics=diagnostics), standard)
            first, second, dynamic, legacy1, legacy2 = diagnostics
            self.assertEqual(legacy1["arguments"], ["?", "?"])
            self.assertNotIn("missing_arguments", legacy2["issues"])
            self.assertEqual((first["overlay"], first["target"], first["usage"]), (1, "reset", "referenced"))
            self.assertEqual((second["overlay"], second["missing"], second["usage"]), (2, [1, 2], "unused"))
            self.assertIn("overlay_signature_drift", second["issues"])
            self.assertEqual(dynamic["issues"], ["unresolved"])

    def test_widths_return_and_parameter_kind(self):
        rows = abicheck.diagnose_site([(1, 1)], {(1, 1): ["f"]},
                                     {"f": ("uint64_t", ["int", "float"])}, "caller", "test.c:1:1",
                                     "gaddr", ["uint64_t", "int"], True)
        self.assertEqual(rows[0]["width_slots"], ["1", "return"])
        self.assertIn("signature", rows[0]["issues"])

    def test_later_overlay_and_unresolved_index(self):
        self.assertEqual(abicheck.diagnostic_targets("OPENRAC_PLACE(1)", {1, 2}, None, {1: [0, 12]}),
                         [(1, 12), (2, None)])
        self.assertIsNone(abicheck.diagnostic_targets("OPENRAC_PLACE(i)", {1}, None, {}))
        rows = abicheck.diagnose_site([(1, 1), (2, 2)], {(1, 1): ["a"], (2, 2): ["b"]},
                                     {"a": ("int", ["gaddr"]), "b": ("int", ["unsigned int"])},
                                     "caller", "test.c:1:1", "int", ["gaddr"], True)
        self.assertTrue(all(not row["issues"] for row in rows))
