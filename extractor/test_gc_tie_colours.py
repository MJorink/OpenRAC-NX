"""The light slots of tie classes: Going Commando's records and Deadlocked's."""
from __future__ import annotations

import struct
import unittest

import gc_tie_colours as colours

IDENTITY = [1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0]
DARK = [[0.0] * 4] * 4


def tie(records: bytes, count: int) -> bytes:
    header = bytearray(0x70)
    struct.pack_into("<IH", header, 0x34, 0x70, count)
    struct.pack_into("<f", header, 0x40, 2.0)
    # one packet of COUNT vertices, each a copy of its own slot
    remap = len(records)
    struct.pack_into("<H", header, 0x2A, remap)
    copies = b"".join(struct.pack("<HH", 4 * i, 4 * i) for i in range(count))
    chunk = struct.pack("<8H", len(copies), 0, 0, 0, 0, 0, (count + 3) // 4, 0) + copies
    chunk += bytes(-len(chunk) % 16)
    sizes = bytes([len(chunk) // 16]) + bytes(31)
    struct.pack_into("<I", header, 0, 0x70 + remap + 32 + len(chunk))
    header[0x0C] = 1
    return bytes(header) + records + sizes + chunk + bytes(10) + bytes([count]) + bytes(5)


def entry(count: int) -> bytes:
    return struct.pack("<I", 0x00646464) + bytes(2 * count)


class SlotTests(unittest.TestCase):
    def test_deadlocked_records_open_with_a_scale_and_flags(self):
        records = struct.pack("<fI8x", 0.5, 1) + b"".join(
            struct.pack("<3bBBBH", i, -i, 3, 0, 0, 128 // (i + 1), 100 + i) for i in range(4))
        data = tie(records, 4)
        self.assertEqual(colours.slot_normal_codes(data, 16), [100, 101, 102, 103])
        self.assertEqual(colours.slot_positions(data, 16)[3:6], [1, -1, 3])
        self.assertEqual(colours.position_scale(data, 16), 512.0)
        self.assertEqual(colours.slot_brightness(data, 16), [128, 64, 42, 32])
        # the brightness takes the colour down, and the alpha stays at 0x80 at least
        out = colours.vertex_colours(entry(4), data, IDENTITY, DARK, header=16)
        self.assertEqual([v & 0xFF for v in out], [100, 50, 32, 25])
        self.assertEqual({v >> 24 for v in out}, {0x80})

    def test_a_class_without_the_flag_keeps_its_colours(self):
        data = tie(struct.pack("<fI8x", 0.5, 0) + bytes(32), 4)
        self.assertEqual(colours.slot_brightness(data, 16), [])
        self.assertEqual({v & 0xFF for v in colours.vertex_colours(entry(4), data, IDENTITY, DARK, header=16)}, {100})

    def test_going_commandos_records_are_as_they_were(self):
        data = tie(b"".join(struct.pack("<3hH", 10 * i, 0, 0, i) for i in range(4)), 4)
        self.assertEqual(colours.slot_normal_codes(data), [0, 1, 2, 3])
        self.assertEqual(colours.slot_positions(data)[3], 10)
        self.assertEqual((colours.position_scale(data), colours.slot_brightness(data, 0)), (2.0, []))

    def test_a_short_entry_gives_the_rest_its_base_colour(self):
        data = tie(b"".join(struct.pack("<3hH", 0, 0, 0, i) for i in range(4)), 4)
        short = struct.pack("<I2H", 0x00302010, 1, 1 << 5)
        self.assertEqual(colours.decode_slots(short, 4),
                         [(24, 32, 48, 0x80), (16, 40, 48, 0x80), (16, 32, 48, 0x80), (16, 32, 48, 0x80)])
        self.assertEqual(len(colours.vertex_colours(short, data, IDENTITY, DARK)), 4)

    def test_entries_are_found_by_their_header_word(self):
        data = struct.pack("<II", 0, 8) + struct.pack("<hH2H", 7, 2, 1, 2) + struct.pack("<h", -1) + bytes(4)
        self.assertEqual(colours.colour_entries(data, 4), {7: struct.pack("<2H", 1, 2)})


if __name__ == "__main__":
    unittest.main()
