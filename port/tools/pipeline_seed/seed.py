#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""
Keeps the pipeline seed (polaris/backends/vulkan/pipelines/pipeline_seed.jsonl) and builds it in.

  seed.py merge SEED PROGRAMS MANIFEST...   add what runs drew with to the seed
  seed.py build SEED PROGRAMS OUT           write the seed as C, for this build's shaders
  seed.py check SEED PROGRAMS               fail when a program of the seed is gone from the build
  seed.py show SEED                         print the seed's key and program count

The effects and the 2D are drawn in ways that the games' data choose. `build` adds every such way
(ways_of), so no run has to meet it first.

The seed names its programs and their modes as the shader compiler does, so it outlives a change of
a shader. PROGRAMS is the build's own list of them with their identities
(generated/shader_package/programs.tsv); `merge` needs the list of the build that made the runs. A
run saves its manifest beside its pipeline cache (vulkan_pipelines_*.bin.manifest). Exits 1 when a
file is not what it should be.
"""
import argparse
import json
import re
import struct
import sys
from collections import Counter
from pathlib import Path

# The envelope (common/cache_file.cpp): magic, data length, FNV-1a 64 of the data.
MAGIC = b"ORVKPMAN"
ENVELOPE = struct.Struct("<8sQQ")
# The manifest's data (pipeline_cache_file.cpp): format, key size and count, then each entry as
# its program (64 bits), its age (32 bits) and its key's bytes.
FORMAT = 3
HEADER = struct.Struct("<III")
ENTRY = struct.Struct("<QI")
# The age of an older seed's key that the run made and never drew with (kSeedMadeAge).
SEED_MADE_AGE = 0xFFFFFFFF
FNV_OFFSET = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3

# PipelineKey (vk_pipeline_keys.h) after its program: named numbers, then the modes and the inputs.
STATE = ("topology", "polygon", "depth_mode")
FIXED = 13  # FixedState's numbers.
TARGET = ("blend", "src_rgb", "dst_rgb", "src_a", "dst_a", "equation", "colour_mask", "colour_format",
          "depth_format", "samples", "inputs", "viewports", "dynamic_fixed", "clamp_colour", "mode_count")
MODES = 47       # kModeConstants.
ATTRIBUTES = 16  # kAttributes, each of four numbers.
KEY = struct.Struct(f"<Q{len(STATE) + FIXED + len(TARGET)}I{MODES}i{ATTRIBUTES * 4}I")
CLAMP_COLOUR = 1 + len(STATE) + FIXED + TARGET.index("clamp_colour")
# What a key says of itself elsewhere in its record.
DERIVED = ("inputs", "dynamic_fixed", "clamp_colour", "mode_count")
# Whose programs an entry of the seed is of, in place of its age (kPlainRenderer, kEnhancedRenderer).
PLAIN, ENHANCED = 1, 2

# ---- The ways the games' data choose from ----

ZERO, ONE = 0, 1
TARGET_COLOUR, SOURCE_ALPHA, OVER_ALPHA = 4, 6, 7                                      # VkBlendFactor's.
TARGET_ALPHA, OVER_TARGET_ALPHA, CONSTANT_COLOUR, CONSTANT, OVER_CONSTANT = 8, 9, 10, 12, 13
ADD, TARGET_MINUS_SOURCE = 0, 2                                                        # VkBlendOp's.
# How the PS2's chip can mix a drawn colour over the picture ((A - B) C + Cd, GS ALPHA with D = 1), as
# translate_blend gives it: the two factors and the operation. A test compares the two (renderer_direct).
MIXES = [(source, target, ADD) for source, target in (
    (ZERO, ONE), (ONE, ONE), (ONE, OVER_ALPHA), (TARGET_ALPHA, OVER_TARGET_ALPHA), (CONSTANT, OVER_CONSTANT),
    (TARGET_ALPHA, ONE), (CONSTANT, ONE), (TARGET_COLOUR, ONE),
    (ZERO, OVER_ALPHA), (ZERO, OVER_TARGET_ALPHA), (ZERO, OVER_CONSTANT))]
MIXES += [(source, ONE, TARGET_MINUS_SOURCE) for source in (ONE, SOURCE_ALPHA, TARGET_ALPHA, CONSTANT)]
# The channels a draw writes: all, the colour, the alpha, none.
ALL, COLOUR, ALPHA = 15, 7, 8
# Tested against the depth as near or nearer, or not at all; and whether it is written (FixedState).
TESTED, TESTED_WRITTEN, UNTESTED, WRITTEN = (
    [0, 1, test, write, compare] + [0] * 8 for test, write, compare in ((1, 0, 6), (1, 1, 6), (0, 0, 0), (1, 1, 7)))
FRAME = {"topology": 3, "colour_format": 37, "depth_format": 130, "viewports": 1}
# A Vertex of the effects by location (effects.cpp): format, stride, per instance.
EFFECT = {0: [106, 28, 0], 1: [103, 28, 0], 2: [37, 28, 0], 4: [9, 28, 0], 5: [103, 28, 0], 6: [9, 28, 0],
          7: [100, 28, 0]}
# A WeatherVertex: both places and the colour. The inputs it lacks read the default's four floats.
WEATHER = {**{place: [109, 0, 0] for place in EFFECT}, 0: [106, 28, 0], 1: [106, 28, 0], 2: [37, 28, 0]}
DIRECT = {0: [106, 28, 0], 1: [106, 28, 0], 2: [37, 28, 0]}  # A DirectVertex.
# The effects' programs: the plain renderer's, and the enhanced one's with its atmosphere.
EFFECTS = ("effect fixed pairs enhanced=false", "effect tested quads enhanced=false",
           "effect untextured enhanced=false", "effect projected strips enhanced=false",
           "effect material (16 of 28) enhanced=true", "effect material tested (8 of 14) enhanced=true",
           "effect material untextured (8 of 14) enhanced=true", "effect material projected (2 of 2) enhanced=true")
LAYERS = ("effect layers enhanced=false", "effect material layers (2 of 2) enhanced=true")
LAYER_MIXES = ((ONE, ONE, ADD), (ONE, ONE, TARGET_MINUS_SOURCE), (TARGET_COLOUR, ONE, ADD))  # draw_layers.
GLOW = "effect glow marks enhanced=false"
# The world's: over the picture, in its place, added, premultiplied, and an added material (level_group_draw.cpp).
WORLD_MIXES = ((SOURCE_ALPHA, OVER_ALPHA), (ONE, ZERO), (ONE, ONE), (ONE, OVER_ALPHA), (CONSTANT_COLOUR, ONE))
WORLD = re.compile(r"(mesh|static translucent colour|alpha static colour|solid static colour|opaque moby colour)\b")


def fnv1a(data: bytes) -> int:
    """The envelope's 64-bit FNV-1a hash."""
    value = FNV_OFFSET
    for byte in data:
        value = ((value ^ byte) * FNV_PRIME) & 0xFFFFFFFFFFFFFFFF
    return value


