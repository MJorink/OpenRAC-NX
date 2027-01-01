# openrac-rac4-ntsc: Ratchet: Deadlocked, NTSC-U

Deadlocked's NTSC-U disc (`SCUS_974.65`), built by [hostgen](../../trespasser/README.md) from
[games/rac4](../../../games/rac4/decomp). The port plays the campaign alone, in
split screen or online with up to four players, local games, and online matches of up to 24.

```sh
python3 tools/build_port.py rac4-ntsc
port/build/release/openrac-rac4-ntsc --data <data> --window --no-card --skip-movies --stop-on-missing
```

A strict test run: `OPENRAC_STRICT=1 OPENRAC_UNCAPPED=1 OPENRAC_AUDIO_TICKED=1`,
`OPENRAC_PRESS=300:8:10,600:8:10,900:8:10,1200:8:10,1400:40:5,1600:10:5`, `--frames 1800`.
`--debug-dump <path>` writes frame metrics.

## Files

| File | |
|---|---|
| `hostgen.json` | `skip` leaves out `src/pal` (PAL's C, not this disc's), the loader and the compiler's libraries; `returns_64` keeps 64-bit TEX0 values whole |
| `libraries.tsv` | the library calls the port answers |
| `host/ui2d.c`, `draw_state.c`, `textures.c`, `screen.c` | the 2D layer and the frame, handed to the frame recorder ([FRAME_RECORDER.md](../../../docs/port/FRAME_RECORDER.md)): no display list is sent or read, and a recording is drawn in the order it was made |
| `profile.cpp` | what the front end reads each frame: camera, lens, fog, the live mobys with their skins, bangles and missions' classes, lights, and where the level's instances are |
| `host/render.c`, `render.h` | the world's passes, handed to the native renderers; what MobyProc also does for the game (its drawn flags, wider in a wide picture); particles and strips |
| `host/wide_view.c` | the draw callbacks' lists and the view tests, opened as wide as the picture and the field of view, and the 2D marks on points of the world, placed by the field of view |
| `host/views.c`, `views.h` | the split screen: where each player's view lies, one above the other or side by side |
| `host/snow.c` | snow, dust and embers in one ordered weather batch per view |
| `host/render_panel.c` | screens in a scene, drawn into a texture (`common/lib/render_panel.h`) |
| `host/coll_line.c` | the line query's bound (`common/lib/coll_line.c`) |
| `draw_distance_places.tsv` | the places of mobys kept in store, which the draw distance setting leaves hidden; no campaign tie is hidden by its distance, so there is no list of classes |
| `host/water_plane.c` | the open water of 31 levels (`common/lib/water_plane.c`) |
| `host/entry.c`, `heap.c`, `dma.c`, `wad.c`, `trig.c` | startup, memory, the two hardware sends (nothing), the WAD decompressor and VU0 sine (shared bodies in `common/lib/`) |
| `host/program.c` | which program is loaded, and the relocation of what it replaces |
| `host/vu0_programs.c` | the resident VU0 programs as functions |
| `host/pad.c` | the older libpad API over the shared pad: port lifetime, digital/analog modes, the 32-byte buffer; slot 0 only, no motors |
| `host/sound.c` | the synchronous 989snd command at `0x00158A30`, answered by the native sound service with no IOP wait |
| `host/movie.c` | the movie entry at `0x004EEEB0`, played by the shared player (so `--skip-movies` works) |

## Builds without the disc

`asm_interface.json` (and [rac4-pal's](../rac4-pal/asm_interface.json)) keeps the arguments that the disc's code shows a
function takes and its C does not name, so that a build without the disc, as the released ones are, hands them on too.
After a new decompilation pin, a change to the tables or to hostgen.json's `"asm"`, write both again, each with its
disc; hostgen stops when one is out of date:

```sh
python3 port/trespasser/translate.py --game port/game/rac4-ntsc/hostgen.json \
    --source games/rac4/decomp --out <work> --retail-image <iso> \
    --asm-interface-out port/game/rac4-ntsc/asm_interface.json
```

## Native boundaries

- Memory card: every call of the library (`0x00139EC8` to `0x0013AD98`) uses the shared card service. Binding only `sceMcInit` leaves the card state at `0x00171B0C` stuck at 0.
- `sceSifLoadModuleBuffer` (`0x0012CBC0`) uses the native service, not the IOP loader.
- The 24 module records at `0x003D7EB8` (id, pre-load, post-load, cleanup callbacks) give 14
  hostgen roots; module 5's post-load (`0x00460138`) starts the pad.
- The front end's loop (`0x00157C58` into `0x00437EB0`) runs until the word at `0x0021EDBC` changes.
  Its seven nine-slot method tables (`0x003D35D8` to `0x003D3768`, slots at base + 8) and the
  helper at `0x003D37A0` are rooted (52 methods), with `0x0050E2A8`, which the catalogue lacks.
- Splash and card state: `0x0021E1F0`, its timer `0x0021E1F4`, the startup gate `0x0021E1EC`.

## The decompilation's view and the level programs

- hostgen reads rac4-decomp through [rac4_view.py](../../trespasser/translator/csource/rac4_view.py): its
  `src/overlays` as `src/levels`, and frontbin, the front end's own program, as level 99.
- The disc has 47 level programs, 14 of them different: the split-screen numbers 21 to 35 are the
  story levels' programs again, and 42 to 74 are level 41's. `host/program.c` tells them apart by
  their entry and says which one is loaded.
- `tables/` (wrappers split by what they call, calls and globals that differ between a function's copies) is written by
  [copy_tables_rac4.py](../../trespasser/translator/links/copy_tables_rac4.py) from the program dumps in the
  decompilation's `baserom/us`. Write it again after the catalogue changes.
- The define `vu0_resize`: `src/game/0044EC80.c` calls that name in a branch nothing takes (every caller passes a length
  of 1), and the decompilation's headers do not have it.
- `vu0_state: program` is the one setting rac3 does not have. Up Your Arsenal's C keeps each vector
  value inside one inline statement, which hostgen writes as C on locals. Deadlocked's compiler has
  vector registers as C variables: `include/vu0_reg.h` declares `$vf0`, `$vf15`, `$vf21` and the
  accumulator as global register variables, helpers pin results to `$vf27` to `$vf29`, and one
  statement reads what an earlier one left. With the setting those registers are the runtime's
  `openrac_vu0`, the state rac3's translated assembly already uses; nothing is emulated beyond the
  values, and the resident VU0 programs are plain functions in `host/vu0_programs.c`.

ctest `rac4_profile`, `rac4_render` and `water_plane` test the world's hand-over (no disc).
ctest `rac4_io` tests the pad and sound adapters with mock devices (no disc). Changing a startup
state word is not a fix for a missing input service.
