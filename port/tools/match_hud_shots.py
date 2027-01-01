#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Pictures of Deadlocked's online match HUD without the game, from what tests/rac4_mp_match_test.c
says each scene draws and the fonts of a disc.

    match_hud_shots.py widths PICTURES INDEX
    rac4_mp_match_test SCENES INDEX [LAYOUTS]
    match_hud_shots.py draw PICTURES SCENES OUT [--behind FRAME.png] [--markers DIR] [--art DIR]

PICTURES is the folder the extractor wrote a disc's pictures to (pictures.json); --markers has the
reticle pictures by number, 38.png for 0x26; --art the score screen's and the HUD's, 35.png and
95599.png. Needs Pillow."""
import argparse
import json
from pathlib import Path

from PIL import Image

SCALE = 2
WIDTH, HEIGHT = 512, 416


def unpack(ink):
    """The game's colour: 0x80 is a whole one."""
    value = int(ink, 16)
    return value & 255, value >> 8 & 255, value >> 16 & 255, min(255, (value >> 24) * 2)


def tinted(image, ink):
    """The console's modulation: a texel times the colour, where 0x80 leaves it as it is."""
    value = int(ink, 16)
    by = [(value >> shift & 255) / 128 for shift in (0, 8, 16, 24)]
    return Image.merge("RGBA", [
        band.point(lambda v, k=k: min(255, int(v * k))) for band, k in zip(image.split(), by)
    ])


def triangle(layer, at, inks):
    (ax, ay), (bx, by), (cx, cy) = at
    area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax)
    if abs(area) < 1e-6:
        return
    pixels = layer.load()
    for y in range(max(0, int(min(ay, by, cy))), min(layer.height, int(max(ay, by, cy)) + 1)):
        for x in range(max(0, int(min(ax, bx, cx))), min(layer.width, int(max(ax, bx, cx)) + 1)):
            px, py = x + 0.5, y + 0.5
            v = ((px - ax) * (cy - ay) - (py - ay) * (cx - ax)) / area
            w = ((bx - ax) * (py - ay) - (by - ay) * (px - ax)) / area
            u = 1 - v - w
            if min(u, v, w) >= -1e-6:
                pixels[x, y] = tuple(int(u * a + v * b + w * c + 0.5) for a, b, c in zip(*inks))


class Fonts:
    def __init__(self, folder):
        listing = json.loads((folder / "pictures.json").read_text(encoding="utf-8"))["fonts"]
        self.glyphs = [{int(c): g for c, g in font["glyphs"].items()} for font in listing]
        self.pages = [
            {int(n): Image.open(folder / file).convert("RGBA") for n, file in font["pages"].items()}
            for font in listing
        ]

    def codes(self, text):
        at = 0
        while at < len(text):
            code = text[at]
            if code == 0x80 and at + 1 < len(text):
                at += 1
                code = 0x7F + text[at]
            at += 1
            yield code

    def advance(self, font, code):
        if code not in self.glyphs[font]:
            return 6
        glyph = self.glyphs[font][code]
        return glyph["width"] - glyph["left"] + glyph["right"]


class Picture:
    def __init__(self, side, behind):
        self.side = side
        self.image = Image.new("RGBA", (int((WIDTH + 2 * side) * SCALE), HEIGHT * SCALE), (90, 100, 90, 255))
        if behind:
            self.image.paste(Image.open(behind).convert("RGBA").resize(self.image.size))

    def paste(self, image, x, y):
        self.image.alpha_composite(image, (max(0, int(x)), max(0, int(y)))) if x > -image.width and y > -image.height \
            and x < self.image.width and y < self.image.height else None

    def place(self, x, y):
        return (x + self.side) * SCALE, y * SCALE

    def box(self, x0, y0, x1, y1, ink):
        size = int((x1 - x0) * SCALE), int((y1 - y0) * SCALE)
        if min(size) > 0:
            self.paste(Image.new("RGBA", size, unpack(ink)), *self.place(x0, y0))

    def quad(self, corners):
        """Four corners in strip order, each (x, y, ink), blended between them."""
        places = [self.place(x, y) for x, y, _ in corners]
        inks = [unpack(ink) for _, _, ink in corners]
        left, top = (int(min(p[k] for p in places)) for k in (0, 1))
        right, bottom = (int(max(p[k] for p in places)) + 1 for k in (0, 1))
        size = right - left, bottom - top
        if min(size) < 1:
            return
        layer = Image.new("RGBA", size)
        for three in ((0, 1, 2), (1, 2, 3)):
            triangle(layer, [(places[n][0] - left, places[n][1] - top) for n in three], [inks[n] for n in three])
        self.paste(layer, left, top)

    def sprite(self, image, x, y, w, h, ink):
        size = max(1, round(w * SCALE)), max(1, round(h * SCALE))
        self.paste(tinted(image.resize(size), ink), *self.place(x, y))


