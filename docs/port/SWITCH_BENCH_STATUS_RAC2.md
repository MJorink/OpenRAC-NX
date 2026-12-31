# Switch performance: Going Commando, where it stands

How to work: [SWITCH_BENCH.md](SWITCH_BENCH.md). Keep this under 80 lines. Ratchet & Clank's page, with what was
tried in the renderer both games share: [SWITCH_BENCH_STATUS.md](SWITCH_BENCH_STATUS.md) (read it before renderer work).
## Next step
1. The GPU at 7200-7900 (56-57 fps) and 9364 (56): effect quads (smoke over smoke), then ties and mobys. Not memory: at 1600 MHz the quads take as
   long, at 384 MHz GPU 12.4 for 14.2 ms. In a shader an interpolation or division costs about four plain instructions: count those first
   (`tools/uam-print`). Cutting the quads to what shows (`tools/quad-cut-pixels.patch`) changes pictures: the player's choice.
2. Ticks 8148-8320 (54 fps): the game thread, ticks of 12 ms, a flat profile. `malloc` and `free` are 5-7% of it: `OPENRAC_PC_STACKS` with
   `tools/callers.py` says who calls them.
3. GPU vertices: "mobys effects" takes 3-4 ms with hardly a fragment at ticks 4492 and 5932-5962.
4. Small, on the game thread: `SleepingMobys::tick` 0.28 ms (three map lookups a moby); the layer blend `func_L00_00316F60` 3%; `func_00283248` (atan2) 1-2%.

## The route
`aranos`: level 0, the player's, 2026-12-31, 12098 ticks (202 s of play; about 290 s a run at stock).
- It repeats: `bench verify aranos --clocks stock` was identical over 802 points to the recording at raised clocks.
- The longest swap (1.4 s raised, 2.1 s in the stock run) is most likely the scene the player skips with Start at tick
  12026, near the end: the hero is elsewhere right after it. It counts in max, sd and fps; do not chase it.
- Quick comparisons: `--env OPENRAC_CONTROL_FRAMES=2100`, about 90 s a run. `smoke-aranos` (15 s, by hand) checks a build.

## Baseline
Handheld, stock, the whole route, one run each (the last three: two), folders in `temp-logs/bench`.

| | `*-hides6-full` | `*-merge-full` | `*-far-full` (v0.5.0) | `*-effects-full` | `*-flat-full` | `*-flatquad-full` |
|---|---|---|---|---|---|---|
| fps | 56.34 | 57.56 | 58.10 | 58.43 | 58.59-58.63 | 58.71-58.76 |
| even | 87.6% | 92.2% | 92.7% | 94.0% | 95.1% | 95.3% |
| p95 / p99 | 19.6 / 33.5 | 17.9 / 32.7 | 17.7 / 31.2 | 17.5 / 31.1 | 17.4 / 26.8 | 17.4 / 22.0 |
| over 1.25 | 509 | 320 | 236 | 173 | 142 | 118-128 |
| over 2 | 121 | 90 | 58 | 65 | 40 | 23-28 |
| tick avg / p95 | 10.2 / 16.7 | 9.4 / 15.5 | 9.2 / 14.4 | 8.7 / 12.7 | 7.1 / 10.5 | 7.3 / 10.9 |
| gpu avg / worst window | 11.3 / 19.3 | 11.2 / 17.1 | 11.1 / 16.4 | 11.2 / 16.8 | 11.2 / 16.8 | 11.0 / 16.0 |

Slowest stretches now (`tools/stretch.py RUN.log`: by 300 ticks): 8100 53.6-54.2 fps, 7800 56, 9300 56, 7500 56.4, 7200 57.0; 3000 is 60.0.
A run with `OPENRAC_PC_SAMPLES` leaves its samples on the card: fetch `/switch/openrac/pc-samples.txt` before the next one. By window:
`tools/win.py NAMES.nm pc-samples.txt window` (`window` is the game thread, `render` the worker, `pool`); the names: `nm -C` of the ELF.

## Building
`bench build --game rac2` builds `port/build-switch-rac2` in the `openrac/devkita64-clang` image. `run` and `verify` take the game from the route's
first line. The console has the game set up from its ISO (`data/port/ntsc`).
A change to `guest.h`, `libraries.tsv` or the flags of the game's C rebuilds 4100 files (11-18 min: the console falls asleep meanwhile); `ps2float.h` or `guest_hot.h` 9 (40 s).
Another NRO: `temp-logs/bench/tools/bench_nro.py NRO run ...`; `temp-logs/bench/nro/flatquad.nro` is the one to compare with.
`bench build ... | tail` hides a failed build: use `set -o pipefail`, or `verify` runs the old one.

