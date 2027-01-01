#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Check that the game carries out every command the online menus can send.

    python3 port/tests/test_rac3_front_commands.py
"""
from __future__ import annotations

from pathlib import Path
import re
import unittest

PORT = Path(__file__).resolve().parents[1]
CONTRACT = PORT / "mpui/front/contract.h"
SHARED = PORT / "game/common/lib"  # what more than one game carries out the same way
COMMAND = re.compile(r"\bOPENRAC_FRONT_DO_[A-Z_]+\b")
COOP = "OPENRAC_FRONT_DO_COOP_"  # cooperative play online: pages Deadlocked's menus alone have


def commands(*sources: Path) -> set[str]:
    return {name for source in sources for name in COMMAND.findall(source.read_text())}


def carried_out(host: str) -> set[str]:
    """What the game does. The made-up data of the menus' demonstration does not count."""
    folders = PORT / "game" / host / "host", SHARED
    sources = [source for folder in folders for source in folder.glob("mp_front*.c")]
    return commands(*(source for source in sources if source.name != "mp_front_demo.c"))


class FrontCommands(unittest.TestCase):
    def setUp(self):
        self.sent = commands(CONTRACT) - {"OPENRAC_FRONT_DO_NOTHING"}

    def test_every_command_is_carried_out(self):
        everyones = {name for name in self.sent if not name.startswith(COOP)}
        self.assertTrue(everyones)
        self.assertEqual(sorted(everyones - carried_out("rac3-pal")), [])

    def test_deadlocked_carries_out_cooperative_play(self):
        coop = {name for name in self.sent if name.startswith(COOP)}
        self.assertEqual(sorted(coop - carried_out("rac4-ntsc")), [])

    def test_no_other_page_sends_cooperative_play(self):
        """What this game leaves out must not be reachable in its menus."""
        pages = (PORT / "mpui/front").rglob("*.cpp")
        senders = [page for page in pages if "deadlocked" not in page.parts]
        sent = re.findall(r"send\(\s*" + COOP + r"\w+", "".join(p.read_text() for p in senders))
        self.assertEqual(sent, [])


if __name__ == "__main__":
    unittest.main()
