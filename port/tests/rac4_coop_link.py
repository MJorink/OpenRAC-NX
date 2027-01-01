# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Join three programs over Deadlocked's co-op test link, the guests before their host.

Usage: rac4_coop_link.py PROGRAM...   (PROGRAM may have a launcher before it, such as wine)
"""

import socket
import subprocess
import sys

SEATS = 3
LIMIT = 45


def main():
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        port = probe.getsockname()[1]

    programs = []
    try:
        for seat in (*range(1, SEATS), 0):
            command = [*sys.argv[1:], str(port), str(seat), str(SEATS)]
            program = subprocess.Popen(command, stdout=subprocess.PIPE, text=True)
            programs.append(program)
            if seat != 0:
                # He has called a host who is not there.
                line = program.stdout.readline()
                assert line.strip() == "ready", f"seat {seat} said {line!r}"
        for program in programs:
            out, _ = program.communicate(timeout=LIMIT)
            print(out, end="")
            assert program.returncode == 0, f"a seat ended with {program.returncode}"
    finally:
        for program in programs:
            if program.poll() is None:
                program.kill()
                program.wait()


if __name__ == "__main__":
    main()
