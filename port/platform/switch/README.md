# OpenRAC on Switch: experimental renderer build

This page describes Ratchet & Clank 1; [Going Commando](#going-commando) has a section below on
what differs.

For cloning the public Switch branch, prerequisites, installation and controls,
start with the [OpenRAC-NX README](../../../README.md).

## The launcher

`OpenRAC-NX.nro` (`openrac-launcher`, `launcher.cpp`) is one launcher for every game and holds none:
each game is a program of its own, `games/openrac-<id>.nro`, because the decompilations name their
functions alike and cannot be linked together. The launcher prepares a game from its ISO, keeps the
settings, and has the homebrew loader start the game's program when it ends (`envSetNextLoad`). A
game opened by itself, without arguments, hands over to the launcher.

- **Home** shows the games in a row (`launcher_games.cpp`). L/R, the left stick or Left/Right choose
  one. A plays it, or prepares it first if it needs that. + exits.
- **Y** opens the side bar with the other pages, B goes back.
- **Settings for all games:** Display, Audio, Gameplay, Controller. **Settings for one game:** a page
  per game with what only it has (language, lock-strafe, field of view), its fixes, and **Prepare
  again**, which checks the ISO and every prepared level and makes what is missing or damaged again.
- **Saves** checks each game's save folder. **Artwork** and **Appearance** are in
  [SWITCH_LAUNCHER_ARTWORK.md](../../../docs/port/SWITCH_LAUNCHER_ARTWORK.md) and
  [SWITCH_LAUNCHER_APPEARANCE.md](../../../docs/port/SWITCH_LAUNCHER_APPEARANCE.md).

Settings are in `sdmc:/switch/openrac/settings/`: `shared.ini` for every game, `<id>.ini` for the
keys that are one game's (`settings::game_key`). The game's own Video page writes the same files. An
installation from before `shared.ini` gets it from the first game's settings; the other games'
display, audio and controller settings give way to it. With `--settings FILE` a game reads and writes
that file alone.

The launcher is drawn on the CPU and shown with deko3d (OpenGL in the OpenGL build, whose programs
are `OpenRAC-NX-OpenGL.nro` and `games/openrac-<id>-opengl.nro`).

## Controls and settings

B in game is PS2 Cross, A is Circle, X is Triangle and Y is Square.

The **Controller** page adds saved movement/camera deadzones, camera speed,
axis inversion and stick swapping. Select an action and press A to capture a
replacement button; confirm it by releasing it. Left/Right cycles bindings,
X clears one, and the last row restores defaults. Occupied buttons swap
assignments. Plus + Minus together or the touch Cancel button cancels capture.
Menu navigation and the physical L + R + Minus exit chord cannot be remapped.

The Display page's **Render resolution** selects Auto, 640x480 (4:3),
854x480 (16:9), 960x540 (16:9), 1280x720 (16:9), 1024x768 (4:3), or
1920x1080 (16:9). These are internal render sizes, not display output modes.
Auto retains the picture shape and enforces a 480p minimum, including with
older saved render scales. Fixed presets set the matching picture shape;
changing Picture shape returns to Auto. Resolution choices persist between launches.
Separate Handheld resolution and Docked resolution rows can inherit that common
resolution or use their own presets. Physical docking selects the profile;
optional ReverseNX-RT support can force either profile. Status Monitor receives
measured presented FPS and actual render/output sizes when SaltyNX is available.
See [overlay support and console tests](../../../docs/port/SWITCH_OVERLAY_STATS.md).
The renderer and overlay changes still need hardware checks.

During gameplay, hold **ZL** (the default L2 binding) for third-person lock-strafe: left stick moves
independently of Ratchet's facing and right stick turns the camera/aim. Release
ZL to return to normal movement. ZR keeps its original behavior. This is a
built-in console control extension, including when external mods are disabled.
The **Lock-strafe camera** switch on the game's page disables this extension and
restores the original L2 behavior; it defaults to On and persists between launches.
The experimental **Field of view** setting ranges from 85% to
120% in 5% steps; 100% preserves the original view. It scales both world-camera
FOV tangents during on-foot gameplay and retains the game's camera zoom changes.
Menus, movies and non-gameplay camera modes use the original projection. Some
game-generated edge effects may still pop into view because their original cull
tests are unchanged; test wider FOV settings on console before relying on them.
It stays out of cutscenes, menus, vehicles and unsupported movement states.

Selecting the common Render resolution resets profile overrides to inherit that
choice. Set Handheld/Docked resolution afterwards if you want separate profiles.
Facing blends over a short 40 ms response time; grounded lateral movement uses
30 ms smoothing, or 45 ms when reversing. These are exponential response times,
not fixed delays. Neutral movement stops without added drift. Blending reads
actual motion each tick and runs before the game's collision handling; jumping
and special movement retain their own physics. Ratchet 1's existing animations
are retained, including the mod's backward walk/run cycle.

The implementation is adapted from OpenRAC/rac1-mods' GPL-3.0-or-later
[lock-strafe](https://github.com/OpenRAC/rac1-mods/tree/2c5139c106de03a7ae2d0ef55a703a1d7c290d09/lock-strafe),
pinned at `2c5139c106de03a7ae2d0ef55a703a1d7c290d09`. CMake fetches that source
and generates an L2-only variant using the guest-memory accessors.

**Experimental: basic gameplay has been reported working on a Switch.** Game memory lies at the console's own
addresses in a reserved 4 GB range (`runtime/memory.cpp`), so that the game's code reaches it without a check:
heap memory is mapped there with `svcMapProcessCodeMemory`, the uncached views of RAM with
`svcMapProcessMemory`, with the process handle the homebrew loader gives, and both are undone at the
exit, as the loader goes on in the same process. Complete playthroughs, movie-audio changes and
the latest strafe tuning still need broader hardware testing. Desktop debug panels are
omitted. Vulkan, enhanced lighting and FSR are disabled. Prefer Homebrew Menu
in full application mode: this loads level models and textures, not just the
small setup dashboard. Hold L + R + Minus to exit at a game frame boundary.
Explicit command-line arguments retain CLI use; `--window` enables rendering.

## First-launch setup on Switch

Copy the launcher and the supported PAL v2.00 ISO into `/switch/openrac/`, and the game's NRO into
`/switch/openrac/games/`. Other games' ISOs may be
there too: setup picks this game's by its boot files.
Leave at least 2 GiB extra SD space and launch in full application mode.
A on a game whose level data is missing or incomplete starts setup. It verifies the ISO's size, boot identity and full SHA-1 against
the known PAL build, extracts the boot files, and creates all 21 scene caches.
The progress screen can be cancelled with +; completed levels are reused.
**Prepare again** on the game's page also resumes or repairs the data.

The ISO stays in its original location. `data/iso_data/rac1/disc-path.txt`
records its path, used for game sector reads and level overlays. Do not move
or delete it after preparation. No second multi-gigabyte copy is made.

Each `data/port/pal/level_NN/scene.orcache` is written through a partial file,
flushed to SD, checksummed and published before its completion manifest.
A setup-in-progress marker keeps the game from starting after an interrupted installation.
Versioned cache headers reject incompatible layouts; repair regenerates bad
caches. Saves and player settings are not reset. The cache format is internal
to this build and can be regenerated from the disc; do not distribute caches.

The same native installer has completed all scenes on PC, with textures,
class bounds/triangles and scenery counts compared to the PC export. Switch
installation speed and gameplay from these caches still need hardware testing.

## Optional: prepare the ISO on your PC

Do not mount the ISO. From the OpenRAC repository root in MSYS, run:

```sh
python tools/extractor.py "/c/path/to/Ratchet and Clank.iso" \
  --game rac1 --proj-path build/switch-data --extract --boot-only
python editor/extract.py port "/c/path/to/Ratchet and Clank.iso" \
  build/switch-data/port/pal --jobs 2
```

Replace the image path with your own. The current `rac1-pal` build needs the
supported PAL disc with executable `SCES_509.16`. The extractor validates the
disc and writes `build/switch-data/iso_data/rac1/`, including the full
`disc.iso`, the boot executable, `SYSTEM.CNF` and `buildinfo.json`.
`--boot-only` avoids extracting unused disc files; it still retains and
validates the complete ISO. Extraction does not build or launch the game.

Copy the prepared files to the SD card, keeping this layout:

```text
/switch/openrac/OpenRAC-NX.nro
/switch/openrac/games/openrac-rac1-pal.nro
/switch/openrac/data/iso_data/rac1/disc.iso
/switch/openrac/data/iso_data/rac1/SCES_509.16
/switch/openrac/data/iso_data/rac1/SYSTEM.CNF
/switch/openrac/data/iso_data/rac1/buildinfo.json
/switch/openrac/data/port/pal/level_00/...
/switch/openrac/data/port/pal/level_99/...
```

Copy all exported `port/pal` level folders, not just the two examples. Without
them, the ISO and boot ELF alone are insufficient for the native world renderer.

The ISO must remain one file. If your SD card cannot store a file that large,
this build does not support split ISO files. The launcher checks ISO9660 and
ELF headers; complete disc validation happens in the PC extractor.

## Going Commando

`rac2-ntsc` is Going Commando, NTSC-U v1.01 (`SCUS_972.68`), built into an NRO of its own beside
the first game's, in `games/`:

```sh
git submodule update --init games/rac2/decomp
python3 tools/sources.py apply rac2/decomp
cd port
cmake -B build-switch-rac2 \
  -DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/Switch.cmake \
  -DSWITCH=ON -DOPENRAC_PORT_WINDOW=ON -DOPENRAC_GAME_IDS=rac2-ntsc \
  -DOPENRAC_VULKAN=OFF -DOPENRAC_ENHANCED_RENDERING=OFF
OPENRAC_HOSTGEN_NO_DISC=1 cmake --build build-switch-rac2 --target openrac-rac2-ntsc_nro -j8
```

- `OPENRAC_HOSTGEN_NO_DISC=1` builds from the decompilation alone. hostgen would otherwise ask for the
  disc image (`-DOPENRAC_RAC2_NTSC_RETAIL_IMAGE`) to translate functions that have no C. At the pinned
  decompilation none are translated: the image adds only ten stubs.
- hostgen needs Python 3.12 or newer here and Clang; the stock devkitA64 image's Python 3.11 is too old.
- Setup prepares 31 scenes (levels 0 to 20, 22 to 26 and 30, and the flights 95 to 98), about 1.7 GB,
  into `data/port/ntsc` and `data/iso_data/rac2`. Nothing is shared with the first game's folders.
- Saves are in `memcard/SCUS_972.68/`, its own settings in `settings/rac2-ntsc.ini`, and its
  artwork in `artwork/rac2-ntsc/`.
- Lock-strafe and Field of view are hooks into the first game's camera, and the disc has one language:
  its page leaves those three rows out.
- There is no vibration: the Switch port has no rumble output yet.

The scenes are converted by `port/scene/disc_import_rac2.cpp`. To compare them with the PC export, build
`openrac-disc-setup-check` and `openrac-disc-compare-check` on a PC and run:

```sh
openrac-disc-setup-check rac2-ntsc /path/to/SCUS_972.68.iso build/rac2-native
python3 extractor/extract.py port /path/to/SCUS_972.68.iso build/rac2-ref/port/ntsc
openrac-disc-compare-check rac2-ntsc build/rac2-native/port/ntsc build/rac2-ref/port/ntsc
```

One run on a Switch so far (handheld, raised clocks): setup prepared all 31 scenes in about seven minutes,
and the first level ran through to the flight after it. Later levels, saving, docked play, frame rate
and movies still need hardware testing.

## Build and open the launcher

From `port/`, with devkitPro's Switch toolchain installed:

```sh
pacman -S --needed switch-sdl2 switch-mesa deko3d
cmake -B build-switch \
  -DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/Switch.cmake \
  -DSWITCH=ON -DOPENRAC_PORT_WINDOW=ON -DOPENRAC_GAME_IDS=rac1-pal \
  -DOPENRAC_VULKAN=OFF -DOPENRAC_ENHANCED_RENDERING=OFF
cmake --build build-switch --target openrac-launcher_nro openrac-rac1-pal_nro -j8
```

`-DOPENRAC_GAME_IDS="rac1-pal;rac2-ntsc"` builds both games in one folder. Copy
`build-switch/OpenRAC-NX.nro` and the games' NROs to the locations above and open OpenRAC-NX in
Homebrew Menu. The launcher opens even before disc files are copied.
Use the NRO output; an ELF alone is not a Homebrew Menu application.

The game draws with deko3d, the Switch's own GPU API (`renderer/dkgl`, its shaders
precompiled in `renderer/dkgl/pack`). `-DOPENRAC_SWITCH_DEKO3D=OFF` builds the OpenGL
(Mesa) renderer instead, as `openrac-rac1-pal-opengl.nro`.

Compilation and packaging have been checked, and basic gameplay has been
reported working on a Switch. Broader testing of display, controller behavior,
movie audio and complete playthroughs is still needed.
