# Switch performance: Going Commando, where it stands

How to work: [SWITCH_BENCH.md](SWITCH_BENCH.md). Keep this under 80 lines. Ratchet & Clank's page, with what was
tried in the renderer both games share: [SWITCH_BENCH_STATUS.md](SWITCH_BENCH_STATUS.md) (read it before renderer work).
## Next step
1. The later stretches have no single hot spot (profile below). The largest group is the animation: `lanes::transform`,
   `lanes::rotation`, `evaluate_keys_into` and scene's `evaluate...`, 15-20% together. First find who asks for it (the
   game's own joints, or the capture for drawing) and whether one pose is computed more than once a tick.
2. The port's own overhead on the game thread: `openrac_site_data`, `openrac_relocate_data`, `openrac_guest_function` and
   `openrac_guest_offset_far` 7-9%, `malloc`, `free` and `mutexUnlock` 4-6%.
3. Then recording on the worker (6.8 ms) and the GPU (windows of up to 26.6 ms at stock).

## The route
`aranos`: level 0, the player's, 2026-12-31, 12098 ticks (202 s of play; about 290 s a run at stock).
- It repeats: `bench verify aranos --clocks stock` was identical over 802 points to the recording at raised clocks.
- The longest swap (1.4 s raised, 2.1 s in the stock run) is most likely the scene the player skips with Start at tick
  12026, near the end: the hero is elsewhere right after it. It counts in max, sd and fps; do not chase it.
- Quick comparisons: `--env OPENRAC_CONTROL_FRAMES=2100`, about 90 s a run. `smoke-aranos` (15 s, by hand) checks a build.

## Baseline
Handheld, folders in `temp-logs/bench`, one run each. Stock now: `*-points-full`; before: adaa6be6f, `*-hot2-full`.
Raised is the recording itself (`*-record`, caf13a368, older than both), without GPU timing.

| | aranos raised (old) | aranos stock before | aranos stock now |
|---|---|---|---|
| fps | 54.57 | 31.39 | 34.95 |
| even | 68.3% | 53.5% | 59.0% |
| p95 / p99 | 21.5 / 66.4 | 80.8 / 100.3 | 76.2 / 92.1 |
| over 1.25 | 625 | 2562 | 2382 |
| over 2 | 306 | 1927 | 1748 |
| tick avg / p95 | 13.7 / 41.3 | 30.1 / 86.4 | 26.8 / 82.3 |
| record avg | 4.6 | 6.7 | 6.8 |
| gpu avg / worst window | - | 14.1 / 26.8 | 14.0 / 26.6 |

Worst stretches by tick, stock now: 8100 (89 uneven swaps), 9900, 9300, 6000 and 2700 (80 each).
Short (first 2100 ticks), three runs: 35.7-36.4 fps before, 46.4-46.6 now (`*-short-hot2`, `*-short-points`).

## The game thread at stock
`*-pcs-points`, a 10 s window each, % of wall time. Control starts in window 3; by the clock, tick 8100 is about window 17.

| window | 5 | 8 | 10 | 13 | 16 | 17 | 20 | 21 |
|---|---|---|---|---|---|---|---|---|
| `lanes::transform` | 3.2 | 6.6 | 4.3 | 10.6 | 8.6 | 7.5 | 10.9 | 8.8 |
| `func_002761F8` (CollLine) | 3.0 | 4.5 | 3.8 | 2.7 | 2.2 | 2.2 | 3.7 | 4.4 |
| `audio::Voice::run` + `at` (on this thread in a bench run) | 3.6 | 6.5 | 9.4 | 4.8 | 2.7 | 2.6 | 3.7 | 6.0 |
| `openrac_site_data` | 1.5 | 2.9 | 3.4 | 2.6 | 2.8 | 2.4 | 2.6 | 2.7 |
| `func_00277258` (CollSphere) | 1.3 | 3.2 | 1.9 | 1.4 | 1.4 | 1.8 | 1.4 | 1.9 |

A run leaves the samples on the card: fetch `/switch/openrac/pc-samples.txt` before the next one. By window:
`tools/win.py nro/points.nm RUN/pc-samples.txt window` (`window` is the game thread, `render` the worker).

## Building
`bench build --game rac2` builds `port/build-switch-rac2` in the `openrac/devkita64-clang` image. `run` and `verify` take the
game from the route's first line. The console has the game set up from its ISO (`data/port/ntsc`).

A change to `guest.h` or to the flags of the game's C rebuilds 4100 files (11 min); `ps2float.h` or `guest_hot.h` 9 (40 s).
Another NRO: `temp-logs/bench/tools/bench_nro.py NRO run ...`; `temp-logs/bench/nro/points.nro` is the build with
the collision points in lanes, the one to compare with (`hot2.nro`: adaa6be6f).

## Pictures
`tools/shots2.py` every 60 ticks, short: of 56, the ones at 2100-2220, 2520-3000, 3180, 3240 and 3420 differ between runs of one
build (what is inside the glass tubes). Only the others can show that a change left the pictures alone.

## Tried
- Kept: CollLine's and CollSphere's loop over a moby's points in vector lanes (`openrac/ps2points.h`, called from the
  decompilation's C by `decomp-patches/0002`: no override of the whole function needed; short: 35.9 -> 46.5 fps).
- Kept: the EE's floats inline in the translated C (`OPENRAC_PS2_FLOAT_INLINE`; short: 31.0 -> 34.2 fps, p95 89 -> 76 ms).
- Kept: the game stack and scratchpad reached inline in the files with those floats, and their frames (`guest_hot.h`; 34.2 -> 35.9).
- The constants' guard belongs in `openrac_ps2_*_any`: in `_ee` it changed how rac1's `collision.c` is inlined (compare its code).
