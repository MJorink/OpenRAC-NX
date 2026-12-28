# Switch performance: where it stands

How to work: [SWITCH_BENCH.md](SWITCH_BENCH.md). Keep this under 80 lines.

## Next step

1. Measure `temp-logs/bench/tools/cutout-pick-and-late-sky.patch`, one half at a time: the moby cutouts' translucent
   pass with only the triangles that read part alpha (it costs 0.7-1.3 ms for about 1.5k samples), and the sky after
   the solid terrain (1.1 ms, 1.9M fragments, drawn first). Built, but never yet run with their conditions right.
2. A new baseline of both routes (below: before this session), and a new game-thread profile.
3. The GPU is still the limit in the heavy stretches: ties solid 3.4 ms, shrubs 3.2, mobys opaque 3.3. A vertex
   costs about 65 ns in mobys, 35 in ties, 22 in shrubs.

## Baseline

2026-12-28, commit 347a0fbd2, handheld: stock three runs each (the range where they differ), raised one each;
folders `*-local-frame` in `temp-logs/bench`.

| | veldin raised | novalis raised | veldin stock | novalis stock |
|---|---|---|---|---|
| fps | 60.01 | 60.00 | 52.81-52.83 | 48.52-48.71 |
| even | 96.7% | 98.5% | 68.2-68.8% | 56.3-57.2% |
| p95 / p99 | 17.4 / 17.8 | 17.2 / 17.6 | 32.5 / 33.6 | 34.4 / 46.4 |
| max ms | 29.0 | 28.6 | 46.9-47.4 | 51.3-66.3 |
| over 1.25 | 9 | 13 | 945-962 | 1331-1344 |
| over 2 | 0 | 0 | 96-113 | 419-453 |
| tick p95 | 4.2 | 7.4 | 19.3-19.5 | 20.1-20.2 |
| record avg | 4.8 | 6.4 | 7.7 | 9.7 |
| gpu avg | 8.0 | 9.0 | 15.5-15.6 | 17.4 |
| gpu worst window | 10.8 | 11.5 | 23.6 | 23.9-24.0 |

(p95, p99: the highest of the three.) `tick` counts from when it was due: at stock it includes lateness.

## The game thread on novalis (stock)

- For quick comparisons: `--env OPENRAC_CONTROL_FRAMES=2100` ends novalis after the first heavy stretch (70 s a
  run). fps there: 46.0-46.1 at the baseline below, 50.6 now.
- Profile there before relocation kept its answers, share of the thread's samples (20% are waits):
  `openrac_relocate_level_data` 3.1%, the poses' `lanes::transform` 2.6 and `evaluate_keys_into` 1.2, `Voice::run`
  2.5, `memcpy` 2.5, `SleepingMobys::tick` 2.2, `openrac_guest_function` 1.8, `openrac_relocate_data` 1.7,
  `openrac_ps2_mul` 1.4 (the matrix-times-vector helpers), `openrac_guest_offset_far` 1.3 (was 5.6).
  The level load is in the first two windows (`sha256_block` is only there): count from window 2.

## Where the GPU's time goes (stock)

- MSAA does nothing in the deko3d renderer: GL_MAX_SAMPLES is 1 (`dkgl_gl.cpp`), so all numbers are at 1 sample.

## Building, a new checkout

`bench build` uses the stock devkitPro image, which lacks Clang: after a change to hostgen or the game's C, run
`temp-logs/bench/tools/dk.sh cmake --build build-switch-dk --target openrac-rac1-pal_nro -j4` (its image, from the
`Dockerfile` beside it, has Clang and Python 3.13). Not during a bench: each repeat launches the built file.
A new checkout: configure `port/build-switch-dk` (Makefiles), both rac1 decomps checked out and patched, the disc
image linked with `OPENRAC_RAC1_PAL_RETAIL_IMAGE`. The scripts for comparing builds: `temp-logs/bench/tools/README.md`.

## Seen, not looked into

- veldin, raised: the same uneven swaps in all runs at ticks 166 (26-29 ms), 330 (26-30) and 5041 (29).
- novalis, raised: the same in all runs at ticks 1074 (25 ms), 2998 (28), 3722 (24), 4898 (24) and 6199 (24).
- Pictures: novalis 750 and 900 (a robot's head) can differ between runs of one build.

## Tried

- Kept, short novalis at stock: a relocated global's address where the code asks (46.1 -> 47.1 fps), functions found
  at code addresses until the program changes (-> 47.6), only the joints a vertex hangs on (-> 48.7), the mobys'
  vertices joined (-> 49.1), no point size or unused clip distances in the shaders (-> 50.0).
- Kept: the fading mobys' draws that no texel can pass left out (49.8-50.0 -> 50.6 fps). Build both sides of a comparison
  from the same tree but for the change: one with old shaders in it first credited this with their gain.
- Taken out, no gain: the sound mixer's direct path; direct field reads in `read_live_moby`. Triangles reordered for
  vertex reuse gained 0.3 fps but changed single pixels at equal depth. Zcull is worth 1.6 fps, not made exact yet.
- Look at a result that is too good: a field in `Primitive` (`scene/level.h`) changes the level cache's layout, and
  the game then runs with a black world at 60 fps (`grep 'world is black' run.log`).
- Kept: a function's own locals on the game stack without the region lookup (hostgen's `GLOCAL`/`GFRAMEP`): 38.4 ->
  45.3 fps on the short novalis. The collision queries' sums and products inline (`openrac_ps2_*_ee`): 37.5 -> 38.4.
  `vu_times` without a stack frame: 45.3 -> 46.1. Pictures of both routes are the same bit for bit.
- Kept: the port's region and the scratchpad first in `openrac_guest_offset_far`, not inlined; a global's address
  in another program from one table for all threads (`SharedAnswers`). Novalis 40.4 -> 43.8 fps, veldin 52.1 -> 52.5.
- Kept: the sampler set bound again only before a sampler's first read in a command list, not at every switch
  between sampler sets. Stock: veldin 44.5 -> 52.1 fps, novalis 37.5 -> 40.4, gpu avg 3 ms less.
