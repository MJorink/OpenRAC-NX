# Switch performance: Going Commando, where it stands

**Measured on v0.5.1. Launcher v1.3.0's renderer (Polaris) replaced what most of this tuned: see the top of
[SWITCH_BENCH_STATUS.md](SWITCH_BENCH_STATUS.md) before using a number below.**
How to work: [SWITCH_BENCH.md](SWITCH_BENCH.md). Keep this under 80 lines. Ratchet & Clank's page, with what was
tried in the renderer both games share: [SWITCH_BENCH_STATUS.md](SWITCH_BENCH_STATUS.md) (read it before renderer work).
## Next step
1. The GPU at 7200-7900 (57.4-58.4 fps; 15.1 ms, of it 11-12 smoke at 7380-7620): effect quads, then ties and mobys. A smoke pixel costs its shader's
   instructions and its texel, nothing else (see Tried): fewer of either is the only way on. Not by cutting the quads (`tools/quad-cut-pixels-v2.patch`: no gain here): the player said no.
2. 7740-7870 and 9300-9400 (58.6 fps): GPU and recording (9 ms, p95 12-13) together. Ticks 8148-8320 (now 59.2): a chain of worker and game thread. The worker's
   largest after the terrain: `draw_layer`, `draw_visible_layer` (cache misses), `hidden`, dkgl's `prepare_draw`. The pool's helper was idle 70-85% of the time before `hide_ahead`.
   Where time is not short, the picture is drawn part way between ticks (`alpha` 0.7-1, wobbling): slightly uneven motion that no swap time shows; not looked into.
3. GPU vertices: "mobys effects" takes 3-4 ms with hardly a fragment at ticks 4492 and 5932-5962.
4. Small, on the game thread: `SleepingMobys::tick` 0.28 ms (three map lookups a moby); the layer blend `func_L00_00316F60` 3%; `func_00283248` (atan2) 1-2%.

## The route
`aranos`: level 0, the player's, 2026-12-31, 12098 ticks (202 s of play; about 290 s a run at stock).
- It repeats: `bench verify aranos --clocks stock` was identical over 802 points to the recording at raised clocks.
- The longest swap (1.4 s raised, 2.1 s in the stock run) is most likely the scene the player skips with Start at tick
  12026, near the end: the hero is elsewhere right after it. It counts in max, sd and fps; do not chase it.
- Quick comparisons: `--env OPENRAC_CONTROL_FRAMES=2100`, about 90 s a run. `smoke-aranos` (15 s, by hand) checks a build.

## Baseline
Handheld, stock, the whole route, one run each (from `flat` on: two), folders in `temp-logs/bench`.

| | `*-far-full` (v0.5.0) | `*-effects-full` | `*-flat-full` | `*-flatquad-full` | `*-fetch-full` | `*-facing-full` | `*-ahead`, `*-ahead-b` |
|---|---|---|---|---|---|---|---|
| fps | 58.10 | 58.43 | 58.59-58.63 | 58.71-58.76 | 58.85-58.88 | 58.91-58.95 | 59.03 (now 59.04) |
| even | 92.7% | 94.0% | 95.1% | 95.3% | 96.0% | 96.0-96.3% | 96.8-96.9% |
| p95 / p99 | 17.7 / 31.2 | 17.5 / 31.1 | 17.4 / 26.8 | 17.4 / 22.0 | 17.3 / 19.2 | 17.3 / 18.8 | 17.2 / 18.3 |
| over 1.25 | 236 | 173 | 142 | 118-128 | 97-100 | 80-86 | 60-63 (now 52, `*-steady-on`) |
| over 2 | 58 | 65 | 40 | 23-28 | 35 (*) | 19 | 18-19 (*) |
| tick avg / p95 | 9.2 / 14.4 | 8.7 / 12.7 | 7.1 / 10.5 | 7.3 / 10.9 | 7.8 / 11.0 | 7.5-7.8 / 10.9 | 7.7 / 10.7 |
| gpu avg / worst window | 11.1 / 16.4 | 11.2 / 16.8 | 11.2 / 16.8 | 11.0 / 16.0 | 11.1 / 16.2 | 10.9 / 15.5 | 10.6 / 15.2 |

(*) One skipped picture is 33.3 ms, on the line: most of these are 33.4-34. Slowest stretches now (`tools/stretch.py RUN.log`: by 300 ticks): 7800 57.4 fps, 7500 58.1, 7200 58.3, 9300 58.6, 8100 59.2. Recording: 7.5 ms, p95 9.9-10.0 (`*-uniforms`, `-b`; 7.7, 10.2 with `ahead`; 8.7, 11.4 before).
A run with `OPENRAC_PC_SAMPLES` leaves its samples on the card: fetch `/switch/openrac/pc-samples.txt` before the next one. By window:
`tools/win.py NAMES.nm pc-samples.txt window` (`window` is the game thread, `render` the worker, `pool`); the names: `nm -C` of the ELF.

## Building
`bench build --game rac2` builds `port/build-switch-rac2` in the `openrac/devkita64-clang` image. `run` and `verify` take the game from the route's
first line. The console has the game set up from its ISO (`data/port/ntsc`).
A change to `guest.h`, `libraries.tsv` or the flags of the game's C rebuilds 4100 files (11-18 min: the console falls asleep meanwhile); `ps2float.h` or `guest_hot.h` 9 (40 s).
Another NRO: `temp-logs/bench/tools/bench_nro.py NRO run ...`; `temp-logs/bench/nro/glyphs.nro` (`rac1-glyphs.nro`) is the one to compare with. `tools/try.sh NAME GAME ROUTE` builds, keeps the NRO and runs; `tools/passwin.py` gives the GPU passes of heavy windows.
`bench build ... | tail` hides a failed build: use `set -o pipefail`, or `verify` runs the old one.

