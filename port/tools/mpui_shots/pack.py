#!/usr/bin/env python3
"""Packs what mpui_shots draws with from a Deadlocked disc: the fonts, the pictures the online
menus show, the shapes of their frame and the texts, all languages.

    python3 extractor/extract.py pictures DISC.iso assets/rac4-pictures
    /usr/bin/env python3 port/tools/mpui_shots/pack.py DISC.iso assets/rac4-pictures OUT

Needs Pillow only to read the PNGs back. OUT/index.txt has a line for each thing, OUT/*.rgba the
pictures. Disc data: never commit any of it.
"""
import io
import json
import struct
import sys
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "extractor"))

import disc as discs  # noqa: E402
import formats  # noqa: E402
import level as levels  # noqa: E402
import pictures as disc_pictures  # noqa: E402
import wads  # noqa: E402

LANGUAGES = {1: 0, 2: 2, 3: 4, 4: 3, 5: 5}  # the port's number: the disc's
LEVELS = (1, 2, 4, 5, 6, 7, 8, 10, 11, 13, 14)
WEAPONS = (95549, 95553, 95552, 95554, 95550, 95546, 95547, 95548)
MAP_PHOTO, WEAPON, BANNER, BACKGROUND, ART = 1, 64, 0x7E00, 0x7E01, 0x7E40
# The disc's table of contents: its sector, the multiplayer menus' pictures (first sector of the
# group, sector and sectors in it), and the layouts.
CONTENTS, ART_FILE, LAYOUTS_GROUP, LAYOUTS_FILE = 1001, 0xC3CC, 0x69C, 0x938
ART_PICTURES = 73
# The shapes at a frame's corners, by their place in the layouts (host/mp_steel.c).
SHAPES = (0x154, 0x1B8, 0x21C, 0x280, 0x2F4, 0x368, 0x3DC, 0x444, 0x558, 0x5F4,
          0x658, 0x6BC, 0x720, 0x834, 0x8C4, 0x92C, 0x994, 0x9FC, 0xAA8)


def sectors(iso: Path, first: int, count: int) -> bytes:
    with iso.open("rb") as file:
        file.seek(first * 2048)
        return file.read(count * 2048)


def menu_art(iso: Path) -> list:
    """The multiplayer menus' pictures, each a compressed picture file."""
    contents = sectors(iso, CONTENTS, 64)
    base, first, count = struct.unpack_from("<3I", contents, ART_FILE)
    data = sectors(iso, base + first, count)
    places = struct.unpack_from(f"<{2 * ART_PICTURES}I", data, 8)
    return [disc_pictures.pif(formats.wad(data[at:at + size])) for at, size in zip(places[::2], places[1::2])]


def frame_shapes(iso: Path) -> list[str]:
    """A line for each shape: whether it is lines, its points in pixels, its parts' corners."""
    contents = sectors(iso, CONTENTS, 64)
    base, = struct.unpack_from("<I", contents, LAYOUTS_GROUP)
    data = sectors(iso, base + struct.unpack_from("<I", contents, LAYOUTS_FILE)[0], 4)
    lines = []
    for number, at in enumerate(SHAPES):
        points, = struct.unpack_from("<I", data, at)
        corners, points_count, parts, is_lines = struct.unpack_from("<IHHB", data, at + 0xC)
        each = 2 if is_lines else 4
        xy = struct.unpack_from(f"<{2 * points_count}h", data, at + points)
        order = data[at + 0xC + corners:][:each * parts]
        lines.append(f"shape {number} {is_lines} {points_count} {parts} "
                     + " ".join(str(v / 16) for v in xy) + " " + " ".join(map(str, order)))
    return lines


def texts(source, language: int) -> dict[int, bytes]:
    """Level 0's texts in one language (extractor: a gameplay file's head has their places)."""
    data = levels.load_wad_level(source, source.level(0)).gameplay
    at, = struct.unpack_from("<I", data, 0xc + 4 * language)
    count, = struct.unpack_from("<I", data, at)
    out = {}
    for n in range(count):
        offset, number = struct.unpack_from("<Ii", data, at + 8 + 16 * n)
        start = at + 8 + offset
        out[number & 0xffff] = data[start:data.index(b"\0", start)]
    return out


def main() -> None:
    iso, pictures, out = map(Path, sys.argv[1:4])
    out.mkdir(parents=True, exist_ok=True)
    listing = json.loads((pictures / "pictures.json").read_text(encoding="utf-8"))
    lines = []

    def add(key: str, file: str, side: int = 0) -> None:
        image = Image.open(pictures / file).convert("RGBA")
        if side:
            image = image.resize((side, side * image.height // image.width), Image.BOX)
        name = key.replace(" ", "_") + ".rgba"
        (out / name).write_bytes(image.tobytes())
        lines.append(f"image {key} {image.width} {image.height} {name}")

    groups: dict[str, dict[int, str]] = {}
    for entry in listing["pictures"]:
        groups.setdefault(entry["group"], {})[entry.get("number", len(groups.get(entry["group"], {})))] = entry["file"]
    for n, number in enumerate(LEVELS):
        add(f"picture {MAP_PHOTO + n}", f"loading/map_{number:02}.png", 256)
    for n, number in enumerate(WEAPONS):
        add(f"picture {WEAPON + n}", f"hud/{number}.png")
    add(f"picture {BANNER}", "menu/menu_12.png")
    add(f"picture {BACKGROUND}", "menu/menu_16.png")
    for n, texture in enumerate(menu_art(iso)):
        image = Image.open(io.BytesIO(texture.png())).convert("RGBA")
        (out / f"art_{n}.rgba").write_bytes(image.tobytes())
        lines.append(f"image picture {ART + n} {image.width} {image.height} art_{n}.rgba")
    # The campaign's planets and heroes (host/mp_front_pictures.c).
    for group, first in (("planet", 0x7EA0), ("destination", 0x7EB0), ("save_slot", 0x7EC0)):
        for n in range(16):
            if n in groups[group]:
                add(f"picture {first + n}", groups[group][n])
    add(f"picture {0x7ED0}", groups["destination_online"][1])
    add(f"picture {0x7ED1}", groups["results"][1])
    lines += frame_shapes(iso)
    # The front end's fonts: Deadlocked's menus print everything in the first (mp_front.c). 2 and 3
    # are what Up Your Arsenal's look is tried with.
    for mine, theirs in ((0, 0), (1, 0), (2, 1), (3, 0)):
        font = listing["fonts"][theirs]
        for page, file in font["pages"].items():
            add(f"page {mine} {page}", file)
        for code, g in font["glyphs"].items():
            lines.append(f"glyph {mine} {code} {g['page']} {g['x']} {g['y']} {g['width']} {g['height']}"
                         f" {g['left']} {g['right']} {g['top']}")
            for after, by in g.get("kerning", {}).items():
                lines.append(f"kern {mine} {code} {after} {by}")
    source_disc = discs.Disc(iso)
    source = wads.WadDisc(source_disc, wads.identify(source_disc))
    for mine, theirs in LANGUAGES.items():
        for number, text in texts(source, theirs).items():
            lines.append(f"text {mine} {number} {text.hex()}")
    (out / "index.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")


main()
