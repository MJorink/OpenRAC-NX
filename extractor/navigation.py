"""Deadlocked's navigation graph: the level data's `global_nav_data`, by which the bots find their way
in the levels played offline. An online level has none. docs/engine/formats/LATER_GAMES.md, 2.14.

read(level) checks every reference of it; the port's export writes navigation.json.
"""
from __future__ import annotations

import struct

from formats import FormatError, unpack
from level import decoded

HEADER_WORDS = 19
VERSIONS = (1, 2)
# The header's words that hold a section's offset (nav_graph_load, func_0048C5C0). Word 16 is a list
# of nothing in every level, which the game does not load.
GROUPS, NODES, LINKS, GATES, GROUP_ROUTES, NODE_ROUTES, GROUP_PAIRS, NODE_PAIRS = range(4, 12)
CUBOIDS, SPHERES, CYLINDERS, PATHS = range(12, 16)
EXITS, AREAS = 17, 18

KINDS = {1: "cuboid", 2: "sphere", 3: "cylinder", 4: "path", 5: "path_points"}
SHAPE_LISTS = {1: CUBOIDS, 2: SPHERES, 3: CYLINDERS, 4: PATHS, 5: PATHS}
# Where the gameplay file has the shapes (func_L00_005D41D8): 128 bytes a volume, its matrix first.
VOLUMES = {1: 0x4c, 2: 0x50, 3: 0x54}
PATH_SECTION = 0x5c
NEAR = 0.01             # how far a node may be from its shape on an axis (func_0048C5C0)
PATH_GATE = 0x100       # a gate of this kind is a way along a path (func_0048EB48)


def section(data: bytes, offset: int, layout: str) -> list[tuple]:
    count, = unpack("<i", data, offset)
    size = struct.calcsize("<" + layout)
    if count < 0 or offset + 4 + count * size > len(data):
        raise FormatError("navigation: a section runs out of the file")
    return [unpack("<" + layout, data, offset + 4 + i * size) for i in range(count)]


def volumes(gameplay: bytes, kind: int) -> list[list[float]]:
    at, = unpack("<I", gameplay, VOLUMES[kind])
    count, = unpack("<i", gameplay, at)
    return [list(unpack("<16f", gameplay, at + 0x10 + 128 * i)) for i in range(count)]


def paths(gameplay: bytes) -> list[list[list[float]]]:
    at, = unpack("<I", gameplay, PATH_SECTION)
    count, data = unpack("<2i", gameplay, at)
    result = []
    for i in range(count):
        start = at + data + unpack("<i", gameplay, at + 0x10 + 4 * i)[0]
        points, = unpack("<i", gameplay, start)
        result.append([list(unpack("<3f", gameplay, start + 0x10 + 16 * k)) for k in range(points)])
    return result


def middle(points: list[list[float]]) -> list[float]:
    return [sum(p[axis] for p in points) / len(points) for axis in range(3)]


def within(values, limit: int, what: str) -> None:
    if any(not 0 <= v < limit for v in values):
        raise FormatError(f"navigation: a {what} number is out of range")


def ranges(pairs: list[tuple], limit: int, what: str) -> list[list[int]]:
    """(first, count) pairs into a table of LIMIT entries."""
    if any(count < 0 or count and first + count > limit for first, count in pairs):
        raise FormatError(f"navigation: a run of {what} is out of range")
    return [list(p) for p in pairs]


def read(level) -> dict | None:
    """The graph as plain lists, or None for a level without one."""
    stored = level.stored.get("global_nav_data")
    if not stored:
        return None
    data = decoded(stored) if stored[:3] == b"WAD" else stored
    words = unpack(f"<{HEADER_WORDS}i", data)
    version = words[0]
    if version not in VERSIONS:
        raise FormatError(f"navigation: version {version}")
    table = lambda number, layout: section(data, words[number], layout)  # noqa: E731

    groups = table(GROUPS, "6H" if version >= 2 else "4H")
    nodes = table(NODES, "HHHhHHi4f")
    links = table(LINKS, "4H")
    gates = table(GATES, "H2B2H")
    group_routes = table(GROUP_ROUTES, "6H")
    node_routes = table(NODE_ROUTES, "4H")
    group_pairs = table(GROUP_PAIRS, "Hh")
    node_pairs = table(NODE_PAIRS, "Hh")
    lists = {number: [v for v, in table(number, "i")] for number in (CUBOIDS, SPHERES, CYLINDERS, PATHS)}
    exits = table(EXITS, "2H") if version >= 2 else []
    areas = [a[:4] for a in table(AREAS, "6H")] if version >= 2 else [(0, len(groups), 0, 0)]

    # Every number of a table's stays inside the table it is of.
    n = len(nodes)
    if len(group_pairs) != len(groups) ** 2 or len(node_pairs) != sum(g[1] ** 2 for g in groups):
        raise FormatError("navigation: the pair tables do not fit the groups")
    within([x for link in links for x in link[:1]] + [r[0] for r in node_routes]
           + [x for r in group_routes for x in r[:3]] + [x for e in exits for x in e], n, "node")
    within([link[1] for link in links] + [r[1] for r in node_routes] + [r[3] for r in group_routes], len(gates), "gate")
    within([node[4] for node in nodes], len(groups), "group")
    within([g[4] for g in groups] if version >= 2 else [], len(areas), "area")
    ranges([node[2:4] for node in nodes], len(links), "links")
    ranges([g[:2] for g in groups], n, "nodes")
    ranges([a[:2] for a in areas], len(groups), "groups")
    ranges([a[2:4] for a in areas], len(exits), "exits")

    shapes = {kind: volumes(level.gameplay, kind) for kind in VOLUMES}
    lines = paths(level.gameplay)
    within([g[3] for g in gates if g[0] == PATH_GATE], len(lines), "path")
    placed = []
    for number, (kind, flags, first, count, group, mask, target, x, y, z, _) in enumerate(nodes):
        if kind not in KINDS:
            raise FormatError(f"navigation: node {number} is of kind {kind}")
        within([target], len(lists[SHAPE_LISTS[kind]]), "shape")
        shape = lists[SHAPE_LISTS[kind]][target]
        within([shape], len(lines if kind >= 4 else shapes[kind]), "shape")
        node = {"kind": KINDS[kind], "enabled": bool(flags & 1), "group": group, "mask": mask,
                "links": [first, count], "position": [x, y, z], "shape": shape}
        if kind >= 4:
            node["points"] = lines[shape]
            centre = middle(lines[shape])
        else:
            node["matrix"] = shapes[kind][shape]
            centre = shapes[kind][shape][12:15]
        if max(abs(a - b) for a, b in zip(centre, (x, y, z))) > NEAR:
            raise FormatError(f"navigation: node {number} is not where its shape is")
        placed.append(node)

    return {
        "version": version,
        "areas": [{"groups": list(a[:2]), "exits": list(a[2:4])} for a in areas],
        "exits": [list(e) for e in exits],
        "groups": [{"nodes": list(g[:2]), "pairs": g[2], "area": g[4] if version >= 2 else 0} for g in groups],
        "nodes": placed,
        "links": [list(link) for link in links],
        "gates": [{"kind": g[0], "open": bool(g[1] & 1), **({"path": g[3]} if g[0] == PATH_GATE else {})}
                  for g in gates],
        "group_pairs": ranges(group_pairs, len(group_routes), "group routes"),
        "group_routes": [list(r) for r in group_routes],
        "node_pairs": ranges(node_pairs, len(node_routes), "node routes"),
        "node_routes": [list(r) for r in node_routes],
    }
