"""What Deadlocked loads beside a level (deadlocked.py), on made-up files."""

import struct
import unittest
from unittest import mock

import deadlocked
import moby_class
import palettes_left_out
from formats import Texture
from level import HERO_TEXTURES, Level, hero_look_texture
from moby_class import HERO_LOOK_CLASSES, moby_classes
from test_moby_class import BoundTextureTests, fixture


def pictures(*texels) -> bytes:
    offsets, body = [], b""
    for texel in texels:
        offsets.append(4 + 4 * len(texels) + len(body))
        body += b"2FIP" + bytes(4) + struct.pack("<3i", 4, 4, 0x13) + bytes(0x0c) + bytes(1024) + bytes([texel] * 16)
    return struct.pack(f"<{1 + len(texels)}i", len(texels), *offsets) + body


class Source:
    def hero_classes(self):
        return [(bytes(fixture(texture=0, compact=True)), pictures(i, i)) for i in range(2)]

    def ready_made_pictures(self):
        return [[pictures(10 * n + i, 50 + 10 * n + i) for i in range(5)] for n in range(1, 4)]

    def online_skins(self):
        return [(9600, bytes(fixture(texture=0, compact=True)), pictures(7))]


def level(number: int) -> Level:
    return Level(number, b"", {}, b"", b"", b"", {}, game="rac4")


class DeadlockedTests(unittest.TestCase):
    def test_a_campaign_level_has_the_hero_and_its_own_sets(self):
        found = level(26)  # Level 6 for split screen: choice 1 of sets 2 and 3.
        deadlocked.read(found, Source())
        self.assertEqual((len(found.hero_packs), found.skins, found.problems), (2, {}, []))
        self.assertEqual(found.textures[("moby", hero_look_texture(1, 1))].pixels[0], 1)
        self.assertEqual(found.ready_made[1][:3], [1300, 1301, 255])
        self.assertEqual([len(found.paints), found.paints[4]], [5, [1316, 1317]])
        self.assertEqual([found.textures[("moby", found.ready_made[n][0])].pixels[0] for n in (1, 2, 3)], [10, 21, 31])
        self.assertNotIn(("moby", deadlocked.ready_made_texture(2, 0, 0)), found.textures)

    def test_an_online_level_has_the_skins(self):
        found = level(41)
        deadlocked.read(found, Source())
        self.assertEqual((list(found.skins), found.hero_packs, found.ready_made), ([9600], [], {}))

    def test_the_classes_that_wear_them(self):
        found = BoundTextureTests.Level("rac4", [BoundTextureTests.entry(9867, 2), BoundTextureTests.entry(9207, 0)])
        texture = Texture(4, 4, bytes(16), bytes(1024))
        found.ready_made = {2: [1400, 1401] + [255] * 14}
        found.hero_packs = [bytes(fixture(texture=0, compact=True))] * 2
        found.textures = {("moby", n): texture for n in (1400, HERO_TEXTURES, hero_look_texture(1, 0))}
        classes = moby_classes(found)
        self.assertEqual(set(classes[9867].mesh.faces), {("moby", 1400)})
        self.assertEqual(set(classes[9207].mesh.faces), {("moby", HERO_TEXTURES)})
        self.assertEqual(set(classes[HERO_LOOK_CLASSES + 1].mesh.faces), {("moby", hero_look_texture(1, 0))})

    def test_a_suit_has_its_other_colour(self):
        found = BoundTextureTests.Level("rac4", [BoundTextureTests.entry(9207, 0)])
        found.hero_packs = [bytes(fixture(texture=0, compact=True))] * 2
        own = Texture(4, 4, bytes(16), bytes(1024))
        found.textures = {("moby", n): own for n in (HERO_TEXTURES, hero_look_texture(1, 0))}
        other = {1: {7: own}}
        with mock.patch.object(moby_class, "class_palettes", return_value=other):
            classes = moby_classes(found)
        self.assertEqual([classes[n].palettes for n in (9207, HERO_LOOK_CLASSES + 1)], [other, other])

    def test_a_palette_left_out_is_named(self):
        disc = {9207: {1}, 8199: {1, 2, 3}, 9400: {1}}
        self.assertEqual(palettes_left_out.left_out(disc, {9207: {1}, 8199: {2}}), {8199: [1, 3], 9400: [1]})
        self.assertEqual(palettes_left_out.left_out(disc, disc), {})


if __name__ == "__main__":
    unittest.main()