def read_manifest(path: Path) -> list[tuple[int, int, bytes]]:
    """A manifest's entries (program, age, key); ValueError when it is not one of these keys."""
    try:
        raw = path.read_bytes()
    except OSError as error:
        raise ValueError(f"{path}: {error.strerror}") from error
    if len(raw) < ENVELOPE.size:
        raise ValueError(f"{path}: too short for a manifest")
    magic, length, digest = ENVELOPE.unpack_from(raw)
    data = raw[ENVELOPE.size:]
    if magic != MAGIC or length != len(data) or digest != fnv1a(data):
        raise ValueError(f"{path}: not a whole pipeline manifest")
    if len(data) < HEADER.size:
        raise ValueError(f"{path}: no manifest header")
    fmt, key_bytes, count = HEADER.unpack_from(data)
    if fmt != FORMAT or key_bytes != KEY.size or len(data) != HEADER.size + count * (ENTRY.size + key_bytes):
        raise ValueError(f"{path}: manifest format {fmt} with keys of {key_bytes} bytes, "
                         f"this tool reads {FORMAT} with {KEY.size}")
    entries = []
    for at in range(HEADER.size, len(data), ENTRY.size + key_bytes):
        program, age = ENTRY.unpack_from(data, at)
        entries.append((program, age, data[at + ENTRY.size:at + ENTRY.size + key_bytes]))
    return entries


def manifest_bytes(entries: list[tuple[int, int, bytes]]) -> bytes:
    """`entries` as a manifest file's bytes."""
    data = HEADER.pack(FORMAT, KEY.size, len(entries)) + b"".join(
        ENTRY.pack(program, age) + key for program, age, key in entries)
    return ENVELOPE.pack(MAGIC, len(data), fnv1a(data)) + data


