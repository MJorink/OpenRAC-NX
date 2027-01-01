# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""make_room (.crow/scripts/lib.sh): which kept build folders go when an agent's disk runs low."""

import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time
import unittest


LIB = Path(__file__).resolve().parents[1] / ".crow/scripts/lib.sh"

# The disk is made up: each build folder takes 10 GB of it. BUSY is a system that another run
# builds meanwhile, and FLOCK=no stands for macOS and Windows, which have no flock.
SCRIPT = r'''
set -euo pipefail
. "$LIB"
cache=$CACHE host_cache=$HOST_CACHE
free_gb() { echo $((DISK - 10 * $(find "$cache" -path '*/build/*' -prune | wc -l))); }
command() { if [ "$FLOCK" = no ] && [ "$*" = "-v flock" ]; then return 1; fi; builtin command "$@"; }
if [ -n "$BUSY" ]; then
    (lock "build-$BUSY"; touch "$cache/busy"; exec sleep 60) > /dev/null 2>&1 &
    cleanup_pids+=($!)
    until [ -e "$cache/busy" ]; do sleep 0.05; done
fi
lock_cache
make_room current
[ ${#held_locks[@]} = 1 ] || { echo "a lock was left behind"; exit 1; }
unlock_cache
'''


@unittest.skipIf(os.name == "nt" or not shutil.which("bash"), "a POSIX system with Bash required")
class MakeRoom(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.cache = self.root / "cache"
        # lib.sh writes into the checkout it is in.
        self.lib = self.root / "checkout/.crow/scripts/lib.sh"
        self.lib.parent.mkdir(parents=True)
        shutil.copy(LIB, self.lib)
        # The days since each folder's last use.
        for name, days in {"current/linux": 30, "old/linux": 9, "old/android": 5,
                           "other/linux": 2, "other/android": 0.1}.items():
            key, system = name.split("/")
            folder = self.cache / "pixi-envs" / key / "build" / system
            (folder / "port_build_standalone").mkdir(parents=True)
            used = time.time() - days * 86400
            os.utime(folder, (used, used))

    def left(self, disk, busy="", flock="yes", host_cache="true"):
        """The build folders left when all five leave DISK - 50 GB free, and what the run said."""
        result = subprocess.run(
            ["bash", "-c", SCRIPT], capture_output=True, text=True, timeout=50,
            env={**os.environ, "LIB": str(self.lib), "CACHE": str(self.cache), "DISK": str(disk),
                 "BUSY": busy, "FLOCK": flock, "HOST_CACHE": host_cache})
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertFalse((self.cache / ".old-build-folder").exists())
        folders = (self.cache / "pixi-envs").glob("*/build/*")
        return sorted(f"{f.parts[-3]}/{f.name}" for f in folders), result.stdout

    ALL = ["current/linux", "old/android", "old/linux", "other/android", "other/linux"]

    def test_nothing_goes_while_there_is_room(self):
        self.assertEqual(self.left(disk=90)[0], self.ALL)

    def test_the_longest_unused_go_first_and_only_until_there_is_room(self):
        left, said = self.left(disk=80)
        self.assertEqual(left, ["current/linux", "old/android", "other/android", "other/linux"])
        self.assertIn("removing pixi-envs/old/build/linux,", said)

    def test_this_pixi_lock_and_the_last_12_hours_stay_on_a_full_disk(self):
        self.assertEqual(self.left(disk=50)[0], ["current/linux", "other/android"])

    def test_a_folder_being_built_stays_and_is_not_waited_for(self):
        for flock in ("yes", "no"):
            with self.subTest(flock=flock):
                (self.cache / "busy").unlink(missing_ok=True)
                self.assertEqual(self.left(disk=50, busy="linux", flock=flock)[0],
                                 ["current/linux", "old/linux", "other/android", "other/linux"])

    def test_the_rest_of_a_stopped_removal_goes(self):
        (self.cache / ".old-build-folder/port_build_standalone").mkdir(parents=True)
        self.assertEqual(self.left(disk=90)[0], self.ALL)

    def test_an_agent_without_build_folders_goes_on(self):
        shutil.rmtree(self.cache / "pixi-envs")
        self.assertEqual(self.left(disk=0)[0], [])

    def test_a_cache_of_this_run_only_is_left_alone(self):
        self.assertEqual(self.left(disk=50, host_cache="false")[0], self.ALL)


if __name__ == "__main__":
    unittest.main()
