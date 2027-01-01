"""Deadlocked's pictures that no level holds: the menus' and maps', the multiplayer loading screens',
the HUD's icons and the fonts, as PNGs with a list of them (pictures.json).

`python3 extractor/extract.py pictures DISC.iso OUT` writes them. Where each comes from is in
docs/engine/formats/LATER_GAMES.md, section 2.13.
"""
from __future__ import annotations

import json
import struct
from pathlib import Path

from formats import FormatError, Texture, overlay_sections, png, unpack
from level import decoded, load_wad_level, unswizzle

FORMAT = 1
MAGIC = b"2FIP"
PSMT8, PSMT4, SWIZZLED = 0x13, 0x14, 0x80

# The table of contents' global header of the menus' pictures: its base sector, then (sector, sectors)
# pairs. A group is one table of the header's, by who reads it (LATER_GAMES.md has the functions).
MENU_BASE, MENU_END = 0xb444, 0xc3c8
MENU_GROUPS = (
    (0xb448, "online_menu"), (0xb8c8, "level_map"), (0xb968, "weapon_mods"), (0xb9e0, "challenges"),
    (0xb9e8, "planet"), (0xba58, "list"), (0xba60, "controls"), (0xba68, "split_screen"),
    (0xba78, "menu"), (0xbb10, "vendor"), (0xbc90, "destination"), (0xbd08, "tip"),
    (0xbdb0, "item"), (0xbe98, "picture_list"), (0xbf10, "save_slot"), (0xc080, "results"),
    (0xc098, "unlock"), (0xc168, "leaderboard"), (0xc170, "small_gallery"), (0xc1a8, "gallery"),
    (0xc2b8, "info"), (0xc2e8, "model_viewer"), (0xc320, "item_icons"), (0xc328, "mission_banner"),
    (0xc330, "online_map"), (0xc3a8, "destination_online"))
# The boot header's one picture.
BOOT_BASE, BOOT_PICTURE = 0x64c, 0x650
# The multiplayer loading screens: 32-bit pictures of the online header, one a map, for the levels 40
# and more above these (func_0054B378).
SCREEN_BASE, SCREENS, SCREEN_MAPS = 0xc3cc, 0xc3d8, (1, 2, 4, 5, 6, 7, 8, 10, 11, 13, 14)

# The three fonts, by the boot program's addresses: the glyph table and the font (func_00454298).
FONTS = {"ntsc": ((0x173c00, 0x1743c0), (0x17c740, 0x17cf80), (0x3f0640, 0x3e5940)),
         "pal": ((0x173c80, 0x174480), (0x17c780, 0x17cfc0), (0x3f0680, 0x3e5980))}

# One column (64 bytes, 32 x 4 pixels) of the GS' 4-bit layout: the nibble each of a row's first eight
# pixels is, the next eight pixels' being two on and so forth; every other column's rows start four
# pixels in. And of its 16-bit layout, 16 x 2: the halfword each pixel is.
_NIBBLES = ((0, 8, 32, 40, 64, 72, 96, 104), (16, 24, 48, 56, 80, 88, 112, 120),
            (65, 73, 97, 105, 1, 9, 33, 41), (81, 89, 113, 121, 17, 25, 49, 57))
_HALVES = ((0, 2, 8, 10, 16, 18, 24, 26, 1, 3, 9, 11, 17, 19, 25, 27),
           (4, 6, 12, 14, 20, 22, 28, 30, 5, 7, 13, 15, 21, 23, 29, 31))
_HALF_AT = {n: (x, y) for y, row in enumerate(_HALVES) for x, n in enumerate(row)}


