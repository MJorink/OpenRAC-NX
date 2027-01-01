"""Deadlocked's missions: what each one lays over its level (LATER_GAMES.md, section 2.11).

A campaign level's own files hold what is always there; the mission the game loads brings moby
instances and moby classes with it. The level header lists up to 128 of them (wads.WadDisc.
mission_files gives each one's two files, as stored). read() decodes them all into the Level:

- level.missions: each mission's mobys, groups and pvars (Mission);
- level.scene_classes: the moby classes they bring, beside the level's own.

A class number can stand for one model in one mission and for another in the next (DreadZone
Station's 10, 8484 and 8486). The number itself is the model of the first mission that has it; every
other model of that number is a class of its own, MISSION_CLASSES * (mission + 1) + number, after
the first mission that has it so. A Mission says which it uses (Mission.classes).
"""

from dataclasses import dataclass, field

from formats import FormatError, unpack
import games
from level import SCENE_TEXTURES, Level, class_pictures, decoded
from moby_class import MISSION_CLASSES
from mobys import moby_records

# The instances file: its header's eight offsets, the first right after it.
INSTANCES_HEADER = 0x20
GROUP_LAST = 0x8000


def model_class(class_id: int, mission: int) -> int:
    """The class number MISSION's own model of CLASS_ID goes out under."""
    return MISSION_CLASSES * (mission + 1) + class_id


@dataclass
class Mission:
    """One mission. Its instances go on from the level's own: instance number N of a group or a
    pvar's instance link is the level's N-th moby, or from the level's count on the mission's."""
    number: int
    first_instance: int                              # The level's own moby count.
    # The class numbers it brings -> the class (in the export's class table) that is the model: a
    # number that is the level's own is not here, as the game keeps the level's.
    classes: dict[int, int] = field(default_factory=dict)
    mobys: list[dict] = field(default_factory=list)  # mobys.moby_instances' records.
    # By group number: its instances, or None. Where the level has the group too, the level's stays.
    groups: list[list[int] | None] = field(default_factory=list)
    pvars: list[bytes] = field(default_factory=list)  # A moby's pvar_index is its place here.
    # What the game writes into the pvars as it loads them, (pvar, offset in it) each: words that
    # hold an instance number and become that moby, words that hold an offset from the pvar's own
    # start, and words that are to point AT into the shared data.
    instance_links: list[tuple[int, int]] = field(default_factory=list)
    own_links: list[tuple[int, int]] = field(default_factory=list)
    shared: bytes = b""
    shared_links: list[tuple[int, int, int]] = field(default_factory=list)

    def json(self) -> dict:
        """What the mission's file holds beside its placements."""
        return {"mission": self.number, "first_instance": self.first_instance,
                "classes": {str(c): model for c, model in sorted(self.classes.items())},
                "groups": self.groups, "pvars": [p.hex() for p in self.pvars],
                "instance_links": self.instance_links, "own_links": self.own_links,
                "shared": self.shared.hex(), "shared_links": self.shared_links}


def read(level: Level, files: list[tuple[int, bytes, bytes]]) -> None:
    """Every mission of FILES ((mission, instances, classes), as stored; empty for none) into
    level.missions and level.scene_classes. What cannot be read goes into level.problems."""
    fmt = games.of(level)
    own, = unpack("<I", level.gameplay, fmt.mobys)
    first = unpack("<i", level.gameplay, own)[0] if own else 0
    classes = Classes(level)
    for number, instances, models in files:
        mission = Mission(number, first)
        try:
            if instances:
                read_instances(mission, decoded(instances), fmt)
        except FormatError as exc:
            level.problems.append(f"mission {number}: instances not read ({exc})")
            mission = Mission(number, first)
        try:
            if models:
                mission.classes = classes.add(number, decoded(models))
        except FormatError as exc:
            level.problems.append(f"mission {number}: classes not unpacked ({exc})")
        if mission.mobys or mission.classes:
            level.missions.append(mission)


def pairs(data: bytes, at: int) -> list[tuple[int, int]]:
    """(pvar, offset) pairs up to a negative pvar (func_L00_005D3318, func_L00_005D3380)."""
    result = []
    while (pair := unpack("<2i", data, at))[0] >= 0:
        result.append(pair)
        at += 8
    return result


