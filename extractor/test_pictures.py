"""Deadlocked's pictures, on made-up data."""
from __future__ import annotations

import struct
import unittest

import pictures
from formats import FormatError


class PictureTests(unittest.TestCase):
    def test_unswizzle4_moves_every_pixel_of_a_block_once(self):
        # A block is 32 x 16 pixels: 256 bytes. Each nibble goes to a place of its own.
        places = set()
        for i in range(512):
            stored = bytearray(256)
            stored[i // 2] = 15 << (4 * (i % 2))
            out = pictures.unswizzle4(bytes(stored), 32, 16)
            self.assertEqual(sum(out), 15)
            places.add(out.index(15))
        self.assertEqual(len(places), 512)

    def test_unswizzle4_keeps_the_blocks_in_order(self):
        # Two blocks side by side: 32 pictures of 16-bit pixels a row, 16 of them a block's.
        stored = (bytes([0x11]) * 32 + bytes([0x22]) * 32) * 8
        out = pictures.unswizzle4(stored, 64, 16)
        self.assertEqual(out, (bytes([1]) * 32 + bytes([2]) * 32) * 16)

    def test_pif_has_16_or_256_colours(self):
        palette = b"".join(bytes((i, 0, 0, 0x80)) for i in range(16))
        data = b"2FIP" + struct.pack("<7i", 0, 2, 2, pictures.PSMT4, 0, 0, 1) + palette + bytes((0x98, 0x10))
        t = pictures.pif(data)
        self.assertEqual([t.colours[i][0] for i in t.pixels], [8, 9, 0, 1])
        with self.assertRaises(FormatError):
            pictures.pif(b"WAD" + bytes(64))
        with self.assertRaises(FormatError):
            pictures.pif(data[:16] + struct.pack("<i", 0) + data[20:])

    def test_hud_icon_takes_its_palette_and_picture_by_the_pair(self):
        header = bytearray(0xb4) + struct.pack("<4I", 77, 0, 0xffff, 1) + struct.pack("<2H", 0, 0)
        header += struct.pack("<2I", 0x80000000, 0) + struct.pack("<IH2B", 0x80000400, 0, 1, 1)
        struct.pack_into("<2h4i", header, 0, 1, 2, 0xb4, 0xc4, 0xc8, 0xd0)
        struct.pack_into("<8i", header, 0x14, 0, *[1] * 7)  # both in bank 1
        struct.pack_into("<8i", header, 0x34, 0, *[1] * 7)
        (number, t), = pictures.hud_icons(bytes(header), [b"", bytes(1024) + b"\1\2\3\4", b"", b"", b""])
        self.assertEqual((number, t.width, t.height, t.pixels), (77, 2, 2, b"\1\2\3\4"))

    def test_glyph_words(self):
        first = 3 << 25 | 100 << 16 | 0x10 | 2       # left 3 quarters, x 100, second kerning list, page 2
        second = 1 << 29 | 9 << 23 | 11 << 17 | 0xfc << 9 | 40
        lists = struct.pack("<hbB", 0, 0, 1) + struct.pack("<hbB", 65, -8, 0) + struct.pack("<hbB", 66, 4, 1)
        glyphs = pictures.glyph_table(struct.pack("<i4I", 2, 0, 0, first, second) + lists)
        self.assertEqual(glyphs, {1: {"page": 2, "x": 100, "y": 40, "width": 9, "height": 11, "left": 1.0,
                                      "right": 0.0, "top": -1.0, "kerning": {"65": -2.0, "66": 1.0}}})


if __name__ == "__main__":
    unittest.main()
