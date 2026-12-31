# Switch performance: Going Commando, where it stands

How to work: [SWITCH_BENCH.md](SWITCH_BENCH.md). Keep this under 80 lines. Ratchet & Clank's page, with what was
tried in the renderer both games share: [SWITCH_BENCH_STATUS.md](SWITCH_BENCH_STATUS.md) (read it before renderer work).
## Next step
1. CollLine (`func_002761F8`), still the most of the game thread in the heavy stretch (below): `game_rot_002761F8_hc1` turns
   a collision vertex with 9 products and 6 sums one at a time, its values going between the float and integer registers.
   Do three lanes at once (NEON), bit for bit as `openrac/ps2float.h`; its caller's loop over a moby's vertices with it.
   That takes an override of the whole function (`hand/overrides.tsv`; its C is a candidate of the decompilation) in
   rac2-ntsc, and the same or a reason in `parity.tsv` for rac2-ntsc2 and rac2-pal. Then `func_00277258`.
2. The stretch at tick 8100 (the worst of the route) has no profile yet: only the first 35 s have.
3. Then recording on the worker (6.7 ms) and the GPU (windows of up to 26.8 ms at stock).

## The route
`aranos`: level 0, the player's, 2026-12-31, 12098 ticks (202 s of play; about 290 s a run at stock).
- It repeats: `bench verify aranos --clocks stock` was identical over 802 points to the recording at raised clocks.
- The longest swap (1.4 s raised, 2.1 s in the stock run) is most likely the scene the player skips with Start at tick
  12026, near the end: the hero is elsewhere right after it. It counts in max, sd and fps; do not chase it.
- Quick comparisons: `--env OPENRAC_CONTROL_FRAMES=2100`, about 90 s a run. `smoke-aranos` (15 s, by hand) checks a build.

## Baseline
Handheld, folders in `temp-logs/bench`, one run each. Stock now: adaa6be6f, `*-hot2-full`; before: caf13a368, `*-baseline`.
Raised is the recording itself (`*-record`, caf13a368), without GPU timing. All with the uncommitted launcher work.

| | aranos raised (before) | aranos stock before | aranos stock now |
|---|---|---|---|
| fps | 54.57 | 26.50 | 31.39 |
| even | 68.3% | 45.3% | 53.5% |
| p95 / p99 | 21.5 / 66.4 | 92.0 / 113.7 | 80.8 / 100.3 |
| over 1.25 | 625 | 2699 | 2562 |
| over 2 | 306 | 2185 | 1927 |
| tick avg / p95 | 13.7 / 41.3 | 35.0 / 89.9 | 30.1 / 86.4 |
| record avg | 4.6 | 6.7 | 6.7 |
| gpu avg / worst window | - | 14.3 / 24.7 | 14.1 / 26.8 |

Worst stretches by tick, stock now: 8100 (88 uneven swaps), 9900 (80), 2700 (79), 3000 (78), 7200 (72).
Short (first 2100 ticks), three runs: 30.7-31.2 fps before, 35.7-36.4 now (`*-short-base`, `*-short-hot2`).

## The game thread at stock
Samples of the first heavy stretch (`*-pcs-hot`, windows 3 and 4), % of wall time: `game_rot_002761F8_hc1` 9.7, `func_002761F8`
8.1, `func_00277258` 4.9, waits about 20, then nothing over 3 (`ps2::lanes::transform` 2.5, `openrac_site_data` 1.6).
Tick phases before the changes (`*-phases`): game code 7.3-17.5 ms a tick, capture 1.3-1.8, prepare 0.8-1.2, audio 0.6-1.4.

## Building
`bench build --game rac2` builds `port/build-switch-rac2` in the `openrac/devkita64-clang` image. `run` and `verify` take the
game from the route's first line. The console has the game set up from its ISO (`data/port/ntsc`).

A change to `guest.h` or to the flags of the game's C rebuilds 4100 files (11 min); `ps2float.h` or `guest_hot.h` 9 (40 s).
Another NRO: `temp-logs/bench/tools/bench_nro.py NRO run ...`; `temp-logs/bench/nro/hot2.nro` is adaa6be6f, the one to compare with.

## Pictures
`tools/shots2.py` every 60 ticks, short: of 56, the ones at 2100-2220, 2520-3000, 3180, 3240 and 3420 differ between runs of one
build (what is inside the glass tubes). Only the others can show that a change left the pictures alone.

## Tried
- Kept: the EE's floats inline in the translated C (`OPENRAC_PS2_FLOAT_INLINE`; short: 31.0 -> 34.2 fps, p95 89 -> 76 ms).
- Kept: the game stack and scratchpad reached inline in the files with those floats, and their frames (`guest_hot.h`; 34.2 -> 35.9).
- The constants' guard belongs in `openrac_ps2_*_any`: in `_ee` it changed how rac1's `collision.c` is inlined (compare its code).
