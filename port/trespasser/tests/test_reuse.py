# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""reuse.py: a unit's result is kept only while everything it was made from is as it was."""
import os
import pickle
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))

from translator import hostgen, reuse  # noqa: E402
from translator import crew  # noqa: E402
from translator.catalogue.program import Function, Program, Signature  # noqa: E402
from translator.csource import ctype, prep  # noqa: E402
from translator.links.linkmap import Family, LinkMap, Site  # noqa: E402


def program(**more) -> Program:
    p = Program()
    p.functions = {name: Function(name, Signature(ctype.Base("int"), (), False, True), f"src/{name}.c")
                   for name in ("func_00100000", "func_00100100", "func_00100200")}
    p.places = {name: [(-1, int(name[5:], 16))] for name in p.functions}
    p.wrap = {"func_00100100"}
    for name, value in more.items():
        setattr(p, name, value)
    return p


def answers(p: Program, asked) -> dict:
    a = reuse.Answers(p)
    return {one: a.of(one) for one in asked}


class Spelled(unittest.TestCase):
    def test_equal_values_are_spelled_alike_in_every_process(self):
        code = ("import sys; sys.path.insert(0, sys.argv[1]); from translator import reuse; from translator.csource import ctype;"
                "from translator.catalogue.program import Function, Signature;"
                "print(reuse.spelled([{'a', 'bc', 'def', 'g'}, frozenset(range(9)),"
                " Function('f', Signature(ctype.Ptr(ctype.Base('int'), frozenset({'const', 'volatile'})), (), False, True))]))")
        found = {subprocess.run([sys.executable, "-c", code, str(HERE.parent)], capture_output=True, text=True, check=True,
                                env={**__import__("os").environ, "PYTHONHASHSEED": seed}).stdout for seed in ("1", "2", "3")}
        self.assertEqual(len(found), 1)

    def test_a_difference_anywhere_shows(self):
        sig = Signature(ctype.Base("int"), (), False, True)
        values = [1, "1", b"1", 1.0, True, None, (1,), [1], {1}, {1: 2}, {1: 3}, {2: 1}, re.compile("a"), re.compile("a", re.I),
                  Function("f", sig), Function("f", sig, asm=True), Function("f", Signature(ctype.Base("float"), (), False, True))]
        self.assertEqual(len({reuse.spelled(v) for v in values}), len(values))

    def test_an_attribute_that_is_no_field_counts(self):
        a, b = (Function("f", Signature(ctype.Base("int"), (), False, True)) for _ in range(2))
        b.extra_thing = 1
        self.assertNotEqual(reuse.spelled(a), reuse.spelled(b))

    def test_the_set_of_every_function_is_one_it_knows(self):
        every = reuse.spelled(hostgen.EveryFunction())
        self.assertEqual(every, reuse.spelled(hostgen.EveryFunction()))
        self.assertNotEqual(every, reuse.spelled(set()))

    def test_a_kind_it_does_not_know_is_refused(self):
        with self.assertRaises(reuse.Unknown):
            reuse.spelled([object()])
        self.assertIsNone(reuse.Answers(program(odd={"k": object()})).of(("odd", "k")))


class LinkMaps(unittest.TestCase):
    def test_a_call_that_reaches_something_else_changes_the_fingerprint(self):
        def of(target):
            family = Family("func_00100000", ((-1, 0x100000), (3, 0x500000)), 8, [Site(1, "call", (target, 0x500100))])
            return reuse.spelled(LinkMap(0x400000, families={family.name: [family]},
                                         at={place: (family, n) for n, place in enumerate(family.copies)}))
        self.assertEqual(of(0x100100), of(0x100100))
        self.assertNotEqual(of(0x100100), of(0x100200))


