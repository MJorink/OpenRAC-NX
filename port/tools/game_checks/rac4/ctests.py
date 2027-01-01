#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
"""Builds and runs Deadlocked's C tests and shared C and C++ checks without a CMake build.

    python3 port/tools/game_checks/rac4/ctests.py [--jobs 8] [--sanitize] [NAME ...]

With no names, runs the whole list (--list). Needs clang, clang++ and ar. The display list
and texture tests use the SDL3 and xxHash headers. Add --luau SOURCE for rac4_script with
a local copy of the release in cmake/Luau.cmake. No game, window, server or disc is used.
Up to eight commands run at a time. Each failed check prints its first diagnostic on one line.
Exit status 1 for a missing check, a build error, a timeout or a failed check.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path

PORT = Path(__file__).resolve().parents[3]
MAX_JOBS = 8
# In addition to every rac4 C test, run these standalone checks of the same parts.
SHARED = set("""
    rac4_coop_mouse
    control_protocol
    level_descriptor level_program load_exec graph_dma coll_line water_plane ps2float ps2double
    net_wire net_hits net_playback mp_server mpui_words keyboard_mouse_rac4 key_prompts rac4_profile
    rac4_hud_layout frame_anchor frame_record screen_effect display_list view_mobys
    picture_lists tick_picture undrawn_ticks split_motion sleeping_mobys menu_layers energy_effects
    moby_passes terrain_chunk frame_pacing frontend_pacing frame_limiter frame_counter
    latency_sleep frontend_latch_fade movie_clock mouse_rate wheel_steps
    frontend_geometry frontend_photo_hide frontend_photo_items frontend_photo_output
    held_repeat photo_projection effect_attachment scenery_capture list_stream draw_coverage
    effects_dump effect_rules native_material world_quad game_image_sources ui_images
    masked_pictures renderer_texture interface_run ui_painter ui_painter_pin renderer_math
    ui_canvas ui_overlay_list ui_scale pause_options exit_words menu_fit menu_catalog
