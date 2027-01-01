#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Draws every online screen of Deadlocked with mpui_shots and lays them out on sheets.

    uv run --with pillow sheet.py PROGRAM PACK OUT [--only NAME,NAME] [--language N] [--touch]

PROGRAM is the built mpui_shots, PACK pack.py's folder, OUT a folder for the pictures: one sheet per
width (43, 169, 219), each screen full size in OUT/shots.
"""

import argparse
import concurrent.futures
import pathlib
import subprocess

from PIL import Image, ImageDraw

WIDTHS = {"43": 1.0, "169": 4 / 3, "219": 1.75}
UP, DOWN, LEFT, RIGHT, ACCEPT, BACK, SQUARE, CIRCLE, L1, R1, L2, R2 = (1 << n for n in range(12))

# Name on the sheet: the demo's screen and what the player presses there.
SCREENS = {
    "online": ("online", []),
    "servers": ("servers", []),
    "find": ("find", []),
    "create": ("create", []),
    "create-2": ("create", [R1, UP, ACCEPT]),
    "create-3": ("create", [R1, ACCEPT]),
    "lobby": ("lobby", []),
    "staging": ("staging", []),
    "staging-start": ("staging", [ACCEPT]),
    "staging-skin": ("staging", [DOWN, DOWN, ACCEPT]),
    "staging-map": ("staging-map", []),
    "loading": ("loading", []),
    "results": ("results", []),
    "results-draw": ("results-draw", []),
    **{
        f"{page}-{who}": (f"{page}-{who}", [])
        for page in ("staging", "loading", "results")
        for who in ("full", "alone", "teams")
    },
    "staging-last": ("staging-full", [DOWN] * 27),
    "friends": ("friends", []),
    "friends-2": ("friends", [R1]),
    "friends-3": ("friends", [R1, R1]),
    "person": ("friends", [ACCEPT]),
    "clan": ("clan", []),
    "filters": ("find", [SQUARE]),
    "stats": ("stats", []),
    "stats-2": ("stats", [R1]),
    "stats-3": ("stats", [R1, R1]),
    "settings": ("settings", []),
    "settings-2": ("settings", [R1]),
    "settings-3": ("settings", [R1, R1]),
    "settings-4": ("settings", [R1, R1, R1]),
    "settings-5": ("settings", [R1, R1, R1, R1]),
    "page": ("page", []),
    "rules": ("rules", []),
    "rules-first": ("rules-first", []),
    "rules-long": ("rules-long", []),
    "rules-changed": ("rules-changed", []),
    "rules-failed": ("rules-failed", []),
    "leave": ("staging", [BACK]),
}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("program", type=pathlib.Path)
    parser.add_argument("pack", type=pathlib.Path)
    parser.add_argument("out", type=pathlib.Path)
    parser.add_argument("--only", default="")
    parser.add_argument("--language", type=int, default=1)
    parser.add_argument("--widths", default="43,169,219")
    parser.add_argument("--columns", type=int, default=4)
    parser.add_argument("--touch", action="store_true", help="as a phone's touch screen shows it")
    args = parser.parse_args()
    ending = "-touch" if args.touch else ""
    names = [name for name in args.only.split(",") if name] or list(SCREENS)
    shots = args.out / "shots"
    shots.mkdir(parents=True, exist_ok=True)

    def shoot(job: tuple[str, str]) -> Image.Image:
        name, width = job
        screen, presses = SCREENS[name]
        raw = shots / f"{name}-{width}-{args.language}{ending}.ppm"
        subprocess.run(
            [args.program, args.pack, raw, screen, str(WIDTHS[width]), str(args.language)]
            + [",".join(map(str, presses)), "touch" if args.touch else "pad"],
            check=True,
        )
        picture = Image.open(raw).convert("RGB")
        picture.save(raw.with_suffix(".png"))
        raw.unlink()
        return picture

    for width in args.widths.split(","):
        with concurrent.futures.ThreadPoolExecutor(6) as pool:
            pictures = list(pool.map(shoot, [(name, width) for name in names]))
        high = 448
        wide = round(high * 4 / 3 * WIDTHS[width])
        columns = min(args.columns, len(names))
        rows = -(-len(names) // columns)
        sheet = Image.new("RGB", (columns * (wide + 8), rows * (high + 24)), (24, 24, 24))
        draw = ImageDraw.Draw(sheet)
        for n, (name, picture) in enumerate(zip(names, pictures)):
            x, y = n % columns * (wide + 8), n // columns * (high + 24)
            draw.text((x + 4, y + 6), name, fill=(255, 255, 255))
            sheet.paste(picture.resize((wide, high), Image.LANCZOS), (x, y + 20))
        sheet.save(args.out / f"sheet-{width}-{args.language}{ending}.png")


if __name__ == "__main__":
    main()
