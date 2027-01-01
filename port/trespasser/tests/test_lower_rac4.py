# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Tests for the statements and addresses lower.py reads for Deadlocked's C: each made-up program is
translated, built and run. No disc and no decompilation.

    python3 -m unittest port/trespasser/tests/test_lower_rac4.py
"""
from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))

from translator.lower import lower  # noqa: E402
import test_hostgen  # noqa: E402
from translator.catalogue.program import Program, call_copy  # noqa: E402

PLACES = ("# name\tkind\tsize\tfingerprint\tremnant\tlevels\tplaces\n"
          "func_L01_00500000\tlevel\t16\t-\t0\t1\t01:00500000\n"
          "func_L01_00500100\tlevel\t16\t-\t0\t1\t01:00500100\n")


class CopyAddresses(unittest.TestCase):
    def test_a_helper_calling_a_copy_is_lowered_in_its_caller(self):
        caller, getter = "func_L01_0047FC20", "func_L00_00508518"
        p = Program()
        p.misnamed_guard = True
        p.misnamed_calls = {}
        p.call_copy_callees = {caller: [(getter, frozenset({263}))]}
        ref = {"kind": "DeclRefExpr", "referencedDecl": {"kind": "FunctionDecl", "id": "g", "name": getter}}
        call = {"kind": "CallExpr", "inner": [{"kind": "ImplicitCastExpr", "castKind": "FunctionToPointerDecay",
                                               "inner": [ref]}]}
        helper = {"kind": "FunctionDecl", "name": "place_of", "storageClass": "static",
                  "inner": [{"kind": "CompoundStmt", "inner": [call]}]}
        function = {"kind": "FunctionDecl", "name": caller, "inner": [{"kind": "CompoundStmt"}]}
        for defs in ([helper], [helper, function]):
            unit = lower.Unit(p, "test", {"inner": defs}, lower.UnitReport("test"))
            self.assertEqual("place_of" in unit._inline_helpers(), function in defs)
        # A function with its C under the spelling of a level's copy.
        p.placed[1, 0x47FC20] = "func_00401000"
        p.places[caller] = [(1, 0x47FC20)]
        p.call_copy_callees = {"func_00401000": [(getter, frozenset({263}))]}
        unit = lower.Unit(p, "test", {"inner": [helper, function]}, lower.UnitReport("test"))
        self.assertIn("place_of", unit._inline_helpers())

    def test_a_split_callee_cannot_borrow_the_call_in_the_next_case(self):
        caller, split, other = "func_L01_0047D6D8", "func_L00_006B8FD8", "func_L01_0047D6A8"
        p = Program(places={caller: [(1, 0x47D6D8)], split: [(0, 0x6B8FD8)]})
        p.misnamed_guard = True
        row = (1, 0x47D6D8, 168, 0x47D6A8, 0)
        p.call_copy_callees = {caller: [(other, frozenset({28}))]}
        p.call_copies = {(caller, other): row}
        self.assertEqual(call_copy(p, caller, split), row)
        p.splits[split] = [(1, 0x47D670)]
        self.assertIsNone(call_copy(p, caller, split))
        self.assertEqual(call_copy(p, caller, other), row)

    def test_a_split_callback_uses_its_own_operand_not_the_other_arguments(self):
        caller, target = "func_L00_00622CE0", "func_L00_00623208"
        for enabled, extra in ((True, []), (False, []), (True, [(0, 0x623228)])):
            with self.subTest(enabled=enabled, extra=extra):
                p = Program(places={caller: [(0, 0x622CE0), (4, 0x58C2D0)], target: [(0, 0x623208), *extra]},
                            splits={target: [(4, 0x58C7D8)]}, sizes={caller: 336}, split_addresses_by_copy=enabled)
                p.relocate = (0x21E180, 0x780000)
                unit = lower.Unit(p, "src/levels/shared/L00_00622CE0.c", {}, lower.UnitReport("test"))
                unit.fn = lower._Fn(caller, None, [], report=lower.FnReport(caller, "translated"))
                ref = {"kind": "DeclRefExpr", "referencedDecl": {"kind": "FunctionDecl", "name": target, "id": "t"}}
                expr = unit.function_value(ref)
                if enabled and not extra:
                    self.assertEqual(expr, "openrac_code_in_copy(0, 0x00622CE0u, 336u, openrac_self_, 0x00623208u)")
                else:
                    self.assertTrue(expr.startswith("openrac_folded_address("), expr)


class WordShifts(unittest.TestCase):
    def shift(self, target, count, enabled=True, compound=False):
        unit = lower.Unit(SimpleNamespace(mask_shifts=enabled), "word.c", {}, lower.UnitReport("word.c"))
        operand = {"kind": "DeclRefExpr", "type": {"qualType": target}}
        amount = {"kind": "IntegerLiteral", "type": {"qualType": "int"}, "value": str(count)}
        unit.rv = lambda n: "word" if n is operand else str(count)
        unit.lv = lambda n: lower.LV("word")
        expr = {"opcode": "<<", "inner": [operand, amount], "type": operand["type"]}
        if compound:
            return unit.rv_CompoundAssignOperator(dict(expr, opcode="<<="))
        return unit.rv_BinaryOperator(expr)

    def test_shift_the_bits_then_read_the_signed_word(self):
        self.assertEqual(self.shift("int", 32), "((int)((unsigned int)(word) << (32 & 31)))")
        self.assertEqual(self.shift("long long", 63), "((long long)((unsigned long long)(word) << 63))")
        self.assertEqual(self.shift("int", 24, compound=True), f"(word = {self.shift('int', 24)})")

    def test_quadword_and_other_games(self):
        self.assertEqual(self.shift("unsigned __int128", 64), "(word << 64)")
        self.assertEqual(self.shift("int", 4, enabled=False), "(word << 4)")


class CompoundDivision(unittest.TestCase):
    def expression(self, op, target, arithmetic, enabled=True):
        program = SimpleNamespace(ee_compound_division=enabled)
        unit = lower.Unit(program, "menu.c", {}, lower.UnitReport("menu.c"))
        unit.lv = lambda a: lower.LV(f"GREF({target}, next_slot())", "next_slot()")
        unit.rv = lambda b: "count"
        return unit.rv_CompoundAssignOperator({
            "opcode": op, "computeResultType": {"qualType": arithmetic},
            "inner": [{"kind": "DeclRefExpr", "type": {"qualType": t}} for t in (target, arithmetic)]})

    def test_byte_option_uses_signed_division_and_steps_once(self):
        text = self.expression("%=", "unsigned char", "int")
        self.assertIn("openrac_smod(GREF(unsigned char, pa_), count)", text)
        self.assertEqual(text.count("next_slot()"), 1)

    def test_memory_and_other_games(self):
        self.assertIn("openrac_sdiv", self.expression("/=", "int", "int"))
        self.assertIn("openrac_umod", self.expression("%=", "unsigned int", "unsigned int"))
        self.assertIn("openrac_smod", self.expression("%=", "int", "int", False))
        self.assertEqual(self.expression("%=", "unsigned char", "int", False), "(GREF(unsigned char, next_slot()) %= count)")


@unittest.skipUnless(test_hostgen.have_compiler(), "needs Clang on a POSIX host")
class Rac4(unittest.TestCase):
    run_program = test_hostgen.Translate.run_program

    def test_a_value_or_another_when_it_is_zero(self):
        out = self.run_program({"main.c": """
            static s32 next(s32 *calls) { (*calls)++; return *calls - 1; }
            static s32 other(s32 *calls) { *calls += 100; return 7; }
            s32 test_main(void) {
                s32 calls = 0, word = 5, *none = 0;
                test_print(next(&calls) ?: other(&calls));
                test_print(next(&calls) ?: other(&calls));
                test_print(calls);
                test_print(*(none ?: &word));
                test_print_float(0.0f ?: 2.5f);
                return 0;
            }
        """})
        # Its first value is worked out once, and the second only when that is 0.
        self.assertEqual(out, ["7", "101", "102", "5", "2.500"])

    def test_a_helpers_local_whose_address_it_returns_is_read_by_the_caller(self):
        # func_L01_0046E348's target_of: the aim of a thrown turret, which the next call's frame wrote over.
        out = self.run_program({"main.c": """
            typedef struct { f32 at[4]; } Aim;
            static __inline__ Aim *aim_of(f32 x, f32 z) { Aim aim; aim.at[0] = x; aim.at[2] = z; return &aim; }
            static f32 other(f32 *used) { f32 own[8]; s32 i; for (i = 0; i < 8; i++) own[i] = -99.0f; return own[3] + *used; }
            void thrown(void) {
                Aim *aim = aim_of(12.5f, 3.25f);
                f32 used = 1.0f;
                test_print_float(other(&used));
                test_print_float(aim->at[0]);
                test_print_float(aim->at[2]);
            }
            static void place(s32 *out) { f32 own[4]; own[0] = 0.0f; other(own); *out = (s32)own; }
            s32 test_main(void) {
                s32 before, after;
                place(&before);
                thrown();
                place(&after);
                test_print(before == after);
                return 0;
            }
        """})
        self.assertEqual(out, ["-98.000", "12.500", "3.250", "1"])

    def test_a_result_left_before_a_bare_return_is_returned(self):
        # func_0054D5E0: void in the C, and its caller takes the text the last call left.
        out = self.run_program({"text.c": "s32 text(s32 id) { return id + 1000; }\n", "name.c": """
            extern void text(s32);
            void name(s32 level) {
                switch (level) {
                case 41: text(1); return;
                case 42: text(2); return;
                }
                text(-1);
            }
        """, "main.c": """
            extern s32 name(s32);
            s32 test_main(void) {
                test_print(name(41));
                test_print(name(42));
                test_print(name(43));
                return 0;
            }
        """})
        self.assertEqual(out, ["1001", "1002", "999"])

    def test_the_consoles_largest_number_goes_through_inline_assembly(self):
        # Its bits are a NaN to the host: sqrt.s in assembly gave one back (func_0043E500).
        out = self.run_program({"main.c": """
            static __inline__ f32 root(f32 x) { f32 r; __asm__("sqrt.s %0, %1" : "=f"(r) : "f"(x)); return r; }
            s32 test_main(void) {
                f32 big = 3.0e38f, less;
                less = 1.0f - big * big;
                test_print(root(less) > 1.0e19f && root(less) < 1.0e20f);
                test_print_float(root(6.25f));
                return 0;
            }
        """}, config={"ps2_float": ["test_main"], "ps2_float_helpers": True, "vu0_state": "program"},
                               cxx=test_hostgen.PS2FLOAT_CXX)
        self.assertEqual(out, ["1", "2.500"])

    def test_zero_moved_to_a_vector_register_is_a_whole_zero(self):
        # Written as an int shifted by 32 it was undefined, and with it every vector made from vu0_zero (func_00513A78).
        self.run_program({"main.c": """
            typedef int quad __attribute__((mode(TI)));
            static __inline__ quad zero(void) { quad v; __asm__("qmtc2 $0, %0" : "=j"(v)); return v; }
            s32 test_main(void) {
                quad v = zero();
                test_print(((u32 *)&v)[0] | ((u32 *)&v)[1] | ((u32 *)&v)[2] | ((u32 *)&v)[3]);
                return 0;
            }
        """}, config={"vu0_state": "program"})
        self.assertNotIn("(0 >> 32)", self.last_generated)
        self.assertIn("openrac_ee_f(0)", self.last_generated)

    def test_a_shifts_count_is_cut_as_the_console_cuts_it(self):
        # Turns by a data-dependent word, as RC6's (func_003FFC50).
        out = self.run_program({"main.c": """
            typedef struct { u32 key[4]; u32 out[4]; } Block;
            #define TURN(x, n) (((u32)(x) >> (32 - (n))) | ((x) << (n)))
            s32 test_main(void) {
                Block block = {{0x12345678, 0x9ABCDEF0, 0x0F1E2D3C, 0x4B5A6978}, {0}};
                u32 a = block.key[0], b = block.key[1], i;
                u64 wide = 1;
                for (i = 0; i < 4; i++) {
                    u32 t = TURN(b * (2 * b + 1), 5);
                    a = TURN(a ^ t, t) + block.key[i];
                    b = a >> t;
                    block.out[i] = a ^ t;
                }
                for (i = 0; i < 4; i++) test_print((s32)block.out[i]);
                wide <<= block.key[0];
                test_print((s32)(wide >> 32));
                return 0;
            }
        """}, config={"mask_shifts": True})
        expected, key = [], [0x12345678, 0x9ABCDEF0, 0x0F1E2D3C, 0x4B5A6978]
        a, b, full = key[0], key[1], 0xFFFFFFFF

        def turn(x, n):
            return ((x >> (32 - n & 31)) | (x << (n & 31))) & full
        for word in key:
            t = turn(b * (2 * b + 1) & full, 5)
            a = (turn(a ^ t, t) + word) & full
            b = a >> (t & 31)
            expected.append(a ^ t)
        signed = [v - (1 << 32) if v >> 31 else v for v in expected]
        self.assertEqual(out, [str(v) for v in (*signed, (1 << (key[0] & 63)) >> 32)])

    def test_a_doubles_bits_where_the_other_side_of_a_call_has_an_integer(self):
        files = {
            "00400000.c": "double func_00400000(double a, double b) { return a / b; }\n",
            "00400100.c": "u64 func_00400100(u64 a) { return a + (1ULL << 52); }\n",
            "main.c": """
                extern u64 func_00400000(u64, u64);
                extern double func_00400100(double);
                typedef union { double d; u64 bits; } Both;
                s32 test_main(void) {
                    Both a, b, r;
                    a.d = 3.0;
                    b.d = 2.0;
                    r.bits = func_00400000(a.bits, b.bits);
                    test_print_float((f32)r.d);
                    test_print_float((f32)func_00400100(1.5));
                    return 0;
                }
            """}
        self.assertEqual(self.run_program(files, config={"double_bits": True}), ["1.500", "3.000"])
        # A call by name keeps them without the key too.
        self.assertEqual(self.run_program(files), ["1.500", "3.000"])

    def test_a_function_declared_by_a_datums_name_is_the_function_there(self):
        out = self.run_program({
            "00400000.c": "s32 func_00400000(s32 a) { return a + 1; }\n",
            "main.c": """
                extern s32 D_00400000();
                s32 test_main(void) {
                    s32 (*call)(s32) = (s32 (*)(s32))D_00400000;
                    test_print(call(41));
                    test_print((u32)D_00400000 == 0x00400000);
                    return 0;
                }
            """})
        self.assertEqual(out, ["42", "1"])

    def test_a_function_named_by_its_copy_in_a_level_is_the_executables(self):
        # func_004144E0, a broken-off piece's update, is written as level 1's copy (func_L01_003D2688). Its address was
        # level 1's in every level, and so were the addresses of the data it reads.
        places = ("func_00414000\tmain\t16\t-\t0\t2\t01:00500000,02:00510000\n"
                  "func_0043D000\tmain\t32\t-\t0\t2\t01:00520000,02:00530000\n")
        source = ("extern int D_00220000;\nint func_L01_00500000(void) { return D_00220000; }\n"
                  "void func_0043D000(int (**update)(void)) { *update = func_L01_00500000; }\n")
        for on in (False, True):
            with self.subTest(level_spellings=on), tempfile.TemporaryDirectory() as tmp:
                config = {"relocate": [0x15F000, 0x700000], **({"level_spellings": True} if on else {})}
                out = test_hostgen.Places.generate(self, Path(tmp), source, places, config)
                text = (out / "a.c").read_text()
                self.assertEqual("OPENRAC_CODE(0x00414000u)" in text, on)
                self.assertEqual("OPENRAC_LDATA(1, 0x00220000u)" in text, on)

    def test_a_datums_name_with_no_function_there_is_still_a_stub(self):
        self.run_program({"main.c": """
            extern s32 D_00400010();
            s32 nowhere(void) { return (s32)D_00400010; }
            s32 test_main(void) { return 0; }
        """}, stubs=1)
        self.assertIn("the address of D_00400010, which has none", str(self.last_report["stub_reasons"]))

    def test_a_level_files_datum_name_is_that_levels_function(self):
        self.run_program({
            "levels/L01_00500000.c": "s32 func_L01_00500000(s32 a) { return a + 2; }\n",
            "levels/L01_00500100.c": "extern s32 D_00500000();\ns32 func_L01_00500100(void) { return (s32)D_00500000; }\n",
            "main.c": "s32 test_main(void) { return 0; }\n",
        }, places=PLACES)
        self.assertRegex(self.last_generated, r"func_L01_00500100\(void\)\n\{[^}]*0x00500000u")


if __name__ == "__main__":
    unittest.main()
