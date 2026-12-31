# Switch performance: Going Commando, where it stands

How to work: [SWITCH_BENCH.md](SWITCH_BENCH.md). Keep this under 80 lines. Ratchet & Clank's page, with what was
tried in the renderer both games share: [SWITCH_BENCH_STATUS.md](SWITCH_BENCH_STATUS.md) (read it before renderer work).
## Next step
1. Ticks 8148-8320 (47.0 fps), 9300, 3215-3250, 7200-7900: ticks of 14-16 ms and a picture's 17-18, so every second or third picture
   is left out. The profile is flat: collision 6-8%, `Voice::run` 3%, sound in all about 1.2 ms. By `OPENRAC_TICK_PHASES` at 8150-8320: game code 9.6 ms,
   prepare 1.3, capture 2.1, other 0.9; the worker (11 ms) no longer holds it up. At 7200-7900 and 9300 most ticks take 12-15 ms, but every
   5 to 7 one takes 8-10 more: find what those do first.
2. Small, on the game thread: `world_drawn` reads every moby to keep a camera; `Profile::read_state`'s list grows without a reserve;
   the layer blend `func_L00_00316F60` 3%; `func_00283248` (atan2) 1-2%.

## The route
`aranos`: level 0, the player's, 2026-12-31, 12098 ticks (202 s of play; about 290 s a run at stock).
- It repeats: `bench verify aranos --clocks stock` was identical over 802 points to the recording at raised clocks.
- The longest swap (1.4 s raised, 2.1 s in the stock run) is most likely the scene the player skips with Start at tick
  12026, near the end: the hero is elsewhere right after it. It counts in max, sd and fps; do not chase it.
- Quick comparisons: `--env OPENRAC_CONTROL_FRAMES=2100`, about 90 s a run. `smoke-aranos` (15 s, by hand) checks a build.

## Baseline
Handheld, stock, the whole route, one run each, folders in `temp-logs/bench`.

| | `*-relight-full` | `*-vectors2-full` | `*-hides6-full` | `*-shrubs-full` | `*-merge-full` | `*-mixer-full` |
|---|---|---|---|---|---|---|
| fps | 50.77 | 51.71 | 56.34 | 57.22 | 57.56 | 58.03 |
| even | 72.5% | 72.0% | 87.6% | 89.9% | 92.2% | 92.7% |
| p95 / p99 | 33.9 / 49.3 | 33.5 / 46.4 | 19.6 / 33.5 | 18.6 / 32.7 | 17.9 / 32.7 | 17.7 / 31.3 |
| over 1.25 | 1543 | 1470 | 509 | 390 | 320 | 246 |
| over 2 | 710 | 580 | 121 | 88 | 90 | 61 |
| tick avg / p95 | 12.4 / 20.8 | 11.4 / 20.0 | 10.2 / 16.7 | 9.5 / 15.9 | 9.4 / 15.5 | 9.2 / 14.5 |
| record avg | 7.0 | 7.0 | 9.7 | 9.6 | 9.1 | 9.1 |
| gpu avg / worst window | 14.6 / 26.3 | 14.5 / 26.2 | 11.3 / 19.3 | 11.2 / 17.1 | 11.2 / 17.1 | 11.3 / 18.3 |

Slowest stretches now (`tools/stretch.py RUN.log`: by 300 ticks): 8100 47.0 fps, 7500 53.6, 9300 53.8, 0 54.2, 7800 54.3, 7200 54.4, 3000 56.2.
Short (first 2100 ticks), three runs: 46.4-46.6 fps (points), 47.3-47.5 (joints), 47.8-48.0 (epoch). First 1600: 47.7 (`OPENRAC_TERRAIN_HIDES=0`), 58.1 (hides6).

A run with `OPENRAC_PC_SAMPLES` leaves its samples on the card: fetch `/switch/openrac/pc-samples.txt` before the next one. By window:
`tools/win.py NAMES.nm pc-samples.txt window` (`window` is the game thread, `render` the worker, `pool`); the names: `nm -C` of the ELF.

## Building
`bench build --game rac2` builds `port/build-switch-rac2` in the `openrac/devkita64-clang` image. `run` and `verify` take the
game from the route's first line. The console has the game set up from its ISO (`data/port/ntsc`).

A change to `guest.h`, `libraries.tsv` or the flags of the game's C rebuilds 4100 files (11-18 min: the console falls asleep meanwhile); `ps2float.h` or `guest_hot.h` 9 (40 s).
Another NRO: `temp-logs/bench/tools/bench_nro.py NRO run ...`; `temp-logs/bench/nro/mixer.nro` is the
one to compare with. `bench build ... | tail` hides a failed build: use `set -o pipefail`, or `verify` runs the old one.

## Pictures
`tools/shots2.py` every 60 ticks, `OPENRAC_CONTROL_FRAMES:3500`: 79 pictures, two runs of one build are now identical in all of them.

## Tried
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
  2900 -> 450 draws at the start, 57.2 -> 57.6 fps, even 89.9 -> 92.2%; Novalis records 8.4 -> 7.7 ms. 29 pixels in 13 of 94 pictures change
  (surfaces at the same depth). Shiny metal and glass (2100-3240, 3720-3840, 5340, 5520) differ between runs of one build: not a sign of a change.
- Kept: a tie's directional light, places and normals are kept while it stays (`TieRelightKept`), and the ties and shrubs a point light
  reaches are lit on the worker and the pool's helper together (56.3 -> 57.2 fps; ticks 8100-8400 36.7 -> 41.8).
- Kept: `move_scenery` passes over a tie or shrub that rests as loaded, and the terrain's words while they are the same.
- Kept: the game's vector and matrix functions in lanes (`host/vector_math.c`; 50.8 -> 51.7 fps, tick 12.4 -> 11.4 ms). A host version of
  a game function must leave the game stack as the C does: without its locals' last values the path differed from tick 10710 on.
- Kept: `moby_pose_joints_into`: the game asks for a few joints at a time (`func_002A3F10`); only those and their parents are posed.
- Kept: `openrac_guest_program_changed` in `level.c`: without it no global's address is kept from access to access.
- Kept: `relight_tie` four slots at a time (the worker, while a point light changes near ties). A double sum absorbs an operand that a
  float sum cut toward zero does not: `add4` drops it first.
- Kept: CollLine's and CollSphere's loop over a moby's points in vector lanes (`openrac/ps2points.h`, called from the
  decompilation's C by `decomp-patches/0002`: no override of the whole function needed; short: 35.9 -> 46.5 fps).
- Kept: the EE's floats inline in the translated C (`OPENRAC_PS2_FLOAT_INLINE`; short: 31.0 -> 34.2 fps, p95 89 -> 76 ms).
- Kept: the game stack and scratchpad reached inline in the files with those floats, and their frames (`guest_hot.h`; 34.2 -> 35.9).
- The constants' guard belongs in `openrac_ps2_*_any`: in `_ee` it changed how rac1's `collision.c` is inlined (compare its code).