class KeptResults(unittest.TestCase):
    def test_a_file_is_prepared_again_only_when_what_it_holds_changed(self):
        with tempfile.TemporaryDirectory() as tmp:
            src, dst, kept = Path(tmp) / "src", Path(tmp) / "dst", {}
            src.mkdir()
            for name in "ab":
                (src / f"{name}.c").write_text(f"int {name}(void) {{ return 1; }}\n")

            def prepared():
                done = []
                real = prep._prepare_file
                with mock.patch.object(prep, "_prepare_file", side_effect=lambda p: done.append(p.name) or real(p)):
                    prep.copy_tree(src, dst, kept=kept)
                return sorted(done)

            self.assertEqual(prepared(), ["a.c", "b.c"])
            os.utime(src / "a.c", (1, 1))  # written again as it was
            self.assertEqual(prepared(), [])
            (src / "a.c").write_text("int a(void) { return 2; }\n")
            self.assertEqual(prepared(), ["a.c"])
            self.assertIn("return 2", (dst / "a.c").read_text())
            (dst / "b.c").write_text("reading changed it\n")
            self.assertEqual(prepared(), ["b.c"])
            self.assertIn("int b", (dst / "b.c").read_text())

    def test_switching_to_shared_vu0_prepares_the_same_header_again(self):
        with tempfile.TemporaryDirectory() as tmp:
            src, dst, kept = Path(tmp) / "src", Path(tmp) / "dst", {}
            src.mkdir()
            register = 'register vector position __asm__("vf15");\n'
            (src / "vector.h").write_text(register)
            prep.copy_tree(src, dst, kept=kept)
            self.assertEqual((dst / "vector.h").read_text(), register)
            prep.copy_tree(src, dst, kept=kept, shared_vu0=True)
            self.assertIn("#define position (*openrac_vu0_register(15))", (dst / "vector.h").read_text())
            prep.copy_tree(src, dst, kept=kept)
            self.assertEqual((dst / "vector.h").read_text(), register)

    def test_each_units_lookups_are_its_own_whatever_order_the_workers_took_them_in(self):
        # Two workers; the results are in the units' order, each worker made its lookups in the other one.
        asked = {"a": ("wrap", "func_00100000"), "b": ("wrap", "func_00100100"), "c": ("wrap", "func_00100200")}
        results = [(b"", 1, 1, [asked["a"]], [1], (1, 1)), (b"", 1, 0, [asked["b"]], [0], (1, 1)),
                   (b"", 2, 0, [asked["c"], asked["b"]], [0, 1], (1, 1))]
        with tempfile.TemporaryDirectory() as tmp, mock.patch.object(hostgen, "made_by", return_value=b""), \
                mock.patch.object(hostgen, "write_units", return_value=results), \
                mock.patch.object(hostgen, "unit_texts", return_value=mock.Mock(of=lambda rel: rel.encode())), \
                mock.patch.object(hostgen.pickle, "loads"):
            hostgen.lower_units({"out": Path(tmp), "program": program(), "fixes": {}}, ["a", "b", "c"], crew.Crew(1), True)
            with open(Path(tmp) / hostgen.WRITTEN_CACHE, "rb") as f:
                pickle.load(f)
                kept = pickle.load(f)
        found = {rel: {kept["asked"][n] for n in entry[1]} for rel, entry in kept["units"].items()}
        self.assertEqual(found, {"a": {asked["a"]}, "b": {asked["b"]}, "c": {asked["c"], asked["b"]}})


class Watching(unittest.TestCase):
    def read(self, p, look):
        w = reuse.Watched(p)
        w.start()
        look(w.program)
        self.assertFalse(w.loose)
        return set(w.seen)

    def same(self, look, before: Program, after: Program) -> bool:
        asked = self.read(before, look)
        return answers(before, asked) == answers(after, asked)

    def test_a_function_that_was_looked_up_and_changed(self):
        after = program()
        after.functions["func_00100100"].sig = Signature(ctype.Base("float"), (), False, True)
        self.assertFalse(self.same(lambda p: p.functions["func_00100100"], program(), after))
        self.assertFalse(self.same(lambda p: p.lookup("src/x.c", "func_00100100"), program(), after))
        self.assertTrue(self.same(lambda p: p.functions["func_00100200"], program(), after))

    def test_a_name_that_was_not_there_and_now_is(self):
        after = program()
        after.functions["func_00300000"] = Function("func_00300000", Signature(ctype.Base("int"), (), False, True))
        self.assertFalse(self.same(lambda p: p.functions.get("func_00300000"), program(), after))
        self.assertFalse(self.same(lambda p: "func_00300000" in p.functions, program(), after))
        self.assertFalse(self.same(lambda p: "func_00100200" in p.wrap, program(), program(wrap={"func_00100200"})))

    def test_a_walk_over_a_table_depends_on_all_of_it(self):
        after = program()
        after.functions["func_00100200"].asm = True
        for look in (lambda p: sorted(p.functions), lambda p: list(p.functions.values()), lambda p: {**p.functions},
                     lambda p: dict(p.functions), lambda p: len(p.functions), lambda p: list(p.functions.items())):
            self.assertFalse(self.same(look, program(), after))
        for look in (lambda p: {"a"} | p.wrap, lambda p: set(p.wrap), lambda p: p.wrap - {"a"},
                     lambda p: {"a"}.isdisjoint(p.wrap), lambda p: {"a"}.union(p.wrap), lambda p: sorted(p.wrap)):
            self.assertFalse(self.same(look, program(), program(wrap={"func_00100100", "func_00100200"})))

    def test_a_set_that_is_only_asked_for_another_ones_members(self):
        for look in (lambda p: p.wrap & {"a"}, lambda p: {"a"} - p.wrap):
            self.assertTrue(self.same(look, program(), program(wrap={"func_00100200"})))
            self.assertFalse(self.same(look, program(), program(wrap={"a"})))

    def test_an_attribute_the_program_did_not_have(self):
        look = lambda p: getattr(p, "relocate", None)  # noqa: E731
        self.assertFalse(self.same(look, program(), program(relocate=(1, 2))))
        self.assertFalse(self.same(look, program(relocate=(1, 2)), program(relocate=(1, 3))))
        self.assertFalse(self.same(look, program(relocate=(1, 2)), program()))

    def test_a_default_of_the_class_counts(self):
        self.assertFalse(self.same(lambda p: p.place_levels, program(), program(place_levels=frozenset({3}))))

    def test_the_programs_own_methods_are_watched(self):
        after = program()
        after.places["func_00100200"] = [(-1, 0x00100200), (4, 0x00400000)]
        self.assertFalse(self.same(lambda p: p.code_places("func_00100200"), program(), after))
        self.assertTrue(self.same(lambda p: p.code_places("func_00100000"), program(), after))
        self.assertFalse(self.same(lambda p: p.function_at(4, 0x00400000), program(), after))
        self.assertFalse(self.same(lambda p: p.canonical("func_00100200"), program(), after))

    def test_each_unit_starts_without_what_another_left(self):
        w = reuse.Watched(program())
        w.program.folded_cache = {"x": 1}
        self.assertFalse(w.loose)
        w.start()
        self.assertIsNone(getattr(w.program, "folded_cache", None))

    def test_an_attribute_set_unasked_ends_the_keeping(self):
        w = reuse.Watched(program())
        w.program.release_view = True
        self.assertTrue(w.program.release_view)
        self.assertTrue(w.loose)
        w = reuse.Watched(program())
        w.program.something_new = 1
        self.assertEqual(w.program.something_new, 1)
        self.assertTrue(w.loose)

    def test_the_answers_are_the_programs(self):
        p, w = program(), None
        w = reuse.Watched(p).program
        self.assertEqual(sorted(w.functions), sorted(p.functions))
        self.assertIs(w.functions["func_00100000"], p.functions["func_00100000"])
        self.assertEqual(w.code_places("func_00100100"), p.code_places("func_00100100"))
        self.assertTrue(w.functions and w.wrap)
        self.assertFalse(w.splits or w.host)