def read_instances(mission: Mission, data: bytes, fmt: games.Format) -> None:
    """A mission's instances file, as func_L00_006965E0 reads it."""
    header = unpack("<8i", data)
    if header[0] != INSTANCES_HEADER:
        # Four on the NTSC-U disc (level 4's 44, 13's 24 and 44, 41's 0) are whole gameplay files,
        # left from before the missions had a file of their own.
        raise FormatError(f"header of {header[0]:#x} bytes, not {INSTANCES_HEADER:#x}")
    _, mobys, groups, shared, instance_links, table, pvars, own_links = header
    mission.mobys = moby_records(data, mobys, fmt)
    count = 1 + max((m["fields"]["pvar_index"] for m in mission.mobys), default=-1)
    for i in range(count):
        offset, size = unpack("<2i", data, table + 8 * i)
        if min(offset, size) < 0 or pvars + offset + size > len(data):
            raise FormatError(f"pvar {i} out of the file")
        mission.pvars.append(data[pvars + offset:pvars + offset + size])
    # func_L00_005D33D8: a count, the lists' size, then each group's offset in them.
    count, _size = unpack("<2i", data, groups)
    for offset in unpack(f"<{count}i", data, groups + 16):
        members, at = None, groups + 16 + 4 * count + offset
        while offset >= 0:
            word, = unpack("<H", data, at)
            members = [*(members or []), word & ~GROUP_LAST]
            at += 2
            if word & GROUP_LAST:
                break
        mission.groups.append(members)
    # func_L00_005D3540: the block's size, the count of pointers into it, the block, the pointers.
    size, count = unpack("<2i", data, shared)
    if size < 0 or shared + 16 + size > len(data):
        raise FormatError("shared data out of the file")
    mission.shared = data[shared + 16:shared + 16 + size]
    for i in range(count):
        mission.shared_links.append(unpack("<Hhi", data, shared + 16 + size + 8 * i))
    mission.instance_links, mission.own_links = pairs(data, instance_links), pairs(data, own_links)


class Classes:
    """The moby classes the missions bring, each model once (level.scene_classes).

    The game registers a mission's over the level's (func_L00_005D5CE0, func_004640A0). A classes
    file is a count in 16 bytes, then per class its number, the offset of its blob (0 for none),
    the offset of its pictures (0 for none) and, without pictures, which ready-made ones it wears (1
    to 3, deadlocked.py). The pictures' pixels are in row order, unlike the
    level's. As in the game a class the level has itself stays the level's."""

    def __init__(self, level: Level):
        self.level = level
        self.own = {unpack("<i", entry, 4)[0] for entry in level.table(0x18, 32)}
        self.models: dict[int, dict[tuple, int]] = {}  # class number -> what makes the model -> its class
        self.pictures: dict[bytes, list[int]] = {}
        self.place = SCENE_TEXTURES

    def add(self, mission: int, data: bytes) -> dict[int, int]:
        """The classes of MISSION's file: number -> the class that is its model."""
        count, = unpack("<i", data)
        entries = [unpack("<4i", data, 16 + 16 * i) for i in range(count)]
        bounds = sorted({len(data)} | {at for entry in entries for at in entry[1:3] if at})
        result = {}
        for class_id, start, pictures, ready_made in entries:
            if class_id in self.own or class_id in result or not start:
                continue
            if not 0 < start < len(data) or not 0 <= pictures < len(data):
                self.level.problems.append(f"mission {mission}: class {class_id} out of the file")
                continue
            blob, stored = (data[at:bounds[bounds.index(at) + 1]] if at else b"" for at in (start, pictures))
            models = self.models.setdefault(class_id, {})
            what = blob, stored, ready_made
            if what not in models:
                models[what] = model_class(class_id, mission) if models else class_id
                keys = (self.textures(class_id, data, pictures, stored) if pictures else
                        self.level.ready_made.get(ready_made, []))
                self.level.scene_classes[models[what]] = (blob, keys + [255] * (16 - len(keys)))
            result[class_id] = models[what]
        return result

    def textures(self, class_id: int, data: bytes, pictures: int, stored: bytes) -> list[int]:
        """The texture numbers of the pictures at PICTURES, whose bytes are STORED."""
        if stored not in self.pictures:
            keys = self.pictures[stored] = class_pictures(self.level, data, pictures, self.place)
            self.place += len(keys)
            if not keys:
                self.level.problems.append(f"mission class {class_id}: pictures not read")
        return self.pictures[stored]
