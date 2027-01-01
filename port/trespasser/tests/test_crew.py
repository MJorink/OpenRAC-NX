# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""crew: a translation gets the workers that the others left room for."""
import subprocess
import sys
import tempfile
import unittest
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
from unittest import mock

ROOT = next(p for p in Path(__file__).resolve().parents if (p / "CONTRIBUTING.md").is_file())
sys.path.insert(0, str(ROOT / "port" / "trespasser"))
sys.path.insert(0, str(ROOT / "tools"))

from translator import crew  # noqa: E402

HOLD = """
import sys
sys.path[:0] = [{tools!r}, {here!r}]
from pathlib import Path
from translator import crew
running = crew.Running(Path({folder!r}))
print("held", flush=True)
sys.stdin.read()
"""


class RunningTranslations(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)

    def other(self) -> subprocess.Popen:
        code = HOLD.format(tools=str(ROOT / "tools"), here=str(ROOT / "port/trespasser"), folder=str(self.folder))
        process = subprocess.Popen([sys.executable, "-c", code], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        self.addCleanup(process.stdout.close)
        self.addCleanup(process.stdin.close)
        self.assertEqual(process.stdout.readline(), "held\n")
        return process

    def test_counts_the_others_until_they_end_however_they_end(self):
        mine = crew.Running(self.folder)
        self.addCleanup(mine.close)
        self.assertEqual(mine.count(), 1)
        others = [self.other(), self.other()]
        self.assertEqual(mine.count(), 3)
        others[0].kill()
        others[0].wait()
        self.assertEqual(mine.count(), 2)
        others[1].kill()
        others[1].wait()
        self.assertEqual(mine.count(), 1)

    def test_the_share_is_that_of_the_translations_still_running(self):
        hands = crew.Crew(share=4, reserve_mb=24 * 512)
        hands.running = mock.Mock()
        with mock.patch.object(crew.resources, "memory_mb", return_value=26621), \
                mock.patch.object(crew.resources, "cpu_count", return_value=24):
            found = []
            for running in (4, 2, 1, None):
                hands.running.count.return_value = running
                found.append(hands.workers())
        self.assertEqual(found, [3, 7, 17, 3])

    def test_a_number_given_is_that_number(self):
        hands = crew.Crew(jobs=5, share=4)
        self.assertEqual(hands.workers(), 5)
        self.assertIsNone(hands.running)


class Growing(unittest.TestCase):
    def test_a_pool_grows_between_parts_and_keeps_the_order(self):
        started, room = [], iter([1, 1, 2, 2] + [9] * 20)
        hands = mock.Mock(jobs=0)
        hands.workers.side_effect = lambda each_mb, now=0: next(room)

        def start(jobs):
            started.append(jobs)
            return ProcessPoolExecutor(jobs)

        with crew.Pool(hands, lambda jobs: min(jobs, 3), start) as pool:
            self.assertEqual(pool.map(abs, range(-24, 0)), list(range(24, 0, -1)))
        self.assertEqual(started, [1, 2, 3])


if __name__ == "__main__":
    unittest.main()
