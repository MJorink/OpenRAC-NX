"""What Deadlocked loads beside a level: the hero's classes, the pictures some classes wear, and the
online skins (LATER_GAMES.md, section 2.12).

A campaign level's class table has these with nothing to draw or with empty texture slots, as the
game fills them on every load (func_004F3DA8, func_L00_005CFDA0):

- the hero, class HERO_CLASS: the level's blob has his animations only. One of 17 classes with
  pictures of its own takes its place (func_00461990), the one he wears;
- a class whose table entry's word +8 is 1, 2 or 3 (a mission's class: its last word) wears a set
  of ready-made pictures. Set 1 is the player's choice, sets 2 and 3 follow the level (set_of);
- online, each of the ten players has a class of the skin pack (func_L00_00707A98).
"""

from formats import unpack
from level import HERO_TEXTURES, Level, class_pictures, decoded, hero_look_texture

HERO_CLASS = 9207
SKIN_CLASS = 9500                 # The first online skin's class, in every online level.
ONLINE_LEVELS = 40                # From here up, and level 0: the online levels and their menu.
CAMPAIGN_COPIES = 20              # Level 21 is level 1 for split screen, and so on.
# Texture numbers, past the level's own and before the missions' (level.SCENE_TEXTURES).
READY_MADE_TEXTURES = 1300        # Set by set: 100 each, SET_SIZE a choice.
SET_SIZE = 4
SKIN_TEXTURES = 5000
# func_004F24A8 and func_004F2430: which pictures of sets 2 and 3 a level has, by its number.
LEVEL_SETS = {6: 1, 8: 1, 7: 2, 10: 2, 11: 3, 13: 3, 14: 4, 15: 4}


def set_of(level_id: int) -> int:
    return LEVEL_SETS.get(level_id - CAMPAIGN_COPIES if level_id > CAMPAIGN_COPIES else level_id, 0)


def ready_made_texture(number: int, choice: int, i: int) -> int:
    return READY_MADE_TEXTURES + (number - 1) * 100 + choice * SET_SIZE + i


def read(level: Level, source) -> None:
    """LEVEL's share of what WadDisc SOURCE has: Level.hero_packs, .ready_made, .paints and .skins,
    with the pictures among its textures."""
    if level.id == 0 or level.id >= ONLINE_LEVELS:
        place = SKIN_TEXTURES
        for class_id, blob, pictures in source.online_skins():
            keys = class_pictures(level, decoded(pictures), 0, place)
            place += len(keys)
            level.skins[class_id] = (decoded(blob), keys + [255] * (16 - len(keys)))
        return
    for number, (blob, pictures) in enumerate(source.hero_classes()):
        level.hero_packs.append(blob)
        place = hero_look_texture(number, 0) if number else HERO_TEXTURES
        if not class_pictures(level, pictures, 0, place):
            level.problems.append(f"hero pack {number}: pictures not read")
    for number, choices in enumerate(source.ready_made_pictures(), 1):
        mine = 0 if number == 1 else set_of(level.id)
        sets = [class_pictures(level, lump, 0, ready_made_texture(number, choice, 0))
                for choice, lump in enumerate(choices) if number == 1 or choice == mine]
        level.ready_made[number] = sets[0] + [255] * (16 - len(sets[0]))
        if number == 1:
            level.paints = sets


def hero_remap(number: int) -> list[int]:
    """The texture numbers of hero pack NUMBER's slots."""
    return [hero_look_texture(number, i) if number else HERO_TEXTURES + i for i in range(16)]


def ready_made(level: Level, entry: bytes) -> list[int] | None:
    """The texture slots of a class table entry that wears ready-made pictures, or None."""
    return level.ready_made.get(unpack("<i", entry, 8)[0])