class Programs:
    """The build's programs: each name with its identities, one for each kind of device."""

    def __init__(self, path: Path):
        self.names = {}  # Identity to (name, modes), the first name of those that share it.
        self.identities = {}  # Name to its (identity, modes), each once.
        self.renderers = Counter()  # Identity to the renderers that draw with it (PLAIN, ENHANCED).
        self.inputs = {}  # Name to the locations its vertex stage reads.
        try:
            lines = path.read_text(encoding="utf-8").splitlines()
        except OSError as error:
            raise ValueError(f"{path}: {error.strerror}") from error
        rows = [line.split("\t") for line in lines]
        if any(len(row) != 6 for row in rows):
            raise ValueError(f"{path}: not a list of programs")
        # Recipes of one name (the choices of its lighting) are told apart by their place among
        # them. Their count is in the name too, so a new one makes `check` ask for a look.
        counts = Counter((label, device, materials) for _, label, device, materials, _, _ in rows)
        seen = Counter()
        for identity, label, device, materials, modes, inputs in rows:
            kind = (label, device, materials)
            seen[kind] += 1
            place = f" ({seen[kind]} of {counts[kind]})" if counts[kind] > 1 else ""
            choice = [word for word in device.split() if word.startswith("enhanced=")]
            name = " ".join([label + place, *choice] + (["materials"] if materials == "1" else []))
            program = (int(identity, 16), tuple(modes.split(",")) if modes else ())
            self.names.setdefault(program[0], (name, program[1]))
            self.renderers[program[0]] |= ENHANCED if "enhanced=true" in choice else PLAIN
            # A built-in (gl_VertexID) is listed past the last attribute; a draw has no input for it.
            self.inputs[name] = [int(location) for location in inputs.split(",")
                                 if location and int(location) < ATTRIBUTES]
            found = self.identities.setdefault(name, [])
            if program not in found:
                found.append(program)


def record_of(key: bytes, name: str, modes: tuple[str, ...]) -> tuple[dict, list[int] | None]:
    """A key as a record of the seed, and the fixed state it bakes in (None when that is dynamic)."""
    numbers = KEY.unpack(key)[1:]
    state = dict(zip(STATE, numbers))
    fixed = list(numbers[len(STATE):len(STATE) + FIXED])
    at = len(STATE) + FIXED
    state.update(zip(TARGET, numbers[at:]))
    at += len(TARGET)
    record = {"program": name}
    record.update({field: value for field, value in state.items() if value and field not in DERIVED})
    values = {mode: value for mode, value in zip(modes, numbers[at:at + state["mode_count"]]) if value}
    if values:
        record["modes"] = values
    at += MODES
    if state["inputs"]:
        # By location, as link_program sorts them.
        record["input"] = sorted(list(numbers[at + n * 4:at + n * 4 + 4]) for n in range(state["inputs"]))
    return record, None if state["dynamic_fixed"] else fixed


def key_of(record: dict, modes: tuple[str, ...], fixed: list[int] | None) -> bytes:
    """The key of `record` for a program with `modes`, `fixed` baked in or dynamic (None)."""
    inputs = record.get("input", [])
    own = {"inputs": len(inputs), "dynamic_fixed": int(fixed is None), "mode_count": len(modes)}
    # A mode the seed does not know is off, as a draw that never sets it leaves it.
    values = [record.get("modes", {}).get(mode, 0) for mode in modes]
    numbers = [record.get(field, 0) for field in STATE] + (fixed or [0] * FIXED)
    numbers += [own.get(field, record.get(field, 0)) for field in TARGET]
    numbers += values + [0] * (MODES - len(values))
    numbers += [number for entry in inputs for number in entry] + [0] * ((ATTRIBUTES - len(inputs)) * 4)
    return KEY.pack(0, *numbers)


def text_of(record: dict) -> str:
    """The record as its line of the seed."""
    return json.dumps(record, separators=(", ", ": "))


def read_seed(path: Path) -> list[dict]:
    """The seed's records, one a line."""
    try:
        return [json.loads(line) for line in path.read_text(encoding="utf-8").splitlines() if line]
    except OSError as error:
        raise ValueError(f"{path}: {error.strerror}") from error
    except json.JSONDecodeError as error:
        raise ValueError(f"{path}: not a pipeline seed ({error})") from error


def merge(records: list[dict], programs: Programs, manifests: list[Path]) -> tuple[list[dict], int]:
    """`records` and every key the runs drew with, each once, and how many keys no program has."""
    merged = {}
    for record in records:
        record = dict(record)
        fixed = record.pop("fixed", [])
        merged.setdefault(text_of(record), (record, []))[1].extend(fixed)
    unknown = 0
    for path in manifests:
        for program, age, key in read_manifest(path):
            if age == SEED_MADE_AGE:
                continue
            # An HDR frame's keys are the plain frame's, which the game makes of the seed's.
            if KEY.unpack(key)[CLAMP_COLOUR]:
                continue
            if program not in programs.names:
                unknown += 1
                continue
            record, fixed = record_of(key, *programs.names[program])
            known = merged.setdefault(text_of(record), (record, []))[1]
            if fixed is not None and fixed not in known:
                known.append(fixed)
    return [{**record, "fixed": sorted(fixed)} if fixed else record
            for _, (record, fixed) in sorted(merged.items())], unknown


