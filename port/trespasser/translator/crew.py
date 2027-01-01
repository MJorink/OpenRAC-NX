# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""How many worker processes a translation has, chosen again while it runs.

A build translates several games at once and gives each its share of the memory (--share). The others
are often done long before the biggest: Deadlocked's then went on alone for 24 minutes with 3 workers
on a machine of 24 threads. So the units are handed out in parts, and before each part the share is
that of the translations still running: when they left room for more workers, more are started.

Each translation holds a lock on a file in the system's temporary folder while it runs. The system
drops the lock when the process ends, however it ends.
"""
from __future__ import annotations

import os
import tempfile
from collections.abc import Callable, Iterable
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from openrac_common import resources

FOLDER = Path(tempfile.gettempdir()) / "openrac-hostgen"
# The parts the units are handed out in. A part ends when its last unit does, so not too many.
PARTS = 12
# More workers are started when there is room for this many times as many: starting them has its cost.
GROWTH = 1.5


def _lock(f) -> bool:
    """Takes the lock on an open file; False when another process has it."""
    try:
        if os.name == "nt":
            import msvcrt
            f.seek(0)
            msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl
            fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        return False
    return True


class Running:
    """This translation among those that run on the machine now."""

    def __init__(self, folder: Path = FOLDER):
        self.folder, self.file = folder, None
        try:
            folder.mkdir(parents=True, exist_ok=True)
            handle, name = tempfile.mkstemp(suffix=".run", dir=folder)
            self.file, self.name = os.fdopen(handle, "r+b"), Path(name)
            _lock(self.file)
        except OSError:
            self.close()

    def count(self) -> int | None:
        """The translations running, this one included; None when that cannot be told."""
        if self.file is None:
            return None
        found = 1
        for path in self.folder.glob("*.run"):
            if path == self.name:
                continue
            try:
                with open(path, "r+b") as f:
                    ended = _lock(f)
                if ended:
                    path.unlink()
                else:
                    found += 1
            except FileNotFoundError:
                continue
            except OSError:
                found += 1
        return found

    def close(self) -> None:
        if self.file is not None:
            self.file.close()
            self.file = None
            try:
                self.name.unlink(missing_ok=True)
            except OSError:
                pass  # Windows, while another translation counts: the next count takes it away


class Crew:
    """The workers a translation may have: JOBS when it was given (--jobs), else what the memory holds."""

    def __init__(self, jobs: int = 0, share: int = 1, reserve_mb: int = 0, most: int | None = None):
        self.jobs, self.share, self.reserve_mb, self.most = jobs, max(1, share), reserve_mb, most
        self.running: Running | None = None

    def workers(self, each_mb: int = resources.HOSTGEN_WORKER_MB, now: int = 0) -> int:
        """The workers there is room for, at EACH_MB of memory. NOW: those that run already, whose
        memory is theirs to keep."""
        if self.jobs > 0:
            return self.jobs
        self.running = self.running or Running()
        running = self.running.count()
        share = self.share if running is None else min(self.share, running)
        found = resources.hostgen_workers(share, self.reserve_mb, resources.memory_mb() + now * each_mb, each_mb=each_mb)
        return found if self.most is None else min(found, self.most)

    def close(self) -> None:
        if self.running is not None:
            self.running.close()


class Pool:
    """A process pool for UNITS units that grows between the parts of a map."""

    def __init__(self, crew: Crew, limit: Callable[[int], int], start: Callable[[int], ProcessPoolExecutor],
                 each_mb: int = resources.HOSTGEN_WORKER_MB):
        """LIMIT: the workers worth starting of so many; START: the executor of so many."""
        self.crew, self.limit, self.start, self.each_mb = crew, limit, start, each_mb
        self.jobs = max(1, limit(crew.workers(each_mb)))
        self.executor = start(self.jobs)

    def __enter__(self) -> Pool:
        return self

    def __exit__(self, *_) -> None:
        self.executor.shutdown()

    def grow(self) -> None:
        room = self.limit(self.crew.workers(self.each_mb, now=self.jobs))
        if room >= self.jobs * GROWTH and room > self.jobs:
            self.executor.shutdown()
            self.jobs = room
            self.executor = self.start(room)

    def map(self, work: Callable, items: Iterable) -> list:
        """WORK of each item, in the items' order."""
        items, out = list(items), []
        size = max(1, -(-len(items) // (1 if self.crew.jobs > 0 else PARTS)))
        for at in range(0, len(items), size):
            if at:
                self.grow()
            out.extend(self.executor.map(work, items[at:at + size]))
        return out