""".split())

# Only the archive members these checks use. In particular ps2float brings in the runtime,
# whose guest and memory objects must stay in an archive: some tests supply their own.
LIBRARIES = {
    "openrac_runtime": "runtime/memory.cpp runtime/guest.cpp runtime/crash.cpp runtime/ee.cpp",
    "openrac_common": """
        common/ps2_float.cpp common/env.cpp common/log.cpp common/breadcrumbs.cpp
        common/crash.cpp common/crash_symbols.cpp common/stats.cpp common/json.cpp
        common/staged_file.cpp common/wad.cpp common/parallel.cpp common/system_info.cpp
    """,
    "openrac_assets_disc": """
        assets/disc/disc.cpp assets/disc/boot.cpp assets/disc/toc.cpp assets/disc/iso9660.cpp
        assets/disc/wad.cpp assets/disc/checksum.cpp assets/disc/sector_map.cpp
        assets/disc/level.cpp assets/version.cpp
    """,
    "openrac_game_rac4_ntsc_profile": """
        game/rac4-ntsc/profile.cpp game/common/moby_proc.cpp game/common/draw_distance_list.cpp
        game/common/scenery_sway.cpp assets/geometry/shrub.cpp
    """,
    "openrac_renderer": """
        polaris/core/frame/frame_record.cpp polaris/features/direct/direct.cpp
        polaris/features/direct/frame_snapshot.cpp polaris/features/direct/hud_parts.cpp
        polaris/features/direct/ui_painter.cpp polaris/features/effects/effect_state.cpp
        polaris/features/effects/effects.cpp polaris/features/effects/effects_colour.cpp
        polaris/assets/textures/texture.cpp polaris/assets/textures/texture_pool.cpp
        polaris/assets/textures/texture_uploads.cpp polaris/assets/textures/texture_fields.cpp
        polaris/assets/textures/texture_gpu.cpp polaris/assets/textures/interface_run.cpp
        polaris/assets/textures/texture_pack.cpp polaris/assets/textures/texture_dump.cpp
        polaris/assets/textures/texture_watch.cpp polaris/assets/textures/masked_pictures.cpp
        polaris/assets/textures/pcsx2_pack.cpp polaris/assets/textures/pcsx2_names.cpp
        polaris/assets/textures/pcsx2_regions.cpp polaris/assets/textures/pcsx2_dds.cpp
        polaris/gpu/immediate.cpp polaris/gpu/resources.cpp polaris/gpu/stats.cpp
    """,
}
# These small libraries are taken whole from add_library in CMakeLists.txt.
WHOLE = {"openrac_words", "openrac_ps2float", "openrac_sharp_cells", "openrac_overlay_images",
         "openrac_mods"}
FIELDS = ("SOURCES", "INCLUDES", "DEFINITIONS", "LIBS")
SWITCHES = ("NO_STRICT_ALIASING", "WRAPV", "NO_FP_CONTRACT", "MATH", "DISCARD_UNUSED", "NO_TEST")


@dataclass
class Test:
    sources: list[str]
    flags: list[str]
    libraries: list[str]
    link: list[str]


def expand_discs(text: str) -> str:
    """Read the discs from the loop itself, including in names and include paths."""
    def expand(match):
        return "\n".join(match[2].replace("${disc}", disc) for disc in match[1].split())

    return re.sub(r"foreach\(disc\s+(?:IN\s+ITEMS\s+)?([^)]*)\)(.*?)endforeach\(\)", expand, text,
                  flags=re.DOTALL)


def entry(name: str, c: bool, args: list[str]) -> Test:
    """The arguments and defaults of cmake/Tests.cmake."""
    fields = {k: [] for k in FIELDS}
    switches = set()
    key = None
    for word in args:
        if word in FIELDS:
            key = word
        elif word in SWITCHES:
            switches.add(word)
            key = None
        elif key and "$" not in word:
            fields[key].append(word)
        else:
            raise ValueError(f"{name}: unknown CMake argument {word}")
    if "NO_TEST" in switches and name != "rac4_coop_link":
        raise ValueError(f"{name}: requires a separate test command")

    sources = fields["SOURCES"] or [f"tests/{name}_test.{'c' if c else 'cpp'}"]
    flags = ["-I" + d for d in fields["INCLUDES"]] + ["-D" + d for d in fields["DEFINITIONS"]]
    if "NO_STRICT_ALIASING" in switches:
        flags.append("-fno-strict-aliasing")
    if "WRAPV" in switches:
        flags.append("-fwrapv")
    links = ["-lm"] if "MATH" in switches else []
    if name == "rac4_coop_link" and sys.platform == "win32":
        links.append("-lws2_32")
    libs = fields["LIBS"]
    if "Threads::Threads" in libs:
        libs.remove("Threads::Threads")
        flags.append("-pthread")
        links.append("-pthread")
    if "openrac_sdl3" in libs:  # display_list includes the platform headers only
        libs.remove("openrac_sdl3")
    if "openrac_mods" in libs:
        flags.extend(["-Igame/common", "-Igame/common/include", "-I../sdk/include"])
        libs.extend(["openrac_sharp_cells", "openrac_overlay_images"])
    if "openrac_ps2float" in libs or "openrac_mods" in libs:
        libs.append("openrac_runtime")
    if "openrac_runtime" in libs:
        flags.append("-Iruntime/include")
    if "openrac_renderer" in libs:
        libs.append("openrac_sharp_cells")
    if libs:
        flags.append("-I.")
    if set(libs) - {"openrac_words", "openrac_sharp_cells", "openrac_overlay_images"}:
        # Place the common archive after all its users for one-pass linkers.
        libs = [lib for lib in libs if lib != "openrac_common"] + ["openrac_common"]
        if sys.platform.startswith("linux"):
            links.extend(["-ldl", "-pthread"])
    for lib in libs:
        if lib not in LIBRARIES and lib not in WHOLE:
            raise ValueError(f"{name}: unknown library {lib}")
    partial = {"openrac_renderer", "openrac_game_rac4_ntsc_profile", "openrac_assets_disc"}
    if "DISCARD_UNUSED" in switches or (not c and partial.intersection(libs)):
        # Drop unused functions that call the rest of the game, renderer or asset reader.
        links.append("-Wl,-dead_strip" if sys.platform == "darwin" else "-Wl,--gc-sections")
    # A dependency can export a path the test already includes. Share identical compilations.
    return Test(sources, list(dict.fromkeys(flags)), list(dict.fromkeys(libs)), links)


def tests(luau=None) -> dict[str, Test]:
    found = {}
    shared = SHARED | {"rac4_script"} if luau else SHARED
    for file in ("CMakeLists.txt", "cmake/Window.cmake"):
        text = expand_discs(re.sub(r"#.*", "", (PORT / file).read_text()))
        text = text.replace("${PROJECT_SOURCE_DIR}", str(PORT)).replace("${CMAKE_CURRENT_SOURCE_DIR}", ".")
        text = text.replace('"${CMAKE_CURRENT_BINARY_DIR}/generated"', "")
        for match in re.finditer(r"openrac_add_(c_)?test\(\s*([^\s)]+)([^)]*)\)", text):
            c, name, args = match.groups()
            if name in shared or (c and name.startswith("rac4")):
                if name in found or "$" in name:
                    raise ValueError(f"duplicate or unexpanded test {name}")
                found[name] = entry(name, bool(c), shlex.split(args))
    missing = shared - found.keys()
    if missing or not any(name.startswith("rac4_") and name not in shared for name in found):
        raise ValueError(f"missing tests: {', '.join(sorted(missing)) or 'rac4'}")
    # Window.cmake runs the painter a second time with missing textures shown.
    found["ui_painter_pin_env"] = found["ui_painter_pin"]
    return found


def library(lib: str, luau: Path | None) -> tuple[list[str], list[str]]:
    flags = ["-I.", "-Iruntime/include"]
    if lib in LIBRARIES:
        return LIBRARIES[lib].split(), flags
    text = re.sub(r"#.*", "", (PORT / "CMakeLists.txt").read_text())
    match = re.search(rf"add_library\(\s*{lib}\s+STATIC\s+([^)]*)\)", text)
    if not match:
        raise ValueError(f"cannot find the sources of {lib}")
    sources = shlex.split(match[1])
    if lib == "openrac_mods":
        if not luau:
            raise ValueError("openrac_mods needs --luau SOURCE")
        # Keep libc++ container annotations consistent across Luau and the script loader.
        flags.extend(["-Igame/common", "-Igame/common/include", "-I../sdk/include"])
        for part in ("Compiler", "VM", "Common", "Ast", "Bytecode"):
            flags.append("-I" + str(luau / part / "include"))
            sources.extend(str(p) for p in sorted((luau / part / "src").glob("*.cpp")))
    return sources, flags


def generated_files(folder: Path) -> None:
    """Small inputs normally written by CMake. screen_effect_test defines the shaders."""
    shaders = sorted((PORT / "polaris/shaders").glob("*.*"))
    declarations = "".join(f"extern const char *const {p.name.replace('.', '_')};\n" for p in shaders)
    (folder / "renderer_shaders.h").write_text(
        "#pragma once\nnamespace openrac::renderer::shaders {\n" + declarations + "}\n")
    places = (PORT / "game/rac4-ntsc/draw_distance_places.tsv").read_text()
    (folder / "draw_distance_lists.h").write_text(
        '#pragma once\nnamespace openrac::host { inline constexpr char kRac4DrawDistancePlaces[] = '
        'R"tsv(' + places + ')tsv"; }\n')
    # No release build here. Supply BuildInfo.cmake's fallbacks for crash reports.
    (folder / "build_info.cpp").write_text(
        '#include "common/build_info.h"\nnamespace openrac::build_info {\n'
        'const char* version() { return "unknown"; }\nconst char* commit() { return "unknown"; }\n}\n')
    # level_program links assets/version.cpp for game_name. Use the same rows as Assets.cmake.
    game = json.loads((PORT.parent / "games/rac4/game.json").read_text())
    with (folder / "assets_versions.inc").open("w") as out:
        for name, version in game["versions"].items():
            disc, boot = version["disc"], version["boot"]
            pal = disc["video"] == "PAL"
            title = game["titles"].get(name, game["title"])
            values = [title, version["serial"], disc["volume"], disc["version"], disc["size"],
                      disc["sha1"], boot["size"], boot["sha1"], 50 if pal else 60]
            region = "Pal" if pal else "NtscU"
            out.write(f'{{"rac4-{name}", "rac4/{name}", Game::Rac4, Region::{region}, '
                      + ", ".join(map(json.dumps, values)) + "},\n")


def first_error(output: str, fallback: str) -> str:
    """Find the first diagnostic, past include stacks, warnings and progress messages."""
    lines = [line.strip() for line in output.splitlines() if line.strip()]
    for line in lines:
        # Apple's linker puts the symbol on the line after the architecture.
        if line.startswith('"') and ", referenced from:" in line:
            return "undefined symbol " + line.split(", referenced from:", 1)[0]
        if ": warning:" in line or ": note:" in line:
            continue
        if re.search(r"\berror:|undefined reference|duplicate symbol|multiple definition|"
                     r"failed at line|check failed|assertion failed|^[\w./-]+:\d+: |^ld: ",
                     line, re.I):
            return line
    return lines[0] if lines else fallback


def command(args, cwd=PORT, env=None) -> str:
    """Return one diagnostic on failure and an empty string on success."""
    try:
        result = subprocess.run(args, cwd=cwd, env=env, capture_output=True, text=True,
                                errors="replace", timeout=120)
    except subprocess.TimeoutExpired as error:
        return f"{Path(args[0]).name} timed out after {error.timeout}s"
    except OSError as error:
        return str(error).splitlines()[0]
    if result.returncode:
        return first_error(result.stderr + "\n" + result.stdout,
                           f"{Path(args[0]).name} exited {result.returncode}")
    return ""


def compile_args(source: str, folder: Path) -> list[str]:
    """Use the game's C dialect and the host's C++ dialect for mixed-source checks."""
    if source.endswith(".c"):
        return ["clang", "-std=gnu11", "-O1"]
    args = ["clang++", "-std=c++20"]
    if sys.platform == "darwin":
        # Parse the SDK and standard library once for the C++ checks.
        args.extend(["-fmodules", "-fcxx-modules", "-fmodules-cache-path=" + str(folder / "modules")])
    # These checks draw thousands of layouts, glyphs and textures.
    if source.endswith(("texture_fields.cpp", "ui_painter.cpp", "rac4_hud_layout_test.cpp",
                        "key_prompts.cpp", "key_prompts_test.cpp", "sharp_cells.cpp")):
        args.append("-O2")
    return args


def build_error(inputs) -> str:
    """Propagate the first failed input in source order, independent of worker timing."""
    for _, task in inputs:
        error = task.result()
        if error:
            return error
    return ""


def run(chosen: dict[str, Test], folder: Path, jobs: int, sanitize: bool, verbose: bool, luau=None) -> int:
    if not 1 <= jobs <= MAX_JOBS:
        raise ValueError(f"--jobs must be between 1 and {MAX_JOBS}")
    generated_files(folder)
    san = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer",
           "-gline-tables-only"] if sanitize else []
    # As in Warnings.cmake, disable contraction for every target.
    common = ["-ffp-contract=off", "-I" + str(folder), *san]
    if sys.platform != "darwin":
        common.extend(["-ffunction-sections", "-fdata-sections"])
    if Path("/opt/homebrew/include").is_dir():
        common.append("-I/opt/homebrew/include")

    # Each worker waits only for earlier jobs. A long check can run while other tests compile.
    with ThreadPoolExecutor(jobs) as pool:
        commands = {}
        archives = {}

        def objects(sources, flags):
            inputs = []
            for source in sources:
                args = (*compile_args(source, folder), *common, *flags, "-c", source)
                if args not in commands:
                    path = folder / f"{len(commands)}.o"
                    commands[args] = path, pool.submit(command, [*args, "-o", path])
                inputs.append(commands[args])
            return inputs

        def make_archive(path, inputs):
            return build_error(inputs) or command(["ar", "rcs", path, *[p for p, _ in inputs]])

        def archive(lib):
            if lib not in archives:
                inputs = objects(*library(lib, luau))
                if lib == "openrac_common":
                    inputs += objects([str(folder / "build_info.cpp")], ["-I."])
                path = folder / (lib + ".a")
                archives[lib] = path, pool.submit(make_archive, path, inputs)
            return archives[lib]

        def check(name, inputs):
            error = build_error(inputs)
            if error:
                return error
            start = time.monotonic()
            exe = folder / name
            args = ["clang++", *san, *[p for p, _ in inputs], *chosen[name].link, "-o", exe]
            error = command(args)
            if error:
                return error
            work = folder / (name + ".run")
            work.mkdir()
            env = dict(os.environ, TMPDIR=str(work))
            args = [exe]
            if name == "rac4_coop_link":
                args = [sys.executable, PORT / "tests/rac4_coop_link.py", exe]
            elif name == "ui_painter_pin_env":
                args.append("env")
                env["OPENRAC_SHOW_MISSING"] = "1"
            error = command(args, work, env)
            if verbose and not error:
                print(f"{name} {time.monotonic() - start:.2f}s", flush=True)
            return error

        # Build the slowest checks first so they finish alongside the short ones.
        slow = ("key_prompts", "net_playback", "renderer_texture", "rac4_hud_layout")
        results = {}
        for early in (True, False):
            names = [name for name in chosen if (name in slow) == early]
            programs = {name: objects(chosen[name].sources, chosen[name].flags) for name in names}
            for name in names:
                programs[name].extend(archive(lib) for lib in chosen[name].libraries)
            for name, inputs in programs.items():
                results[name] = pool.submit(check, name, inputs)

        bad = 0
        for name, task in results.items():
            error = task.result()
            if error:
                print(f"{name}: {error}", file=sys.stderr)
                bad += 1
    print(f"Deadlocked: {len(chosen) - bad} ok, {bad} bad, {len(chosen)} in all")
    return int(bool(bad))


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("names", metavar="NAME", nargs="*")
    parser.add_argument("--jobs", "-j", type=int, default=MAX_JOBS,
                        help=f"maximum concurrent jobs (1 to {MAX_JOBS})")
    parser.add_argument("--sanitize", action="store_true", help="use AddressSanitizer and UndefinedBehaviorSanitizer")
    parser.add_argument("--list", action="store_true", help="list checks and exit")
    parser.add_argument("--verbose", "-v", action="store_true", help="show each link and run time")
    parser.add_argument("--luau", type=Path, metavar="SOURCE",
                        help="also check the script binding using a local Luau source tree")
    args = parser.parse_args()
    try:
        luau = args.luau.resolve() if args.luau else None
        if "rac4_script" in args.names and not luau:
            raise ValueError("rac4_script needs --luau SOURCE")
        available = tests(luau)
        chosen = {name: available[name] for name in args.names} if args.names else available
        if args.list:
            print(*chosen, sep="\n")
            return 0
        with tempfile.TemporaryDirectory(prefix="rac4-") as tmp:
            return run(chosen, Path(tmp), args.jobs, args.sanitize, args.verbose, luau)
    except KeyError as error:
        print(f"unknown test {error}", file=sys.stderr)
    except (ValueError, OSError) as error:
        print(error, file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
