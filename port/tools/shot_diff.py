#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""How far two runs' shots (OPENRAC_SHOT) differ, shot by shot, with Pillow.

    shot_diff.py A B
    shot_diff.py A --brightness LEFT TOP RIGHT BOTTOM

Each PNG in folder A is compared with the one of the same name in B: the pixels whose largest
channel difference is over 0, and over 8, and the largest difference. A shot missing from B is
counted as missing, so a run that stopped early shows.

With --brightness, print the rectangle's mean RGB value (0 to 255) for each shot in A in frame
order, including shots between ticks. The right and bottom pixel coordinates are excluded.
"""

import argparse
import csv
import re
import sys
from pathlib import Path

from PIL import Image, ImageChops, ImageStat


def shot_order(path: Path) -> tuple[int, int, str]:
    """Sort a tick before its _b1, _b2, ... shots, with or without the _enhanced suffix."""
    match = re.search(r"(\d+)(?:_b(\d+))?(?:_enhanced)?$", path.stem)
    if not match:
        return 0, 0, path.name
    return int(match[1]), int(match[2] or 0), path.name


def brightness(path: Path, box: tuple[int, int, int, int]) -> float:
    """Measure the mean of all three colour channels without padding a bad crop with black."""
    left, top, right, bottom = box
    with Image.open(path) as image:
        if not (0 <= left < right <= image.width and 0 <= top < bottom <= image.height):
            raise ValueError(f"{path.name}: invalid rectangle {box} for {image.size}")
        return sum(ImageStat.Stat(image.crop(box).convert("RGB")).mean) / 3


def diff(a: Path, b: Path) -> tuple[int, int, int]:
    """Two shots' pixels whose largest channel difference is over 0, and over 8, and the largest
    difference. Shots of other sizes differ in every pixel of the larger."""
    first, second = Image.open(a).convert("RGB"), Image.open(b).convert("RGB")
    if first.size != second.size:
        pixels = max(first.size[0] * first.size[1], second.size[0] * second.size[1])
        return pixels, pixels, 255
    bands = ImageChops.difference(first, second).split()
    largest = ImageChops.lighter(ImageChops.lighter(bands[0], bands[1]), bands[2])
    h = largest.histogram()
    return sum(h[1:]), sum(h[9:]), max((i for i, n in enumerate(h) if n), default=0)


def main() -> int:
    """Compare two runs or measure the brightness of a rectangle in one run."""
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("a", type=Path)
    parser.add_argument("b", type=Path, nargs="?")
    parser.add_argument(
        "--brightness", type=int, nargs=4, metavar=("LEFT", "TOP", "RIGHT", "BOTTOM")
    )
    args = parser.parse_args()
    a, b = args.a, args.b
    if args.brightness:
        if b is not None:
            parser.error("--brightness takes one folder")
        shots = sorted(a.glob("*.png"), key=shot_order)
        if not shots:
            parser.error(f"no shots in {a}")
        writer = csv.writer(sys.stdout, lineterminator="\n")
        writer.writerow(("shot", "mean_rgb"))
        try:
            for shot in shots:
                writer.writerow((shot.name, f"{brightness(shot, tuple(args.brightness)):.4f}"))
        except (OSError, ValueError) as error:
            parser.error(str(error))
        return 0
    if b is None:
        parser.error("give a second folder or --brightness")
    total = big = worst = missing = 0
    for shot in sorted(a.glob("*.png")):
        other = b / shot.name
        if not other.exists():
            missing += 1
            continue
        differ, over, top = diff(shot, other)
        print(f"{shot.name}: {differ} pixels differ, {over} by more than 8, by up to {top}")
        total, big, worst = total + differ, big + over, max(worst, top)
    print(f"{a} against {b}: {total} pixels differ, {big} by more than 8, by up to {worst}; {missing} shots missing")
    return 0


if __name__ == "__main__":
    sys.exit(main())
