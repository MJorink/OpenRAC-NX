#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Writes port/taunter/spatial/hrtf_data.inc: the sixteen pairs of filters for headphones.

The measurements are the University of York's SADIE II database, version 2-2, subject D1 (the
Neumann KU100 dummy head), Apache License 2.0 (THIRD_PARTY_NOTICES.md). The file D1.zip is at
https://doi.org/10.5281/zenodo.12092466 and is not part of this repository:

    python3 port/tools/hrtf/make_hrtf.py D1.zip port/taunter/spatial/hrtf_data.inc

What is changed: sixteen directions are taken; the left and the right ear are made each other's
mirror image, so that a sound in front is in the middle; the colour all directions have in common
is taken out, since it is the dummy head's and not a direction's; the common delay is cut off, and
each filter ends after 128 taps.
"""

import argparse
import cmath
import hashlib
import io
import math
import struct
import sys
import zipfile
from pathlib import Path

SHA256 = "e5b58f6479d90cbc692a75ac2ccb8ad4385d22544121300733d2ef70bf2339e2"
TAPS = 128
FADE = 16  # The last taps go down to silence.
SIZE = 512  # Of the transforms: twice the measurements' length.
LEAD = 4  # The taps kept before the first ear hears anything.
# Azimuth, counted to the left as the database does, and elevation; the order of
# taunter/spatial/hrtf.h.
DIRECTIONS = (
    [(a, 0) for a in range(0, 360, 45)]
    + [(a, 45) for a in range(45, 360, 90)]
    + [(a, -45) for a in range(45, 360, 90)]
)


def fft(x: list[complex]) -> list[complex]:
    """Returns the discrete Fourier transform of `x`, a power of two long."""
    if len(x) == 1:
        return x
    even, odd = fft(x[0::2]), fft(x[1::2])
    half = len(x) // 2
    turned = [cmath.exp(-2j * math.pi * k / len(x)) * odd[k] for k in range(half)]
    return [even[k] + turned[k] for k in range(half)] + [even[k] - turned[k] for k in range(half)]


def inverse(x: list[complex]) -> list[complex]:
    """Returns the inverse of fft()."""
    return [v.conjugate() / len(x) for v in fft([v.conjugate() for v in x])]


def read_wav(data: bytes) -> list[list[float]]:
    """Returns the two channels of a 24-bit stereo WAV file at 48 kHz."""
    stream = io.BytesIO(data)
    if stream.read(4) != b"RIFF":
        raise ValueError("not a WAV file")
    stream.seek(12)
    channels = 0
    while True:
        head = stream.read(8)
        if len(head) < 8:
            raise ValueError("no samples")
        name, size = struct.unpack("<4sI", head)
        body = stream.read(size + (size & 1))
        if name == b"fmt ":
            _, channels, rate, _, _, bits = struct.unpack("<HHIIHH", body[:16])
            if (channels, rate, bits) != (2, 48000, 24):
                raise ValueError(f"unexpected format: {channels} channels, {rate} Hz, {bits} bits")
        if name == b"data":
            values = [
                int.from_bytes(body[i : i + 3], "little", signed=True) / 8388608
                for i in range(0, size - 2, 3)
            ]
            return [values[0::2], values[1::2]]


def measurement(archive: zipfile.ZipFile, azimuth: int, elevation: int) -> list[list[float]]:
    """Returns the left and the right ear's response for one direction."""
    name = f"D1/D1_HRIR_WAV/48K_24bit/azi_{azimuth},0_ele_{elevation},0.wav"
    return read_wav(archive.read(name))