def unswizzle4(pixels: bytes, width: int, height: int) -> bytes:
    """Deadlocked's 4-bit pictures, a byte per pixel in row order. They are stored as the 16-bit
    picture of half the width and height that the game uploads them as (func_00449120, format 2).
    The two formats' blocks are in the same order, so only a block's own pixels change places."""
    block = []
    for y in range(16):
        for x in range(32):
            column = y // 4
            nibble = _NIBBLES[y % 4][(x + 4 * (column % 2)) % 8] + 2 * (x // 8)
            across, down = _HALF_AT[nibble // 4]
            block.append((across, column * 2 + down, nibble % 4))
    stride = width // 2
    out = bytearray(width * height)
    for i in range(width * height):
        y, x = divmod(i, width)
        across, down, nibble = block[y % 16 * 32 + x % 32]
        at = ((y // 16 * 8 + down) * stride + x // 32 * 16 + across) * 4 + nibble
        if at // 2 < len(pixels):
            out[i] = pixels[at // 2] >> 4 if at % 2 else pixels[at // 2] & 15
    return bytes(out)


def indexed(width: int, height: int, kind: int, palette: bytes, pixels: bytes) -> Texture:
    """A picture of KIND (the GS format, SWIZZLED or not) as an 8-bit texture."""
    if kind & 0x7f == PSMT8:
        pixels = pixels[:width * height]
        return Texture(width, height, unswizzle(pixels, width) if kind & SWIZZLED else pixels, palette[:1024])
    if kind & 0x7f != PSMT4:
        raise FormatError(f"picture format {kind:#x}")
    pixels = pixels[:width * height // 2]
    if kind & SWIZZLED:
        pixels = unswizzle4(pixels, width, height)
    else:
        pixels = bytes(n for b in pixels for n in (b & 15, b >> 4))
    # The 16 colours where Texture reads indices 0 to 15 (its palettes have bits 3 and 4 swapped).
    return Texture(width, height, pixels, palette[:32] + bytes(32) + palette[32:64] + bytes(1024 - 96))


def pif(data: bytes) -> Texture:
    """A picture file (func_00464778): "2FIP", its size, width, height, GS format, the palette at
    +0x20 (256 colours or 16) and the pixels after it."""
    if data[:4] != MAGIC:
        raise FormatError("not a PIF picture")
    width, height, kind = unpack("<3i", data, 8)
    start = 0x20 + (0x40 if kind & 0x7f == PSMT4 else 0x400)
    return indexed(width, height, kind, data[0x20:start], data[start:])


class Writer:
    def __init__(self, out: Path):
        self.out = out
        self.entries: list[dict] = []

    def add(self, name: str, image: bytes, width: int, height: int, **fields) -> None:
        path = self.out / f"{name}.png"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(image)
        self.entries.append({"file": f"{name}.png", "width": width, "height": height, **fields})

    def texture(self, name: str, t: Texture, **fields) -> None:
        self.add(name, t.png(), t.width, t.height, **fields)


def menu_pictures(source, writer: Writer) -> None:
    ends = [start for start, _ in MENU_GROUPS[1:]] + [MENU_END]
    for (start, group), end in zip(MENU_GROUPS, ends):
        for number, at in enumerate(range(start, end, 8)):
            if unpack("<i", source.toc, at + 4)[0] <= 0:
                continue
            data = source.global_file(MENU_BASE, at)
            if data[:3] == b"WAD":
                data = decoded(data)
            if data[:4] == MAGIC:  # one is a sound file
                writer.texture(f"menu/{group}_{number:02}", pif(data), group=group, number=number, toc=at)
    writer.texture("menu/boot", pif(source.global_file(BOOT_BASE, BOOT_PICTURE)), group="boot", toc=BOOT_PICTURE)


def loading_screens(source, writer: Writer) -> None:
    """s32 width and height, 8 bytes, then RGBA pixels in rows (alpha 0x7F throughout: opaque)."""
    for number, level in enumerate(SCREEN_MAPS):
        data = source.global_file(SCREEN_BASE, SCREENS + 8 * number)
        width, height = unpack("<2i", data)
        if not (0 < width <= 1024 and 0 < height <= 1024) or 0x10 + 4 * width * height > len(data):
            raise FormatError(f"loading screen {number}: {width} x {height}")
        rgb = bytearray(3 * width * height)
        for channel in range(3):
            rgb[channel::3] = data[0x10 + channel:0x10 + 4 * width * height:4]
        writer.add(f"loading/map_{level:02}", png(width, height, 2, bytes(rgb)), width, height,
                   group="loading", map=level, toc=SCREENS + 8 * number)


def hud_icons(header: bytes, banks: list[bytes]):
    """(id, picture) for the HUD's icons (func_0045E860, func_0045EC28). The header: s16 pairs and ids,
    then s32 where the ids (+0x04), the pairs, the palettes and the pictures are, and per bank the end
    of its palettes (+0x14) and of its pictures (+0x34). An id is (number, pair), a pair (palette,
    picture), a palette (offset in its bank, 0), a picture (offset, s16, u8 log2 width and height)."""
    count = unpack("<2h", header)[1]
    ids, pairs, palettes, images = unpack("<4i", header, 4)
    ends = unpack("<8i", header, 0x14), unpack("<8i", header, 0x34)

    def stored(which: int, number: int, size: int, offset: int) -> bytes:
        bank = next(i for i, end in enumerate(ends[which]) if number < end)
        data = banks[bank][offset & 0x7fffffff:]
        if len(data) < size:
            raise FormatError(f"HUD bank {bank} ends inside an icon")
        return data[:size]

    for i in range(count):
        number, pair = unpack("<2I", header, ids + 8 * i)
        if number == 0xffff:
            break
        palette, image = unpack("<2H", header, pairs + 4 * pair)
        offset, _, w, h = unpack("<IH2B", header, images + 8 * image)
        colours = stored(0, palette, 1024, unpack("<I", header, palettes + 8 * palette)[0])
        yield number, Texture(1 << w, 1 << h, stored(1, image, 1 << (w + h), offset), colours)


def hud_pictures(source, writer: Writer) -> None:
    """The HUD's icons are one set, the same in every level."""
    level = load_wad_level(source, source.levels()[0])
    banks = [decoded(b) if b[:3] == b"WAD" else b for b in (level.stored[f"hud_bank_{i}"] for i in range(5))]
    for number, t in hud_icons(level.stored["hud_header"], banks):
        writer.texture(f"hud/{number}", t, group="hud", id=number)


class Program:
    """The boot program's memory: the executable is a loader with the program packed in it."""

    def __init__(self, executable: bytes):
        at = executable.find(b"WAD", 0x1000)
        if at < 0:
            raise FormatError("no packed program in the executable")
        self.data = decoded(executable[at:])
        self.sections = overlay_sections(self.data)["sections"]

    def at(self, address: int, size: int) -> bytes:
        for s in self.sections:
            if s["address"] <= address < s["address"] + s["bytes"]:
                start = s["offset"] + address - s["address"]
                return self.data[start:min(start + size, s["offset"] + s["bytes"])]
        raise FormatError(f"{address:#x} is not in the program")


def signed(value: int) -> int:
    return value - 256 if value >= 128 else value


def glyph_table(data: bytes) -> dict[int, dict]:
    """A font's glyphs as the string drawer reads them (func_004553D8), by character: s32 count, two
    words each, then the kerning lists. What the words hold in quarters of a pixel is in pixels here."""
    count, = unpack("<i", data)
    kerning = 4 + 8 * count
    result = {}
    for i in range(count):
        first, second = unpack("<2I", data, 4 + 8 * i)
        width, height = second >> 23 & 0x3f, second >> 17 & 0x3f
        if not width:
            continue
        glyph = {"page": first & 0xf, "x": first >> 16 & 0x1ff, "y": second & 0x1ff, "width": width, "height": height,
                 "left": ((first >> 25) + 2 & 0xfc) / 4, "right": ((second >> 29) + 2 & 0xfc) / 4,
                 "top": signed(second >> 9 & 0xff) / 4}
        at = kerning + (first >> 2 & 0x3ffc)
        pairs = {}
        # A list of one is an empty one (func_00453FA8).
        while first & 0xfff0 and at + 4 <= len(data):
            follower, adjust, last = unpack("<hbB", data, at)
            if last and not pairs:
                break
            pairs.setdefault(str(follower), adjust / 4)
            at += 4
            if last:
                break
        if pairs:
            glyph["kerning"] = pairs
        result[i] = glyph
    return result


def font_pages(data: bytes, wanted: set[int]):
    """(page, picture) of a font: u8 palettes and pictures, a (picture, palette) byte pair a page at
    +0x10, the palettes' GS formats at +0x30, the pictures' at +0x40, s16 log2 sizes at +0x50, then
    the offsets of the palettes (+0x90) and pictures (+0xD0). The pixels are swizzled."""
    for page in sorted(wanted):
        image, palette = data[0x10 + 2 * page], data[0x11 + 2 * page]
        w, h = unpack("<2h", data, 0x50 + 4 * image)
        colours, = unpack("<i", data, 0x90 + 4 * palette)
        pixels, = unpack("<i", data, 0xd0 + 4 * image)
        kind = data[0x40 + image]
        size = 1 << (w + h - (kind == PSMT4))
        # The first picture's last rows run into the second's: no glyph is there.
        stored = data[pixels:pixels + size]
        yield page, indexed(1 << w, 1 << h, kind | SWIZZLED, data[colours:colours + 1024],
                            stored + bytes(size - len(stored)))


def fonts(source, writer: Writer) -> list[dict]:
    program = Program(source.executable())
    result = []
    for number, (table, font) in enumerate(FONTS[source.version.key]):
        glyphs = glyph_table(program.at(table, 0x1000))
        pages = {}
        for page, t in font_pages(program.at(font, 0x10000), {g["page"] for g in glyphs.values()}):
            writer.texture(f"font/font_{number}_page_{page:02}", t, group="font", font=number, page=page)
            pages[page] = f"font/font_{number}_page_{page:02}.png"
        result.append({"font": number, "pages": pages, "glyphs": glyphs})
    return result


def export(source, out: Path) -> dict:
    """Every picture into OUT; what went out, by group."""
    writer = Writer(out)
    menu_pictures(source, writer)
    loading_screens(source, writer)
    hud_pictures(source, writer)
    listing = {"format": FORMAT, "game": source.version.game, "version": source.version.key,
               "fonts": fonts(source, writer), "pictures": writer.entries}
    (out / "pictures.json").write_text(json.dumps(listing, indent=1) + "\n", encoding="utf-8", newline="\n")
    counts: dict[str, int] = {}
    for entry in writer.entries:
        counts[entry["group"]] = counts.get(entry["group"], 0) + 1
    return counts