def takers_of(name: str, programs: Programs) -> list[str]:
    """The programs that draw as `name` does: itself, its twin for devices with or without material
    pages, and for Classic the other choices of its recipe, of which a run shows one."""
    plain = name.removesuffix(" materials")
    names = [plain]
    place = re.fullmatch(r"(.+) \(\d+ of (\d+)\)( enhanced=false)", plain)
    if place:
        label, count, choice = place.groups()
        names = [f"{label} ({n} of {count}){choice}" for n in range(1, int(count) + 1)]
    takers = [name] + [taker + end for taker in names for end in ("", " materials") if taker + end != name]
    return [taker for taker in takers if taker in programs.identities]


def way(program: str, blend: tuple | None, channels: int, fixed: list, **more) -> dict:
    """The record of one way to draw with `program`."""
    record = {"program": program, **FRAME, "samples": 1, "colour_mask": channels, **more, "fixed": fixed}
    if blend:
        source, target, equation = blend
        record.update(blend=1, src_rgb=source, dst_rgb=target, equation=equation)
        record.setdefault("src_a", ONE)
    return record


def ways_of(records: list[dict], programs: Programs) -> list[dict]:
    """Every way the games' data can have the effects, the 2D and the world's surfaces drawn, for the
    programs this build has."""
    ways = []

    def add(name: str, layout: dict, choices: list[tuple], **more) -> None:
        # A program of a test's build may be missing.
        if name not in programs.inputs:
            return
        inputs = [[place, *layout[place]] for place in programs.inputs[name]]
        # The world's picture has the player's samples (expect_frame), with Enhanced graphics on one.
        samples = (4,) if name.endswith("enhanced=false") else (4, 1)
        ways.extend(way(name, blend, channels, fixed, input=inputs, **{"samples": count, **more})
                    for count in samples for blend, channels, fixed in choices)

    solid = [(None, channels, [TESTED, TESTED_WRITTEN, UNTESTED, WRITTEN]) for channels in (ALL, COLOUR, ALPHA, 0)]
    mixed = [(mix, channels, [TESTED, TESTED_WRITTEN, UNTESTED]) for mix in MIXES for channels in (ALL, COLOUR)]
    # Weather is blended by its alpha over the picture, and never writes the depth.
    falling = [((ONE, OVER_ALPHA, ADD), channels, [TESTED, UNTESTED]) for channels in (ALL, COLOUR)]
    for name in EFFECTS:
        add(name, EFFECT, solid + mixed, depth_mode=1)
        add(name, WEATHER, falling, depth_mode=1)
    for name in LAYERS:
        add(name, EFFECT, [(mix, channels, [TESTED, TESTED_WRITTEN]) for mix in LAYER_MIXES
                           for channels in (ALL, COLOUR)], depth_mode=1)
    for layout in (EFFECT, WEATHER):
        add(GLOW, layout, [(None, ALPHA, [TESTED, UNTESTED])], depth_mode=1)
    add("direct enhanced=false", DIRECT, solid + mixed, samples=1)
    add("direct enhanced=false", DIRECT, solid + mixed, samples=1, depth_format=126)
    add("direct masked enhanced=false", DIRECT, solid + mixed, samples=4)

    # The world's surfaces: as a recorded draw of the program, but mixed in each way. Its modes are off,
    # as the pipeline of any modes is made from it too (queue_stand_ins).
    seen = {}
    for record in records:
        if WORLD.match(record["program"]) and record.get("depth_format") == FRAME["depth_format"]:
            seen.setdefault((record["program"], record["samples"]), record)
    for (name, samples), record in seen.items():
        alike = {"samples": samples, "input": record["input"], "depth_mode": record["depth_mode"],
                 "src_a": ZERO, "dst_a": ONE}
        blended = name.startswith(("mesh", "static translucent"))
        for source, target in WORLD_MIXES if blended else WORLD_MIXES[-1:]:
            ways.append(way(name, (source, target, ADD), ALL, [TESTED, TESTED_WRITTEN], **alike))
    return ways