def common_colour(pairs: list[list[list[float]]]) -> list[complex]:
    """Returns the filter, at each of SIZE frequencies, that takes out what all of `pairs` have."""
    power = [0.0] * SIZE
    for pair in pairs:
        for ear in pair:
            for k, v in enumerate(fft([complex(s) for s in ear] + [0j] * (SIZE - len(ear)))):
                power[k] += abs(v) ** 2 / (2 * len(pairs))
    smooth = []
    for k in range(SIZE // 2 + 1):
        # A third of an octave, so that a filter does not ring.
        low, high = int(k / 2 ** (1 / 6)), min(math.ceil(k * 2 ** (1 / 6)), SIZE // 2)
        smooth.append(sum(power[low : high + 1]) / (high + 1 - low))
    # Nothing is made more than 12 dB louder: the lowest and the highest tones are not in the
    # measurements.
    middle = sum(smooth[8:86]) / 78  # 750 Hz to 8 kHz.
    gain = [min(math.sqrt(middle / max(p, 1e-12)), 4.0) for p in smooth]
    # The same loudness with the least delay there can be (by the cepstrum).
    logs = [math.log(g) for g in gain]
    cepstrum = inverse([complex(v) for v in logs + logs[-2:0:-1]])
    folded = [cepstrum[0]] + [2 * v for v in cepstrum[1 : SIZE // 2]]
    folded += [cepstrum[SIZE // 2]] + [0j] * (SIZE // 2 - 1)
    return [cmath.exp(v) for v in fft(folded)]


def filtered(ear: list[float], colour: list[complex]) -> list[float]:
    """Returns `ear` through `colour`."""
    spectrum = fft([complex(s) for s in ear] + [0j] * (SIZE - len(ear)))
    return [v.real for v in inverse([a * b for a, b in zip(spectrum, colour)])]


def onset(ear: list[float]) -> int:
    """Returns the first sample that is more than a tenth of the loudest."""
    most = max(abs(v) for v in ear)
    return next(n for n, v in enumerate(ear) if abs(v) > most / 10)


def make(archive: zipfile.ZipFile) -> list[list[list[float]]]:
    """Returns the filters: by direction, then the left and the right ear's."""
    found = {d: measurement(archive, *d) for d in DIRECTIONS}
    # The left ear for a sound on one side is the right one's for the same sound on the other.
    pairs = []
    for azimuth, elevation in DIRECTIONS:
        here, there = found[(azimuth, elevation)], found[((360 - azimuth) % 360, elevation)]
        pairs.append([[(a + b) / 2 for a, b in zip(here[e], there[1 - e])] for e in (0, 1)])
    colour = common_colour(pairs)
    pairs = [[filtered(ear, colour) for ear in pair] for pair in pairs]
    start = min(onset(ear) for pair in pairs for ear in pair) - LEAD
    ends = [1.0] * (TAPS - FADE)
    ends += [0.5 + 0.5 * math.cos(math.pi * (n + 1) / FADE) for n in range(FADE)]
    pairs = [[[v * w for v, w in zip(ear[start:], ends)] for ear in pair] for pair in pairs]
    # Both ears together are, over all directions, as loud as the sound itself.
    power = sum(v * v for pair in pairs for ear in pair for v in ear) / len(pairs)
    return [[[v / math.sqrt(power) for v in ear] for ear in pair] for pair in pairs]


def write(filters: list[list[list[float]]], path: Path) -> None:
    """Writes `filters` as 16-bit numbers, a 32,768th each."""
    lines = [
        "// SPDX-License-Identifier: Apache-2.0",
        "// Copyright (c) 2018 The University of York; changed by the OpenRAC contributors, 2026",
        "//",
        "// Written by port/tools/hrtf/make_hrtf.py from the SADIE II database, version 2-2, subject D1",
        "// (THIRD_PARTY_NOTICES.md). Do not edit.",
        "//",
        "// By direction (hrtf.h): the left ear's 128 taps, then the right one's.",
    ]
    for (azimuth, elevation), pair in zip(DIRECTIONS, filters):
        lines.append(f"// {azimuth} degrees to the left, {elevation} up")
        for ear in pair:
            numbers = [f"{max(-32768, min(32767, round(v * 32768)))}," for v in ear]
            lines += [" ".join(numbers[n : n + 12]) for n in range(0, TAPS, 12)]
    path.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")


def main() -> int:
    """Runs the tool. Returns the exit code."""
    parser = argparse.ArgumentParser(description=(__doc__ or "").split("\n", maxsplit=1)[0])
    parser.add_argument("archive", type=Path, help="D1.zip of the database's version 2-2")
    parser.add_argument("output", type=Path, help="the file to write")
    args = parser.parse_args()
    data = args.archive.read_bytes()
    if hashlib.sha256(data).hexdigest() != SHA256:
        print(f"{args.archive}: not the D1.zip of version 2-2", file=sys.stderr)
        return 1
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        write(make(archive), args.output)
    return 0


if __name__ == "__main__":
    sys.exit(main())
