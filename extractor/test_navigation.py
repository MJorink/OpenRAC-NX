"""Deadlocked's navigation graph, on a made-up one of two nodes."""
from __future__ import annotations

import struct
import unittest
from types import SimpleNamespace

import navigation
from formats import FormatError


def gameplay(places) -> bytes:
    header = bytearray(0x90)
    struct.pack_into("<3I", header, 0x4c, 0x90, 0x90 + 0x10 + 128 * len(places), 0x90 + 0x10 + 128 * len(places))
    body = struct.pack("<4i", len(places), 0, 0, 0)
    for x, y, z in places:
        body += struct.pack("<16f", 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1) + bytes(64)
    body += bytes(16)
    struct.pack_into("<I", header, 0x5c, 0x90 + len(body))
    return bytes(header) + body + struct.pack("<4i", 0, 0x10, 0, 0)


def graph(version=2, link=1, x=5.0) -> bytes:
    def table(layout, *records):
        return struct.pack("<i", len(records)) + b"".join(struct.pack("<" + layout, *r) for r in records)

    sections = {
        4: table("6H", (0, 2, 0, 0, 0, 0)) if version == 2 else table("4H", (0, 2, 0, 0)),
        5: table("HHHhHHi4f", (1, 1, 0, 1, 0, 0x8000, 0, 1, 2, 3, 1), (1, 1, 1, 1, 0, 0x8000, 1, x, 2, 3, 1)),
        6: table("4H", (link, 0, 40, 0x8000), (0, 0, 40, 0x8000)),
        7: table("H2B2H", (0x8000, 1, 0, 0, 0)), 8: table("6H"),
        9: table("4H", (1, 0, 40, 0x8000), (0, 0, 40, 0x8000)), 10: table("Hh", (0, 0)),
        11: table("Hh", (0, 0), (0, 1), (1, 1), (0, 0)), 12: table("i", (0,), (1,)),
        13: table("i"), 14: table("i"), 15: table("i"), 16: table("i"),
        17: table("2H"), 18: table("6H", (0, 1, 0, 0, 0, 0))}
    words, body = [version, 0, 0, 0], b""
    for data in sections.values():
        words.append(76 + len(body))
        body += data
    return struct.pack("<19i", *words) + body


class NavigationTests(unittest.TestCase):
    PLACES = [(1.0, 2.0, 3.0), (5.0, 2.0, 3.0)]

    def read(self, data):
        return navigation.read(SimpleNamespace(stored={"global_nav_data": data}, gameplay=gameplay(self.PLACES)))

    def test_a_node_has_its_shape(self):
        found = self.read(graph())
        self.assertEqual([n["kind"] for n in found["nodes"]], ["cuboid", "cuboid"])
        self.assertEqual(found["nodes"][1]["matrix"][12:15], [5.0, 2.0, 3.0])
        self.assertEqual((found["links"][0], found["node_pairs"][1]), ([1, 0, 40, 0x8000], [0, 1]))

    def test_version_1_is_one_area(self):
        found = self.read(graph(version=1))
        self.assertEqual((found["areas"], found["groups"][0]["area"]), ([{"groups": [0, 1], "exits": [0, 0]}], 0))

    def test_faults_are_refused(self):
        for data in (graph(link=2), graph(x=5.5)):
            with self.assertRaises(FormatError):
                self.read(data)

    def test_an_online_level_has_none(self):
        self.assertIsNone(navigation.read(SimpleNamespace(stored={}, gameplay=b"")))


if __name__ == "__main__":
    unittest.main()
