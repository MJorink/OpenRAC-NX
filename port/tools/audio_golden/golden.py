#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""
Hashes of the sound of regression runs, to tell whether a change left the mix the same bit for bit.

  regress.py run --game rac1-ntsc --out RUN --env OPENRAC_AUDIO_DUMP=mix.wav    plays the levels
  golden.py save RUN FILE.tsv       writes one line a level: its mix's hash, length and level
  golden.py check RUN FILE.tsv      compares RUN with the file; exits 1 when a mix differs

The runs are regress.py's (docs/port/REGRESSION.md): OPENRAC_AUDIO_TICKED makes each tick render its
own samples, so two runs of one build have the same sound. The file holds hashes and numbers alone,
never sound. A hash holds on one platform and build type: another compiler may round a float
otherwise, so compare a change with a file made on the same machine.
"""
import argparse
import array
import hashlib
import math
import sys
import wave
from pathlib import Path

HEADER = "# level\tsha256 of the samples\tseconds\tpeak dBFS\tRMS dBFS"


def decibels(level: float) -> float:
    """LEVEL (1 is full scale) in dBFS; -144, a 24-bit silence, for none."""
    return 20.0 * math.log10(level) if level > 0.0 else -144.0


def measure(path: Path) -> tuple[str, float, float, float]:
    """The hash of a dump's samples, its length in seconds, its peak and its RMS in dBFS."""
    with wave.open(str(path), "rb") as dump:
        frames, channels, rate = dump.getnframes(), dump.getnchannels(), dump.getframerate()
        data = dump.readframes(frames)
    samples = array.array("h", data)
    if sys.byteorder == "big":
        samples.byteswap()
    # 32,768 is a 16-bit sample's full scale.
    peak = max((abs(s) for s in samples), default=0) / 32768.0
    rms = math.sqrt(sum(s * s for s in samples) / max(1, len(samples))) / 32768.0
    seconds = len(samples) / channels / rate
    return hashlib.sha256(data).hexdigest(), seconds, decibels(peak), decibels(rms)


def read_run(run: Path, name: str) -> dict[str, str]:
    """Each level folder of RUN that has a dump, to its line's fields after the level."""
    lines = {}
    for path in sorted(run.glob(f"*/{name}")):
        digest, seconds, peak, rms = measure(path)
        lines[path.parent.name] = f"{digest}\t{seconds:.2f}\t{peak:.1f}\t{rms:.1f}"
    return lines


def read_golden(path: Path) -> dict[str, str]:
    """The lines of a golden file, by level."""
    rows = (line.split("\t", 1) for line in path.read_text(encoding="utf-8").splitlines()
            if line and not line.startswith("#"))
    return {level: rest for level, rest in rows}


def compare(golden: dict[str, str], run: dict[str, str]) -> list[str]:
    """What differs between a golden file and a run, one line a level; empty when nothing does."""
    differences = []
    for level in sorted(golden.keys() | run.keys()):
        if level not in run:
            differences.append(f"{level}: not in the run")
        elif level not in golden:
            differences.append(f"{level}: not in the golden file")
        elif golden[level] != run[level]:
            differences.append(f"{level}: was {golden[level]}, is {run[level]}")
    return differences


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("command", choices=("save", "check"))
    parser.add_argument("run", type=Path, help="a run's folder, one folder a level in it")
    parser.add_argument("golden", type=Path, help="the file of hashes")
    parser.add_argument("--dump", default="mix.wav", help="the dumps' file name (%(default)s)")
    args = parser.parse_args(argv)
    run = read_run(args.run, args.dump)
    if not run:
        print(f"no {args.dump} in the levels of {args.run}", file=sys.stderr)
        return 2
    if args.command == "save":
        text = "\n".join([HEADER, *(f"{level}\t{rest}" for level, rest in run.items())]) + "\n"
        args.golden.write_text(text, encoding="utf-8", newline="\n")
        print(f"{len(run)} levels written to {args.golden}")
        return 0
    differences = compare(read_golden(args.golden), run)
    for line in differences:
        print(line)
    print(f"{len(run)} levels, {len(differences)} different")
    return 1 if differences else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
