# Switch performance: Going Commando, where it stands

How to work: [SWITCH_BENCH.md](SWITCH_BENCH.md). Keep this under 80 lines. Ratchet & Clank's page, with what was
tried in the renderer both games share: [SWITCH_BENCH_STATUS.md](SWITCH_BENCH_STATUS.md) (read it before renderer work).
## Next step
0. The last run crashed (Switch to its home menu, 2026-12-31): first, with sphaira open, `bench clean`, and fetch the crash report from
   `/atmosphere/crash_reports` if there is one. `port/build-switch-rac2` still holds that build: build again before a `run`.
1. Ticks 8148-8300: the game code alone takes most of a frame a tick, so it falls behind (33.5 fps there). Profile it again; before
   the vector functions `func_002761F8` and `func_00277258` (collision) were 8%, `Voice::run` 4%.
2. Ticks 900-1500 (36 fps): the GPU, 25.4 ms, of it the ties 16.7: 13.6 solid (670,000 vertices for 202,000 samples), 3.2 depth first.
   The groups with no visible sample in 120 frames are 7-10 ms of the solid pass: most likely behind the terrain. Unfinished, not measured:
   `temp-logs/bench/tools/terrain-hides-crashes.patch` draws the visible terrain into a 512x288 depth buffer on the render worker and leaves
   out the ties and shrubs whose box is behind it (`OPENRAC_TERRAIN_HIDES=0` without; host test passes, about 1 box in 100,000 wrong, seen
   through a gap narrower than a cell). Its first run (`nro/hides.nro`) crashed, cause unknown. Look first at the 1.7 MB of arrays it puts
   inside `LevelScene` (a stack?), then at its indices. Then: pictures, its cost on the worker, both games' `verify`.
3. Small, on the game thread: `world_drawn` reads every moby to keep a camera; `Profile::read_state`'s list grows without a reserve;
   the layer blend `func_L00_00316F60` 3%; `func_00283248` (atan2) 1-2%. On the worker: `move_scenery` 5-7%.

## The route
`aranos`: level 0, the player's, 2026-12-31, 12098 ticks (202 s of play; about 290 s a run at stock).
- It repeats: `bench verify aranos --clocks stock` was identical over 802 points to the recording at raised clocks.
- The longest swap (1.4 s raised, 2.1 s in the stock run) is most likely the scene the player skips with Start at tick
  12026, near the end: the hero is elsewhere right after it. It counts in max, sd and fps; do not chase it.
- Quick comparisons: `--env OPENRAC_CONTROL_FRAMES=2100`, about 90 s a run. `smoke-aranos` (15 s, by hand) checks a build.

## Baseline
Handheld, stock, the whole route, one run each, folders in `temp-logs/bench`.

| | `*-hot2-full` adaa6be6f | `*-points-full` 8079aec54 | `*-joints-full` | `*-epoch-full` 9ce62d6eb | `*-relight-full` | `*-vectors2-full` |
|---|---|---|---|---|---|---|
| fps | 31.39 | 34.95 | 43.43 | 48.92 | 50.77 | 51.71 |
| even | 53.5% | 59.0% | 65.3% | 68.8% | 72.5% | 72.0% |
| p95 / p99 | 80.8 / 100.3 | 76.2 / 92.1 | 50.0 / 76.0 | 34.3 / 59.0 | 33.9 / 49.3 | 33.5 / 46.4 |
| over 1.25 | 2562 | 2382 | 2162 | 1810 | 1543 | 1470 |
| over 2 | 1927 | 1748 | 1269 | 720 | 710 | 580 |
| tick avg / p95 | 30.1 / 86.4 | 26.8 / 82.3 | 16.4 / 38.1 | 13.1 / 21.4 | 12.4 / 20.8 | 11.4 / 20.0 |
| record avg | 6.7 | 6.8 | 6.9 | 7.0 | 7.0 | 7.0 |
| gpu avg / worst window | 14.1 / 26.8 | 14.0 / 26.6 | 14.1 / 26.6 | 14.5 / 26.4 | 14.6 / 26.3 | 14.5 / 26.2 |

Slowest stretches now (`tools/stretch.py RUN.log`: by 300 ticks): 8100 33.5 fps, 1200 36.2, 900 37.2, 3900 42.6, 1800 43.9.
Short (first 2100 ticks), three runs: 46.4-46.6 fps (points), 47.3-47.5 (joints), 47.8-48.0 (epoch).

A run with `OPENRAC_PC_SAMPLES` leaves its samples on the card: fetch `/switch/openrac/pc-samples.txt` before the next one. By window:
`tools/win.py NAMES.nm pc-samples.txt window` (`window` is the game thread, `render` the worker, `pool`); the names: `nm -C` of the ELF.

## Building
`bench build --game rac2` builds `port/build-switch-rac2` in the `openrac/devkita64-clang` image. `run` and `verify` take the
game from the route's first line. The console has the game set up from its ISO (`data/port/ntsc`).

A change to `guest.h`, `libraries.tsv` or the flags of the game's C rebuilds 4100 files (11-18 min: the console falls asleep meanwhile); `ps2float.h` or `guest_hot.h` 9 (40 s).
Another NRO: `temp-logs/bench/tools/bench_nro.py NRO run ...`; `temp-logs/bench/nro/vectors2.nro` is the
one to compare with. `bench build ... | tail` hides a failed build: use `set -o pipefail`, or `verify` runs the old one.

## Pictures
`tools/shots2.py` every 60 ticks, short: of 56, the ones at 2100-2220, 2520-3000, 3180, 3240 and 3420 differ between runs of one
build (what is inside the glass tubes). Only the others can show that a change left the pictures alone.

## Tried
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
