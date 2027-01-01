"""Retain unmodified authored inputs needed by offline bake analysis.

Ratchet & Clank's inputs are extraction only: no liquid geometry, colours or emission are derived.
Going Commando's liquid surfaces are read from its gameplay and effect textures (liquids.py), and
lit only where the tracked review lists their texture; Up Your Arsenal's and Deadlocked's from their gameplay's
paths, lit only where the review lists their colour. All written files are disc data and must
stay in the local extracted level.
"""


import hashlib
import json

import games
from mobys import moby_instances

from . import liquids, profiles


# The games and disc versions whose gameplay schema the baker reads, and the tag each export's
# gameplay copy carries: Ratchet & Clank's PAL and NTSC-U, Going Commando's three discs and Up Your
# Arsenal's PAL and NTSC-U, whose light bank and environment transitions port/assets/world/gameplay.cpp
# places (Up Your Arsenal's header is Going Commando's), and Deadlocked's two, of which it reads the
# light each placed moby has (its levels have no transitions).
GAMEPLAY_TAGS = {("rac1", "pal"): "rac1-v1", ("rac1", "ntsc"): "rac1-v1", ("rac2", "ntsc"): "rac2-v1",
                 ("rac2", "pal"): "rac2-v1", ("rac2", "ntsc2"): "rac2-v1", ("rac3", "pal"): "rac3-v1",
                 ("rac3", "ntsc"): "rac3-v1", ("rac4", "ntsc"): "rac4-v1", ("rac4", "pal"): "rac4-v1"}


# A placement of two missions counts once when it is the same class within this distance.
PLACEMENT_GRID = 1.0


def write_mission_mobys(level, directory) -> dict:
    """bake-inputs/mission-mobys.json: what Deadlocked's missions lay over the level, each placement
    once: class (its number in the class table), matrix, colour and light set. Its rooms are lit and
    its crates placed by them, and a bake serves every mission. Nothing for a level without missions."""
    if not getattr(level, "missions", None):
        return {}
    seen, mobys = set(), []
    first = len(moby_instances(level.gameplay, games.of(level)))
    for mission in level.missions:
        for moby in mission.mobys:
            colour, light = moby["fields"]["colour"], moby["light"] & 0xFF
            number = mission.classes.get(moby["class_id"], moby["class_id"])
            place = tuple(round(v / PLACEMENT_GRID) for v in moby["matrix"][12:15])
            if (key := (number, place, tuple(colour), light)) in seen:
                continue
            seen.add(key)
            mobys.append({"index": first + len(mobys), "class": number, "matrix": moby["matrix"],
                          "colour": colour, "light": light, "fields": {"pvar_index": -1}})
    text = json.dumps({"version": 1, "mobys": mobys}, allow_nan=False) + "\n"
    (directory / "mission-mobys.json").write_text(text, encoding="utf-8", newline="\n")
    # The bakes' stamps name the manifest's bytes, so they follow this file's too.
    return {"mission_mobys": hashlib.sha256(text.encode()).hexdigest()}


def reviewed_colours(level) -> set[str]:
    """The colours of the liquid surfaces that give off light, as the tracked review lists them."""
    path = profiles.PROFILE_ROOT / profiles.profile_name(level.game, level.version) / "liquids.json"
    reviewed = json.loads(path.read_text()) if path.is_file() else {}
    return {entry["colour"] for entry in reviewed.get("emissive", [])}


def write_bake_inputs(level, directory):
    tag = GAMEPLAY_TAGS.get((level.game, level.version))
    if tag is None:
        return None
    directory = directory / "bake-inputs"
    directory.mkdir(exist_ok=True)
    # Keep the selected gameplay copy, rather than making the bake reopen a disc.
    # Empty synthetic exports are permitted; the planner bounds-checks its input.
    (directory / "gameplay.bin").write_bytes(level.gameplay)
    metadata = {"gameplay": tag}
    profile = profiles.PROFILE_ROOT / f"{level.game}-{level.version}" / f"level_{level.id:02}" / "probe-bake.json"
    settings = json.loads(profile.read_text()) if profile.is_file() else {}
    if 'water_sources' in settings:
        if not isinstance(settings['water_sources'], dict):
            raise ValueError('water_sources requires an object')
        overlay = level.stored.get("overlay")
        if not overlay:
            raise ValueError("configured water bake input missing: overlay")
        (directory / "overlay.bin").write_bytes(overlay)
        metadata["water"] = "profile-v1"
    # Gaspar's lava (Ratchet & Clank's level 9) alone needs more of the disc.
    if level.game == "rac2":
        cameras = directory / "cutscene-cameras.json"
        if level.cutscene_cameras:
            cameras.write_text(json.dumps({"positions": level.cutscene_cameras}), encoding="utf-8")
        else:
            cameras.unlink(missing_ok=True)
        # Going Commando's liquid surfaces (enhanced/liquids.py), lit by the reviewed ones.
        reviewed_path = profiles.PROFILE_ROOT / profiles.profile_name(level.game, level.version) / "liquids.json"
        reviewed = json.loads(reviewed_path.read_text()) if reviewed_path.is_file() else {}
        shas = {entry["texture_sha256"] for entry in reviewed.get("emissive", [])}
        found = liquids.write_liquids(level, games.of(level), directory, shas)
        return {**metadata, **found} if found else metadata
    if level.game in ("rac3", "rac4"):
        # Up Your Arsenal's and Deadlocked's liquid surfaces (enhanced/liquids.py), lit by the reviewed ones.
        surfaces = liquids.rac4_surfaces if level.game == "rac4" else liquids.rac3_surfaces
        found = liquids.write_rac3_liquids(level, games.of(level), directory, reviewed_colours(level), surfaces)
        if level.game == "rac4":
            metadata.update(write_mission_mobys(level, directory))
        return {**metadata, **found} if found else metadata
    if level.game != "rac1" or level.id != 9:
        return metadata
    for name in ("overlay", "core_index", "core_data"):
        data = level.stored.get(name)
        if not data:
            raise ValueError("Gaspar bake input missing: " + name)
        (directory / (name + ".bin")).write_bytes(data)
    # Each disc's overlay keeps the liquid's record at its own address
    # (port/polaris/enhanced/tools/baker/sources/liquids.h).
    return {**metadata, "liquid": f"rac1-{level.version}-gaspar-v1"}