def text(picture, fonts, field, body):
    x, y, sx, sy = map(float, field[:4])
    ink, align, shadow, shadow_ink = field[4], int(field[5]), int(field[6]), field[7]
    dx, dy, font = float(field[8]), float(field[9]), int(field[10])
    codes = list(fonts.codes(body))
    glyphs = fonts.glyphs[font]
    width = sum(fonts.advance(font, c) for c in codes) * sx
    high = max((glyphs[c]["height"] for c in codes if c in glyphs), default=0) * sy
    x -= width * (align % 3) / 2
    y -= high * (align // 3) / 2
    for code in codes:
        if code in glyphs and code != 32:
            g = glyphs[code]
            cell = fonts.pages[font][g["page"]].crop((g["x"], g["y"], g["x"] + g["width"], g["y"] + g["height"]))
            for by_x, by_y, colour in [(dx, dy, shadow_ink)] * bool(shadow) + [(0, 0, ink)]:
                picture.sprite(cell, x - g["left"] * sx + by_x, y + g["top"] * sy + by_y,
                               g["width"] * sx, g["height"] * sy, colour)
        x += fonts.advance(font, code) * sx


def draw(args):
    fonts = Fonts(args.pictures)
    sheet = Image.open(args.scenes / "badges.pgm")
    white = Image.new("RGBA", sheet.size, "white")
    white.putalpha(sheet)
    args.out.mkdir(parents=True, exist_ok=True)
    for scene in sorted(args.scenes.glob("*.txt")):
        rows = [line.split() for line in scene.read_text().splitlines()]
        picture = Picture(int(rows[0][1]), args.behind)
        for kind, *field in rows[1:]:
            if kind == "box":
                picture.box(*map(float, field[:4]), field[4])
            elif kind == "print":
                text(picture, fonts, field, bytes.fromhex(field[11]) if len(field) > 11 else b"")
            elif kind == "badge":
                n, (x, y, size) = int(field[0]), map(float, field[1:4])
                cell = sheet.width // 8
                part = white.crop((n % 8 * cell, n // 8 * cell, n % 8 * cell + cell, n // 8 * cell + cell))
                picture.sprite(part, x - size / 2, y - size / 2, size, size, field[4])
            elif kind == "quad":
                picture.quad([(float(field[n]), float(field[n + 1]), field[n + 2]) for n in range(0, 12, 3)])
            elif kind == "picture" and args.art:
                x0, y0, x1, y1, u0, v0, u1, v1 = map(float, field[1:9])
                art = Image.open(args.art / f"{field[0]}.png").convert("RGBA")
                cell = art.resize((round(u1 - u0), round(v1 - v0)), box=(0, 0, *art.size))
                picture.sprite(cell, x0, y0, x1 - x0, y1 - y0, field[9])
            elif kind == "marker" and args.markers:
                x, y, size = map(float, field[:3])
                part = Image.open(args.markers / f"{int(field[4])}.png").convert("RGBA")
                picture.sprite(part, x - size / 2, y - size / 2, size, size, field[3])
        picture.image.convert("RGB").save(args.out / f"{scene.stem}.png")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    widths = commands.add_parser("widths")
    widths.add_argument("pictures", type=Path)
    widths.add_argument("index", type=Path)
    shots = commands.add_parser("draw")
    shots.add_argument("pictures", type=Path)
    shots.add_argument("scenes", type=Path)
    shots.add_argument("out", type=Path)
    shots.add_argument("--behind", type=Path)
    shots.add_argument("--markers", type=Path)
    shots.add_argument("--art", type=Path)
    args = parser.parse_args()
    if args.command == "draw":
        draw(args)
        return
    fonts = Fonts(args.pictures)
    args.index.write_text("".join(
        f"width {n} {code} {round(fonts.advance(n, code))}\n" for n, font in enumerate(fonts.glyphs) for code in font
    ) + "".join(f"width {n} 32 6\n" for n in range(len(fonts.glyphs)) if 32 not in fonts.glyphs[n]))


main()
