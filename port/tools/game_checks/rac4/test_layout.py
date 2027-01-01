#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Tests layout.py on made-up logs: no game, no disc."""

import contextlib
import io
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import layout  # noqa: E402

WHITE = 0x80C8C8C8


def drawn(kind: str, x0: float, y0: float, x1: float, y1: float, rgba: int = WHITE, flags: int = 0,
          cut: str = "(0,0)-(1,1)") -> str:
    """A line of the draw log, as polaris/features/direct/ui_painter.cpp writes it."""
    return (f"[info] drawn {kind} ({x0:.4f},{y0:.4f})-({x1:.4f},{y1:.4f}) cut {cut} rgba {rgba:08x} "
            f"flags {flags:#x} image 0 place 0")


def word(text: str, x: float, y: float, wide: float = 0.02, high: float = 0.03, **more) -> list[str]:
    """The glyphs of a string, side by side, spaces left out."""
    return [drawn("text", x + i * wide, y, x + (i + 1) * wide, y + high, **more)
            for i, c in enumerate(text) if c != " "]


class Layout(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.run_folder = Path(folder.name)
        (self.run_folder / "shots").mkdir()
        (self.run_folder / "settings.ini").write_text("window_size = 1280x720\n")

    def faults(self, texts: list[tuple[str, list[str]]], boxes: list[str] = (), out: int = 0,
               allowed: list = ()) -> list[str]:
        """The checks that fail for a frame of these strings over these boxes."""
        lines = ["[info] frame 20: the 2D path's draws", *boxes, *(g for _, glyphs in texts for g in glyphs)]
        (self.run_folder / "run.log").write_text("\n".join(lines) + "\n")
        prints = "".join(f"\t1,1|{t}\tglyphs={len(g)}" for t, g in texts)
        (self.run_folder / "menu.log").write_text(f"20\tmode=0\theld=0000\tout={out}{prints}\n")
        rows = layout.check_run(self.run_folder, None, list(allowed))
        return sorted(r["check"] for r in rows if not r["allowed"])

    def test_a_run_nothing_was_measured_of_fails(self):
        with contextlib.redirect_stdout(io.StringIO()) as out:
            self.assertEqual(layout.main([str(self.run_folder)]), 1)
            self.assertEqual(self.faults([]), [])
            self.assertEqual(layout.main([str(self.run_folder)]), 0)
            (self.run_folder / "run.log").write_text("")
            self.assertEqual(layout.main([str(self.run_folder)]), 1)
        self.assertIn("no run.log and no menu.log", out.getvalue())
        self.assertIn("ok, 1 frames and 0 strings measured", out.getvalue())
        self.assertIn("no frame was dumped", out.getvalue())

    def test_a_string_in_its_panel_is_right(self):
        self.assertEqual(self.faults([("SAVE", word("SAVE", 0.3, 0.3))], [drawn("colour", 0.2, 0.2, 0.6, 0.6)]), [])

    def test_a_string_past_its_panel(self):
        self.assertEqual(self.faults([("SAVES", word("SAVES", 0.36, 0.3))], [drawn("colour", 0.2, 0.2, 0.42, 0.6)]),
                         ["out-of-box"])

    def test_a_string_past_the_window_and_one_on_its_side(self):
        # The window is 16:9: the picture's sides are at -0.167 and 1.167.
        self.assertEqual(self.faults([("SAVE", word("SAVE", 1.05, 0.3))]), [])
        self.assertEqual(self.faults([("SAVE", word("SAVE", 1.13, 0.3))]), ["off-screen"])

    def test_letters_the_game_cuts_off(self):
        self.assertEqual(self.faults([("SAVE", word("SAVE", 0.3, 0.3, cut="(0,0)-(0.34,1)"))]), ["cut"])

    def test_two_strings_over_each_other(self):
        self.assertEqual(self.faults([("SAVE", word("SAVE", 0.3, 0.3)), ("LOAD", word("LOAD", 0.31, 0.3))]),
                         ["overlap"])

    def test_a_string_under_a_pop_up_s_panel(self):
        def page(panel: list[str]) -> list[str]:
            glyphs = [word("PAGE", 0.3, 0.3), word("POPS", 0.31, 0.3, rgba=0x80404040)]
            lines = ["[info] frame 20: the 2D path's draws", *glyphs[0], *panel, *glyphs[1]]
            (self.run_folder / "run.log").write_text("\n".join(lines) + "\n")
            return sorted(r["check"] for r in layout.check_run(self.run_folder, None, []))
        self.assertEqual(page([drawn("colour", 0.2, 0.2, 0.6, 0.6)]), [])
        self.assertEqual(page([drawn("colour", 0.2, 0.2, 0.6, 0.6, rgba=0x40404040)]), ["overlap"])

    def test_a_shadow_is_not_over_its_string(self):
        self.assertEqual(self.faults([("SAVE", word("SAVE", 0.302, 0.302, rgba=0x40000000)),
                                      ("SAVE", word("SAVE", 0.3, 0.3))]), [])

    def test_a_string_pushed_apart(self):
        self.assertEqual(self.faults([("5 / 10", word("5 /", 0.0, 0.3) + word("10", 0.5, 0.3))]), ["apart"])

    def test_a_selection_box_with_no_size(self):
        self.assertEqual(self.faults([], [drawn("colour", 0.002, 0.002, 0.014, 0.02)]), ["empty-box"])

    def test_a_quad_without_its_image(self):
        self.assertEqual(self.faults([("SAVE", word("SAVE", 0.3, 0.3))], out=2), ["left-out"])

    def test_the_port_s_own_screens_have_no_strings_in_the_menu_log(self):
        self.faults([("SAVE", word("SAVE", 1.13, 0.3)), ("A B", word("A B", 0.1, 0.3))])
        (self.run_folder / "menu.log").write_text("20\tmode=0\theld=0000\tout=0\n")
        self.assertEqual([r["check"] for r in layout.check_run(self.run_folder, None, [])], ["off-screen"])

    def test_a_fault_the_disc_has_is_allowed_on_its_page_alone(self):
        text = [("SAVE", word("SAVE", 1.13, 0.3))]
        self.assertEqual(self.faults(text, allowed=[("off-screen", "SAVE", "SAVE", "by design")]), [])
        self.assertEqual(self.faults(text, allowed=[("off-screen", "SAVE", "OPTIONS", "by design")]), ["off-screen"])

    def test_the_list_of_allowed_faults_has_reasons(self):
        for check, _, _, reason in layout.read_allowed():
            self.assertIn(check, layout.__doc__)
            self.assertGreater(len(reason), 10)


if __name__ == "__main__":
    unittest.main()
