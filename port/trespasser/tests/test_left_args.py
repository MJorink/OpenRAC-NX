# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""left_args.py: arguments left in their registers for a call through a pointer (no game needed).

    python3 -m unittest discover -s port/trespasser/tests -p test_left_args.py
"""
import contextlib
import io
import json
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(next(p for p in Path(__file__).resolve().parents if p.name == "trespasser")))
from translator.checks import left_args  # noqa: E402

NOP, JR_RA, JALR_V0, JR_V0 = 0, 0x03E00008, 0x0040F809, 0x00400008


def lw(rt, base):
    return 0x8C000000 | base << 21 | rt << 16


def move(rd, rs):
    return rs << 21 | rd << 11 | 0x2D


def beqz(rs, over, likely=False):
    return (0x50000000 if likely else 0x10000000) | rs << 21 | over


class LeftTest(unittest.TestCase):
    def test_a_call_through_a_pointer_finds_what_was_never_written(self):
        # The delay slot is before the callee: move a0, s0 there writes $a0.
        self.assertEqual(left_args.left([lw(2, 4), JALR_V0, NOP, JR_RA, NOP]), (8, 8))
        code = [lw(2, 4)] + [move(r, 0) for r in range(6, 12)] + [JALR_V0, move(4, 16), JR_RA, NOP]
        self.assertEqual(left_args.left(code)[0], 2)

    def test_a_call_in_between_may_write_every_argument(self):
        self.assertEqual(left_args.left([0x0C140658, NOP, lw(2, 16), JALR_V0, NOP, JR_RA, NOP]), (0, 0))

    def test_a_branch_around_the_call_keeps_them(self):
        # beqz v0 over a jal, then the pointer's call: one path leaves them.
        code = [beqz(2, 3), NOP, 0x0C140658, NOP, JALR_V0, NOP, JR_RA, NOP]
        self.assertEqual(left_args.left(code), (8, 8))
        # A likely branch's slot runs only when it is taken.
        clear = [move(r, 0) for r in range(5, 12)]
        code = [beqz(2, 3, likely=True), move(4, 0), JR_RA, NOP] + clear + [JALR_V0, NOP]
        self.assertEqual(left_args.left(code)[0], 0)

    def test_a_loop_ends(self):
        self.assertEqual(left_args.left([NOP, 0x1000FFFE, NOP]), (0, 0))

    def test_a_tail_jump_is_a_call_and_a_switch_is_not(self):
        self.assertEqual(left_args.left([lw(2, 4), JR_V0, NOP]), (8, 8))
        self.assertEqual(left_args.left([0x2C820005, lw(2, 4), JR_V0, NOP]), (0, 0))


class ScanTest(unittest.TestCase):
    def test_a_level_files_bare_name_is_its_levels_function(self):
        # Deadlocked's message box: func_L00_0072A150 hands its caller's text on, and its caller says func_0072A150.
        with tempfile.TemporaryDirectory() as d:
            config = Path(d) / "config/us"
            config.mkdir(parents=True)
            (config / "functions.tsv").write_text(
                "func_L00_0072A150\tlevel\t40\t0\t0\t1\t00:0072A150\nfunc_0045E038\tmain\t80\t0\t0\t1\t00:005C9F50\n")
            found = left_args.scan({
                "overlays/l00/L00_0072A150.c": "void func_L00_0072A150(T *t) { t->c->set(t); }\n",
                "overlays/l00/L00_00719A28.c": "extern void func_0072A150(void *, s32);\nextern s32 func_0045E038(s32);\n",
            }, left_args.level_names(Path(d), "us"))
        self.assertEqual({k: v["passes"] for k, v in found.items()}, {"func_L00_0072A150": (2, 0)})

    def test_callers_are_matched_to_the_definition(self):
        found = left_args.scan({
            "a.c": "typedef struct T T;\nvoid func_00100000(T *t, f32 o) {\n    t->c->draw(t, o);\n}\n"
                   "s32 func_00100100(void) {\n    return D();\n}\nvoid func_00100200(s32 a) {\n}\n",
            "b.c": "extern void func_00100000(void *, void *, s32, f32); /* rect */\n"
                   "extern s32 func_00100100();\nextern void func_00100200(s32 a);\n"
                   "void func_00100300(void) {\n    func_00100000(a, b, c, 1.0f);\n"
                   "    func_00100100(f(1, 2), 3);\n    func_00100200(1);\n}\n"})
        self.assertEqual({k: (d["takes"], d["passes"], d["callers"]) for k, d in found.items()}, {
            "func_00100000": ((1, 1), (3, 1), ["b.c"]), "func_00100100": ((0, 0), (2, 0), ["b.c"])})


class MainTest(unittest.TestCase):
    def test_the_disc_decides_and_apply_names_them(self):
        code = struct.pack("<5I", lw(2, 4), JALR_V0, NOP, JR_RA, NOP) + struct.pack("<2I", JR_RA, NOP)
        elf = bytearray(0x34 + 32) + code
        elf[:4] = b"\x7fELF"
        struct.pack_into("<I", elf, 0x1C, 0x34)
        struct.pack_into("<H", elf, 0x2C, 1)
        struct.pack_into("<8I", elf, 0x34, 1, 0x54, 0x00100000, 0, len(code), len(code), 5, 4)
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            for d in ("src", "config/us", "baserom/us"):
                (root / d).mkdir(parents=True)
            (root / "baserom/us/main.elf").write_bytes(elf)
            (root / "src/a.c").write_text("s32 func_00100000(T *t) {\n    return t->f(t);\n}\n"
                                          "s32 func_00100014(s32 a) {\n    return a;\n}\n")
            (root / "src/b.c").write_text("s32 func_00100000(void *, s32);\ns32 func_00100014(s32, s32);\n")
            (root / "config/us/map.tsv").write_text(
                "# name\nfunc_00100000\tsrc/a.c\tmatch\tfunc_00100000\tmain:.text:00100000:20\t100.00\n"
                "func_00100014\tsrc/a.c\tmatch\tfunc_00100014\tmain:.text:00100014:8\t100.00\n")
            game = root / "game/x/hostgen.json"
            game.parent.mkdir(parents=True)
            game.write_text('{"params_from_declarations": []}')
            self.assertEqual(left_args.main([temp, "--game", str(game), "--check"]), 1)
            self.assertEqual(left_args.main([temp, "--game", str(game), "--apply", "--check"]), 0)
            self.assertEqual(json.loads(game.read_text())["extra_params"], {"func_00100000": ["int"]})
            # A release's file has the release's names, and is written by its generator only.
            game.write_text('{"extra_params": {"func_00100040": ["int"]}}')
            (game.parent / "release").mkdir()
            (game.parent / "release/release_names.json").write_text('{"names": {"func_00100000": "func_00100040"}}')
            self.assertEqual(left_args.main([temp, "--game", str(game), "--check"]), 0)
            with self.assertRaises(SystemExit), contextlib.redirect_stderr(io.StringIO()):
                left_args.main([temp, "--game", str(game), "--apply"])


if __name__ == "__main__":
    unittest.main()
