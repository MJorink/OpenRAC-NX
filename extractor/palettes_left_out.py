#!/usr/bin/env python3
"""Lists the model classes of a Deadlocked disc whose other palettes an export leaves out.

    python3 palettes_left_out.py DISC.iso [--levels DIR] [--jobs N]

A moby's header says how many palettes its class has (byte 0xb, moby_class.class_palettes), and the
game picks one by the moby: a team's colour, the hero's red suit. One that is not exported shows as
palette 0. Without --levels the extractor's own classes are counted; with it, those of the export in
DIR (level_NN/manifest.json, "moby_palettes"). Classes whose other palettes are pictures equal to
their first are left alone. Ends with 1 when something is left out."""
from __future__ import annotations

import argparse
import json
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import moby_class
import wads
from disc import Disc
from level import load_wad_level


def palettes_of(level) -> tuple[dict[int, set[int]], dict[int, set[int]]]:
    """(what the disc has, what moby_classes gives) of LEVEL: the other palettes' numbers by class."""
    built, original = {}, moby_class.moby_class

    def noted(data, remap, name, *rest, **options):
        # A bangle's part is its class's data again.
        if "packet_range" not in options:
            built[int(name.split("_")[1])] = (bytes(data), remap)
        return original(data, remap, name, *rest, **options)

    moby_class.moby_class = noted
    try:
        classes = moby_class.moby_classes(level)
    finally:
        moby_class.moby_class = original
    drawn = {number: made for number, made in built.items() if classes.get(number) is not None}
    disc = {number: set(moby_class.class_palettes(level, *made)) for number, made in drawn.items()}
    return ({number: found for number, found in disc.items() if found},
            {number: set(classes[number].palettes) for number in drawn})


def exported(folder: Path) -> dict[int, set[int]]:
    """The other palettes' numbers by class in the exported level FOLDER."""
    result: dict[int, set[int]] = {}
    for row in json.loads((folder / "manifest.json").read_text(encoding="utf-8"))["moby_palettes"]:
        result.setdefault(row["classes"][0], set()).add(row["palette"])
    return result


def left_out(disc: dict[int, set[int]], given: dict[int, set[int]]) -> dict[int, list[int]]:
    """The palettes of DISC that GIVEN lacks, by class."""
    missing = {number: sorted(found - given.get(number, set())) for number, found in disc.items()}
    return {number: found for number, found in missing.items() if found}


def count(iso: Path, number: int, levels: Path | None) -> tuple[int, int, dict[int, list[int]]] | None:
    disc = Disc(iso)
    source = wads.WadDisc(disc, wads.identify(disc))
    level = load_wad_level(source, source.level(number))
    if level is None:
        return None
    has, gives = palettes_of(level)
    if levels is not None:
        gives = exported(levels / f"level_{number:02}")
    return number, len(has), left_out(has, gives)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("iso", type=Path)
    parser.add_argument("--levels", type=Path)
    parser.add_argument("--jobs", type=int, default=2)
    options = parser.parse_args()
    disc = Disc(options.iso)
    source = wads.WadDisc(disc, wads.identify(disc))
    numbers = [level["id"] for level in source.levels() if wads.LEVEL in level]
    missing = classes = 0
    with ProcessPoolExecutor(options.jobs) as pool:
        for result in pool.map(count, [options.iso] * len(numbers), numbers, [options.levels] * len(numbers)):
            if result is None:
                continue
            number, having, lacks = result
            classes += having
            missing += len(lacks)
            print(f"level {number:2}: {having} classes with other palettes, left out: {lacks or 'none'}", flush=True)
    print(f"{classes} classes in all, {missing} left out")
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