class TheTexts(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        for name, text in {"src/a.c": '#include "one.h"\nint a;\n', "src/b.c": "int b;\n", "src/m.c": "#include NAME\n",
                           "include/one.h": '#if 0\n#  include <two.h>\n#endif\n', "include/two.h": "int two;\n",
                           "include/always.h": "\n"}.items():
            (self.root / name).parent.mkdir(exist_ok=True)
            (self.root / name).write_text(text)

    def of(self, rel):
        return reuse.Texts(self.root, ["include"], ["always.h"]).of(rel)

    def test_a_header_counts_for_the_files_that_can_include_it(self):
        a, b = self.of("src/a.c"), self.of("src/b.c")
        (self.root / "include/two.h").write_text("int other;\n")
        self.assertNotEqual(self.of("src/a.c"), a)
        self.assertEqual(self.of("src/b.c"), b)
        (self.root / "include/always.h").write_text("int all;\n")
        self.assertNotEqual(self.of("src/b.c"), b)

    def test_a_header_that_comes_before_another_of_its_name(self):
        a = self.of("src/a.c")
        (self.root / "src/one.h").write_text("int first;\n")
        self.assertNotEqual(self.of("src/a.c"), a)

    def test_an_include_by_a_macro_is_not_followed(self):
        self.assertIsNone(self.of("src/m.c"))

    def test_what_a_reading_changed(self):
        before = reuse.Texts(self.root, ["include"], ["always.h"])
        self.assertIsNotNone(before.of("src/a.c"))
        (self.root / "include/two.h").write_text("int other;\n")
        changed = before.changed(reuse.Texts(self.root, ["include"], ["always.h"]))
        self.assertEqual({Path(p).name for p in changed}, {"two.h"})
        self.assertTrue(before.includes("src/a.c") & changed)
        self.assertFalse(before.includes("src/b.c") & changed)


class Kept(unittest.TestCase):
    def test_only_for_the_same_tool(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "x/units.cache"
            self.assertEqual(reuse.load(path, b"1"), {})
            reuse.save(path, b"1", {"a": 1})
            self.assertEqual(reuse.load(path, b"1"), {"a": 1})
            self.assertEqual(reuse.load(path, b"2"), {})
            path.write_bytes(path.read_bytes()[:-4])
            self.assertEqual(reuse.load(path, b"1"), {})

    def test_an_answer_without_a_fingerprint_keeps_nothing(self):
        self.assertIsNone(reuse.combined([b"a", None]))
        self.assertNotEqual(reuse.combined([b"a", b"b"]), reuse.combined([b"b", b"a"]))


if __name__ == "__main__":
    unittest.main()