def entries_of(records: list[dict], programs: Programs) -> list[tuple[int, int, bytes]]:
    """The manifest entries of the seed for this build: for each kind of device, with the fixed
    state dynamic and baked in. A device leaves out at start what it cannot take."""
    entries = {}
    for record in records + ways_of(records, programs):
        baked = record.get("fixed", [])
        # Without depth there is one state (fixed_state), and a compute program has none.
        if not baked and not record.get("depth_format"):
            baked = [[0, int("colour_format" in record)] + [0] * (FIXED - 2)]
        for name in takers_of(record["program"], programs):
            for identity, modes in programs.identities[name]:
                for fixed in [None, *baked]:
                    entries[(identity, programs.renderers[identity], key_of(record, modes, fixed))] = None
    return list(entries)


def packed(data: bytes) -> bytes:
    """A manifest without its repeats, which unpack_seed (pipeline_seed.cpp) puts back: an entry is
    much like the one before it. The count of its 32-bit words and of an entry's, then runs: how many
    words are as in the entry before, how many are not, and those, each XORed with that entry's."""
    words = struct.unpack(f"<{len(data) // 4}I", data)
    stride = (ENTRY.size + KEY.size) // 4
    left = [word ^ (words[at - stride] if at >= stride else 0) for at, word in enumerate(words)]
    out = [len(words), stride]
    at = 0
    while at < len(left):
        start = at
        while at < len(left) and not left[at]:
            at += 1
        same = at - start
        start = at
        while at < len(left) and left[at]:
            at += 1
        out += [same, at - start, *left[start:at]]
    return struct.pack(f"<{len(out)}I", *out)


def source_of(data: bytes) -> str:
    """`data` as the C source of the shader library's second function."""
    rows = [data[at:at + 1024] for at in range(0, len(data), 1024)]
    text = "\n".join('"' + "".join(f"\\{byte:03o}" for byte in row) + '"' for row in rows)
    return ("/* Generated by pipeline_seed/seed.py; do not edit. */\n#include <stddef.h>\n"
            "#ifndef OPENRAC_SHADER_PACKAGE_API\n#define OPENRAC_SHADER_PACKAGE_API\n#endif\n"
            '#ifdef __cplusplus\nextern "C" {\n#endif\n'
            f"static const char data[] =\n{text};\n"
            "OPENRAC_SHADER_PACKAGE_API const char* openrac_pipeline_seed(size_t* size) {\n"
            "    *size = sizeof(data) - 1;\n    return data;\n}\n#ifdef __cplusplus\n}\n#endif\n")


def missing(records: list[dict], programs: Programs) -> list[str]:
    """The seed's programs this build has none of."""
    drawn = {record["program"] for record in records}
    # The names in this file too, once the seed is the game's.
    if drawn & {*EFFECTS}:
        drawn |= {*EFFECTS, *LAYERS, GLOW}
    return sorted(drawn - programs.identities.keys())


def run(args: argparse.Namespace) -> int:
    """Runs the command asked for; returns the exit code."""
    if args.command == "show":
        records = read_seed(args.seed)
        print(f"{len(records)} keys, {len({record['program'] for record in records})} programs")
        return 0
    programs = Programs(args.programs)
    if args.command == "merge":
        before = read_seed(args.seed) if args.seed.exists() else []
        records, unknown = merge(before, programs, args.manifests)
        args.seed.write_text("".join(text_of(record) + "\n" for record in records), encoding="utf-8", newline="\n")
        print(f"{len(records)} keys, {len(records) - len(before)} new, {unknown} of programs not in {args.programs}")
        return 0
    records = read_seed(args.seed)
    gone = missing(records, programs)
    if args.command == "check":
        for name in gone:
            print(f"pipeline_seed: this build has no program '{name}': rename or remove it in "
                  f"{args.seed.name}", file=sys.stderr)
        return 1 if gone else 0
    entries = entries_of(records, programs)
    args.out.write_text(source_of(packed(manifest_bytes(entries))), encoding="utf-8", newline="\n")
    print(f"pipeline seed: {len(records)} keys as {len(entries)} entries, {len(gone)} programs not in this build")
    return 0


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.strip().splitlines()[0])
    commands = parser.add_subparsers(dest="command", required=True)
    for name, text in (("merge", "add runs to the seed"), ("build", "write the seed as C"),
                       ("check", "find programs that are gone"), ("show", "count the seed's keys")):
        command = commands.add_parser(name, help=text)
        command.add_argument("seed", type=Path)
        if name != "show":
            command.add_argument("programs", type=Path)
        if name == "merge":
            command.add_argument("manifests", type=Path, nargs="+")
        if name == "build":
            command.add_argument("out", type=Path)
    try:
        return run(parser.parse_args(argv))
    except ValueError as error:
        print(f"pipeline_seed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