## Pictures
`tools/shots2.py` every 60 ticks, `OPENRAC_CONTROL_FRAMES:3500`. Shiny metal (some pictures of 2100-3840, 5340, 5520) comes out in one of two ways
from run to run, in v0.5.0 too, tens of thousands of pixels: run a build again before you blame a change. The rest is identical.

## Tried
- Kept: what the terrain hides is worked out by the pool's helper while the worker records the last picture (`LevelScene::hide_ahead`): recording 8.7 -> 7.7 ms,
  8100-8400 57.4 -> 59.2 fps. Used only when camera and visibility match bit for bit, so mostly where time is short (`alpha` 1). Trap: the game thread and
  the pool's threads round toward zero, the worker to the nearest: the same sum has other last bits (`NearestRounding`).
- Kept: `OcclusionDepth::hidden` four corners at a time (recording 7.74 -> 7.52 ms), a uniform array in one go (`uniform_4fv`: -> 7.46); no fewer uneven swaps.
- Kept: the finished picture goes straight to the screen, one copy for two (`settle_window`, both games): gpu 10.9 -> 10.5 ms, over 1.25 80-86 -> 73.
- Kept: the 2D path and the particles captured before the wait for the worker (`prepare_frame`): 8100-8400 53.9 -> 55.3 fps. With `OcclusionDepth::add`
  without a test a cell and the groups prefetched (`fetch_group`): recording 9.4 -> 8.9 ms, 55.3 -> 56.4 fps.
- Kept: effect quads of one colour (nearly all) by a shorter shader on deko3d (`FLAT_QUAD` in `dk_pack.py`, `OPENRAC_DK_TWINS_OFF=4` without): 60 -> 40
  instructions a pixel; 7500-7800 54.4 -> 56.4 fps. 2 pixels in 1 of 91 pictures change by one step. The pack's key is a hash of the shader's
  source text: not even a comment in `effect_quad.frag` can change without packing it again.
- Kept: game memory at its own addresses in 4 GB (`runtime/memory.cpp`), no compare an access: tick 8.7 -> 7.1 ms, the program 7 MB smaller.
- Kept: where the large terrain fragments in view have under 2000 triangles, the smaller ones hide too (`kLeastFar`): the ship seen from outside, the
  first 300 ticks 54.2 -> 59.5 fps ("ties solid" 8.1 -> 3.4 ms, the worker +2.4 ms there); the whole route the same (58.03 -> 58.10). Indoors they hide nothing more.
- Kept: those stages in 25-38 instructions for 43: limits at 1, one texture where no pair run is drawn, no division by W where the quad faces the
  camera (`FLAT_KINDS`; 7500-7800 56.6 -> 57.7 fps, Veldin's smoke 56.7 -> 60.1). 618 pixels in 74 of 255 pictures change, by 2 steps at most.
- A smoke pixel's cost (`tools/quad-turns-test.patch`, `quadturns.py`: variants take turns by frame): 5.70 ms; not blended, no discard, early depth
  test 5.64-5.69; texture alone 3.73, constant colour 2.47. `floor()`s as additions: no gain. Added light needs its own `floor()`, or is 8 steps off.
- Taken out: three frames in flight (`kSlots` 3): 58.03 -> 58.14 fps, inside the spread, for 48 MB and possibly later input.
- Kept: the ties and shrubs behind the terrain are not drawn (`scene/occlusion_depth.cpp`, `OPENRAC_TERRAIN_HIDES=0` without: 51.7 -> 56.3 fps
  with the next one, gpu worst 26.2 -> 19.3 ms): 92% of the ties' vertices in view at ticks 900-1500. A 256x144 depth buffer, drawn by the worker
  and the pool's helper. 11 pixels in 3 of 79 pictures change (cracks narrower than a cell). Not for Ratchet & Clank: no gain (its baked grid).
  Traps: a scene is made on the 1 MB stack; GCC loses a write to `(c ? a : b)[i]` of vectors, so run the test with GCC (`nix shell nixpkgs#gcc`). Tuned on the PC in `temp-logs/bench/occ`.
- Kept: the visible terrain fragments' opaque triangles as one stream, a draw a material (`merge_terrain`, `OPENRAC_TERRAIN_MERGE=0` without):
  2900 -> 450 draws at the start, 57.2 -> 57.6 fps, even 89.9 -> 92.2%; Novalis records 8.4 -> 7.7 ms. 29 pixels in 13 of 94 pictures change.
- Kept: a tie's directional light, places and normals are kept while it stays (`TieRelightKept`), and the ties and shrubs a point light
  reaches are lit on the worker and the pool's helper together (56.3 -> 57.2 fps). `move_scenery` passes over what rests as loaded.
- Kept: the game's vector and matrix functions in lanes (`host/vector_math.c`; 50.8 -> 51.7 fps, tick 12.4 -> 11.4 ms). A host version of
  a game function must leave the game stack as the C does: without its locals' last values the path differed from tick 10710 on.
- `openrac_guest_program_changed` in `level.c`: without it no global's address is kept. The constants' guard belongs in `openrac_ps2_*_any`, not `_ee`.
- `relight_tie` in lanes: a double sum absorbs an operand that a float sum cut toward zero does not: `add4` drops it first.