## Pictures
`tools/shots2.py` every 60 ticks, `OPENRAC_CONTROL_FRAMES:3500`. Shiny metal (some pictures of 2100-3840, 5340, 5520) comes out in one of two ways
from run to run, in v0.5.0 too, tens of thousands of pixels: run a build again before you blame a change. The rest is identical.

## Tried
- Kept: effect quads of one colour (nearly all) by a shorter shader on deko3d (`FLAT_QUAD` in `dk_pack.py`, `OPENRAC_DK_TWINS_OFF=4` without): 60 -> 40
  instructions a pixel; 7500-7800 54.4 -> 56.4 fps. 2 pixels in 1 of 91 pictures change by one step. The pack's key is a hash of the shader's
  source text: not even a comment in `effect_quad.frag` can change without packing it again.
- Kept: game memory at its own addresses in 4 GB (`runtime/memory.cpp`), no compare an access: tick 8.7 -> 7.1 ms, the program 7 MB smaller.
- Kept: the last tick's effect corners only for a frame between ticks, and the world's camera without the mobys: tick 9.2 -> 8.7 ms.
- Kept: where the large terrain fragments in view have under 2000 triangles, the smaller ones hide too (`kLeastFar`): the ship seen from outside, the
  first 300 ticks 54.2 -> 59.5 fps ("ties solid" 8.1 -> 3.4 ms, the worker +2.4 ms there); the whole route the same (58.03 -> 58.10). Indoors they hide nothing more.
- Taken out: three frames in flight (`kSlots` 3): 58.03 -> 58.14 fps, inside the spread, for 48 MB and possibly later input.
- Kept: the ties and shrubs behind the terrain are not drawn (`scene/occlusion_depth.cpp`, `OPENRAC_TERRAIN_HIDES=0` without: 51.7 -> 56.3 fps
  with the next one, gpu worst 26.2 -> 19.3 ms): 92% of the ties' vertices in view at ticks 900-1500. A 256x144 depth buffer, drawn by the worker
  and the pool's helper. 11 pixels in 3 of 79 pictures change (cracks narrower than a cell). Not for Ratchet & Clank: no gain (its baked grid).
  Traps: a scene is made on the 1 MB stack; GCC loses a write to `(c ? a : b)[i]` of vectors, so run the test with GCC (`nix shell nixpkgs#gcc`).
  To tune it on the PC: `temp-logs/bench/occ` (the console's terrain, cameras and boxes; `go.sh`, `scan.sh`).
- Kept: the mixer runs voice after voice over a block of frames, not every voice a frame (`Mixer::mix(span)`; the same samples, tests/audio/mixer.cpp):
  sound 1.26 -> about 0.5 ms a tick at 8150, 57.5 -> 58.0 fps, over 1.25 330 -> 246.
- Kept: of the ties a moving light reaches, only those in view and not behind the terrain are lit; the rest wait (`light_waiting_ties`): the
  worker's job at 8150-8320 about 16 -> 11 ms a picture, that stretch 41.8 -> 43.2 fps, the whole route the same. Not where a level has a baked grid.
- Kept: the visible terrain fragments' opaque triangles as one stream, a draw a material (`merge_terrain`, `OPENRAC_TERRAIN_MERGE=0` without):
  2900 -> 450 draws at the start, 57.2 -> 57.6 fps, even 89.9 -> 92.2%; Novalis records 8.4 -> 7.7 ms. 29 pixels in 13 of 94 pictures change.
- Kept: a tie's directional light, places and normals are kept while it stays (`TieRelightKept`), and the ties and shrubs a point light
  reaches are lit on the worker and the pool's helper together (56.3 -> 57.2 fps). `move_scenery` passes over what rests as loaded.
- Kept: the game's vector and matrix functions in lanes (`host/vector_math.c`; 50.8 -> 51.7 fps, tick 12.4 -> 11.4 ms). A host version of
  a game function must leave the game stack as the C does: without its locals' last values the path differed from tick 10710 on.
- Kept: `moby_pose_joints_into`: the game asks for a few joints at a time (`func_002A3F10`); only those and their parents are posed.
- `openrac_guest_program_changed` in `level.c`: without it no global's address is kept. The constants' guard belongs in `openrac_ps2_*_any`, not `_ee`.
- Kept: `relight_tie` four slots at a time (the worker, while a point light changes near ties). A double sum absorbs an operand that a
  float sum cut toward zero does not: `add4` drops it first.
- Kept: CollLine's and CollSphere's loop over a moby's points in vector lanes (`openrac/ps2points.h`, called from the
  decompilation's C by `decomp-patches/0002`: no override of the whole function needed; short: 35.9 -> 46.5 fps).
- Kept: the EE's floats inline in the translated C (`OPENRAC_PS2_FLOAT_INLINE`; short: 31.0 -> 34.2 fps, p95 89 -> 76 ms).
