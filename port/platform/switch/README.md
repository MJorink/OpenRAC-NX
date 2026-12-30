# OpenRAC on Switch: experimental renderer build

This page describes Ratchet & Clank 1; [Going Commando](#going-commando) has a section below on
what differs.

For cloning the public Switch branch, prerequisites, installation and controls,
start with the [OpenRAC-NX README](../../../README.md).

Starting without arguments opens the controller-operated launch menu. L/R moves between the
sections along the top: Play, Settings, Saves, Customize, Setup and About. Settings (Display,
Audio, Gameplay, Controller, Game fixes) and Customize (Artwork, Appearance) open on their page
list: Up/Down picks a page and A or Right opens it. In a page, Up/Down selects a row and
Left/Right or A changes it, and a side panel explains the selected row. B goes back to the page
list, then to Play. Changes persist in `sdmc:/switch/openrac/settings/rac1-pal.ini`. X checks the
installation and save storage, and + exits. Notices show in the bottom bar for a few seconds.
The launcher is graphical and supports touch as well as controller input. In the deko3d build it
is drawn with deko3d too (the picture is drawn on the CPU and copied to the screen by the GPU's
copy engine), so no OpenGL context is opened before the game.
A on the Play page, or ZL, starts the game once disc, assets and writable save
storage checks pass. The Saves tab reports write/close/read-back health and the
number of stored files under `/switch/openrac/memcard/SCES_509.16/`.
B in game is PS2 Cross, A is Circle, X is Triangle and Y is Square.

The **Controller** page adds saved movement/camera deadzones, camera speed,
axis inversion and stick swapping. Select an action and press A to capture a
replacement button; confirm it by releasing it. Left/Right cycles bindings,
X clears one, and the last row restores defaults. Occupied buttons swap
assignments. Plus + Minus together or the touch Cancel button cancels capture.
Menu navigation and the physical L + R + Minus exit chord cannot be remapped.
The launcher was redesigned on 2026-10-29 (dark navy and amber by default; Customize >
Appearance still changes every colour). The upstream logo and the About page remain.
The OpenGL and Vulkan builds show the launcher through OpenGL; the deko3d build through deko3d.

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
The Gameplay page's **Lock-strafe camera** switch disables this extension and
restores the original L2 behavior; it defaults to On and persists between launches.
The Gameplay page's experimental **Field of view** setting ranges from 85% to
120% in 5% steps; 100% preserves the original view. It scales both world-camera
FOV tangents during on-foot gameplay and retains the game's camera zoom changes.
Menus, movies and non-gameplay camera modes use the original projection. Some
game-generated edge effects may still pop into view because their original cull
tests are unchanged; test wider FOV settings on console before relying on them.
It stays out of cutscenes, menus, vehicles and unsupported movement states.

Launcher edits are handed directly to the game in the same process rather than
reloaded from disk at launch; settings also persist through the shared INI file.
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
and generates an L2-only variant using the compact guest-memory accessors.

On the Play tab, with valid disc files, Y starts a headless boot test capped at 300 game frames.
It stops earlier if it reaches an untranslated function. This is a diagnostic,
not gameplay: no game picture is drawn. Hold L + R + Minus to exit at a game
frame boundary. Its session log is `data/openrac-rac1-pal.log` on the SD card.

**Experimental: basic gameplay has been reported working on a Switch.** The renderer, audio, input and
compact guest-memory implementations compile and link, and the compact address
translation passes PC tests. Complete playthroughs, movie-audio changes and
the latest strafe tuning still need broader hardware testing. Desktop debug panels are
omitted. Vulkan, enhanced lighting and FSR are disabled. Prefer Homebrew Menu
in full application mode: this loads level models and textures, not just the
small setup dashboard. Hold L + R + Minus to exit at a game frame boundary.
Explicit command-line arguments retain CLI use; `--window` enables rendering.

## First-launch setup on Switch

Copy the NRO and the supported PAL v2.00 ISO into `/switch/openrac/`. Other games' ISOs may be
there too: setup picks this game's by its boot files.
Leave at least 2 GiB extra SD space and launch in full application mode.
Setup starts automatically when level data is missing or preparation was
interrupted. It verifies the ISO's size, boot identity and full SHA-1 against
the known PAL build, extracts the boot files, and creates all 21 scene caches.
The progress screen can be cancelled with +; completed levels are reused.
The Setup tab's A action also prepares, resumes or repairs the data.

The ISO stays in its original location. `data/iso_data/rac1/disc-path.txt`
records its path, used for game sector reads and level overlays. Do not move
or delete it after preparation. No second multi-gigabyte copy is made.

Each `data/port/pal/level_NN/scene.orcache` is written through a partial file,
flushed to SD, checksummed and published before its completion manifest.
A setup-in-progress marker prevents Play during an interrupted installation.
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
/switch/openrac/openrac-rac1-pal.nro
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

`rac2-ntsc` is Going Commando, NTSC-U v1.01 (`SCUS_972.68`), built into an NRO of its own that sits
beside the first game's:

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
- Saves are in `memcard/SCUS_972.68/`, settings in `settings/rac2-ntsc.ini`, and the launcher's
  artwork and appearance in `artwork/rac2-ntsc/` (a SteamGridDB key saved for the first game is used).
- Lock-strafe and Field of view are hooks into the first game's camera, and the disc has one language:
  the Gameplay page leaves those three rows out.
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

## Build and open the dashboard

From `port/`, with devkitPro's Switch toolchain installed:

```sh
pacman -S --needed switch-sdl2 switch-mesa deko3d
cmake -B build-switch \
  -DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/Switch.cmake \
  -DSWITCH=ON -DOPENRAC_PORT_WINDOW=ON -DOPENRAC_GAME_IDS=rac1-pal \
  -DOPENRAC_VULKAN=OFF -DOPENRAC_ENHANCED_RENDERING=OFF
cmake --build build-switch --target openrac-rac1-pal_nro -j8
```

Copy `build-switch/openrac-rac1-pal.nro` to the location above and select it
in Homebrew Menu. The dashboard opens even before disc files are copied.
Use the NRO output; an ELF alone is not a Homebrew Menu application.

The game draws with deko3d, the Switch's own GPU API (`renderer/dkgl`, its shaders
precompiled in `renderer/dkgl/pack`). `-DOPENRAC_SWITCH_DEKO3D=OFF` builds the OpenGL
(Mesa) renderer instead, as `openrac-rac1-pal-opengl.nro`.

Compilation and packaging have been checked, and basic gameplay has been
reported working on a Switch. Broader testing of display, controller behavior,
movie audio and complete playthroughs is still needed.
