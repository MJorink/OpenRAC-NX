"""Deadlocked's missions (missions.py) on made-up files."""

import struct
import unittest

from level import SCENE_TEXTURES
import games
import missions
from test_moby_class import BoundTextureTests, fixture


def classes_file(*classes) -> bytes:
    """(class, has pictures, bytes after its blob, first texel) each."""
    blob = bytes(fixture(texture=0, compact=True))
    entries, body, head = b"", b"", 16 + 16 * len(classes)
    for class_id, pictures, extra, texel in classes:
        at = head + len(body)
        body += blob + extra
        entries += struct.pack("<4i", class_id, at, head + len(body) if pictures else 0, 0 if pictures else 1)
        if pictures:
            pixels = bytes([texel]) + bytes(range(1, 16))
            body += (struct.pack("<2i", 1, 8) + b"2FIP" + bytes(4) + struct.pack("<3i", 4, 4, 0x13) + bytes(0x0c)
                     + bytes(1024) + pixels)
    return struct.pack("<4i", len(classes), 0, 0, 0) + entries + body


def record(class_id: int, pvar: int) -> bytes:
    layout = games.DL_MOBY
    values = dict.fromkeys(layout.fields, 0)
    values.update(layout.usual, size=layout.size, class_id=class_id, scale=1.0, pvar_index=pvar)
    return struct.pack(layout.layout, *(float(v) if c == "f" else int(v) for v, c in zip(
        (values[f] for f in layout.fields), "iiiiifiiiiffffffiifiiiiiiiii")))


def instances_file(mobys, groups, shared, shared_links, links, pvars, own_links) -> bytes:
    lists, offsets = b"", []
    for members in groups:
        offsets.append(-1 if members is None else len(lists))
        for i, member in enumerate(members or ()):
            lists += struct.pack("<H", member | (0x8000 if i == len(members) - 1 else 0))
    ends = struct.pack("<2i", -1, -1)
    table = b"".join(struct.pack("<2i", sum(map(len, pvars[:i])), len(p)) for i, p in enumerate(pvars))
    blocks = [struct.pack("<i", 0),
              struct.pack("<4i", len(mobys), 0, 0, 0) + b"".join(mobys),
              struct.pack(f"<4i{len(offsets)}i", len(offsets), len(lists), 0, 0, *offsets) + lists,
              struct.pack("<4i", len(shared), len(shared_links), 0, 0) + shared
              + b"".join(struct.pack("<Hhi", *link) for link in shared_links),
              b"".join(struct.pack("<2i", *link) for link in links) + ends, table, b"".join(pvars),
              b"".join(struct.pack("<2i", *link) for link in own_links) + ends]
    at, header = 0x20, []
    for block in blocks:
        header.append(at)
        at += len(block)
    return struct.pack("<8i", *header) + b"".join(blocks)


class MissionTests(unittest.TestCase):
    def level(self):
        level = BoundTextureTests.Level("rac4", [BoundTextureTests.entry(500, 0)])
        # The level's own moby table, with three mobys.
        level.gameplay = bytes(0x30) + struct.pack("<4i", 0x40, 0, 0, 0) + struct.pack("<i", 3)
        return level

    def test_mission_classes_join_the_level(self):
        level = self.level()
        missions.read(level, [
            (0, b"", classes_file((8199, True, b"", 0), (500, True, b"", 0), (9399, False, b"", 0))),
            (3, b"", classes_file((8199, True, b"", 0), (9399, False, bytes(16), 0), (8200, True, b"", 7))),
            (4, b"", classes_file((9399, False, bytes(16), 0), (8199, True, b"", 7)))])
        # 500 is the level's own; 9399 is another model in missions 3 and 4, 8199 wears another picture in 4.
        self.assertEqual(sorted(level.scene_classes), [8199, 8200, 9399, 4009399, 5008199])
        self.assertEqual([m.classes for m in level.missions],
                         [{8199: 8199, 9399: 9399}, {8199: 8199, 9399: 4009399, 8200: 8200},
                          {9399: 4009399, 8199: 5008199}])
        self.assertEqual(level.scene_classes[8199][1][:2], [SCENE_TEXTURES, 255])
        self.assertEqual(level.scene_classes[8200][1][0], SCENE_TEXTURES + 1)
        self.assertEqual(level.scene_classes[5008199][1][0], SCENE_TEXTURES + 1)  # The same picture once.
        self.assertEqual(level.scene_classes[9399][1], [255] * 16)
        self.assertEqual(level.textures[("moby", SCENE_TEXTURES)].pixels, bytes(range(16)))
        self.assertEqual(level.problems, [])

    def test_mission_instances(self):
        level = self.level()
        data = instances_file([record(8199, 1), record(500, -1)], [None, [3, 4], [0]], b"shared!!", [(1, 4, 6)],
                              [(0, 8)], [b"0123456789ab", b"abcdefgh"], [(1, 0), (0, 4)])
        missions.read(level, [(2, data, b"")])
        mission, = level.missions
        self.assertEqual((mission.number, mission.first_instance, level.problems), (2, 3, []))
        self.assertEqual([(m["class_id"], m["fields"]["pvar_index"]) for m in mission.mobys], [(8199, 1), (500, -1)])
        self.assertEqual(mission.groups, [None, [3, 4], [0]])
        self.assertEqual(mission.pvars, [b"0123456789ab", b"abcdefgh"])
        self.assertEqual((mission.instance_links, mission.own_links), ([(0, 8)], [(1, 0), (0, 4)]))
        self.assertEqual((mission.shared, mission.shared_links), (b"shared!!", [(1, 4, 6)]))

    def test_a_file_of_another_kind_is_listed(self):
        level = self.level()
        missions.read(level, [(44, struct.pack("<8i", 0x90, *range(7)), b"")])
        self.assertEqual(level.missions, [])
        self.assertEqual(level.problems, ["mission 44: instances not read (header of 0x90 bytes, not 0x20)"])


if __name__ == "__main__":
    unittest.main()
