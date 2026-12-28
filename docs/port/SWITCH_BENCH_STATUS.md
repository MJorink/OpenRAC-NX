# Switch performance: where it stands

How to work: [SWITCH_BENCH.md](SWITCH_BENCH.md). Keep this under 80 lines.

## Next step

1. For the player to decide: `temp-logs/bench/tools/ties-nearest-first.patch` (see Tried) gains 0.7 fps on novalis
   but changes 1-11 pixels a picture where ties meet at equal depth.
2. The GPU is still the limit in the heavy stretches. Novalis: ties solid 3.4 ms, mobys opaque 3.3, shrubs 3.2.
   Veldin's worst: ties 5.3, mobys opaque 6.2, effect quads 6.2 (only in the last of 21 windows: not looked into).
   A vertex costs about 65 ns in mobys, 35 in ties, 22 in shrubs.
3. The sky still shades 1.2-1.3M fragments on veldin (0.73 ms): the ties that cover it come later.

## Baseline

2026-12-28, commit b5bc4ddfb, handheld: stock three runs each (the range where they differ), raised one each;
folders `*-picksky-frame` in `temp-logs/bench`.

| | veldin raised | novalis raised | veldin stock | novalis stock |
|---|---|---|---|---|
| fps | 60.01 | 60.00 | 54.52-54.53 | 53.94-54.24 |
| even | 96.8% | 98.4% | 68.7-69.9% | 69.5-69.9% |
| p95 / p99 | 17.4 / 17.8 | 17.3 / 17.6 | 30.4 / 32.5 | 31.3 / 33.4 |
| max ms | 29.4 | 28.7 | 35.9-45.1 | 45.9-47.2 |
| over 1.25 | 8 | 7 | 762-773 | 732-774 |
| over 2 | 0 | 0 | 10-20 | 58-68 |
| tick p95 | 3.5 | 6.0 | 18.3-18.4 | 18.1-18.2 |
| record avg | 4.7 | 6.3 | 7.6 | 9.6-9.8 |
| gpu avg | 7.8 | 7.9 | 15.1-15.3 | 15.6-15.7 |
| gpu worst window | 10.4 | 10.0 | 21.8 | 20.6-20.8 |

(p95, p99: the highest of the three.) `tick` counts from when it was due: at stock it includes lateness.

## The game thread on novalis (stock)

- For quick comparisons: `--env OPENRAC_CONTROL_FRAMES=2100` ends novalis after the first heavy stretch (70 s a
  run). fps there: 53.7-53.8 now.
- Profile there at b5bc4ddfb, share of the thread's samples: 29% waits and locks, then nothing over 3%: `Voice::run`
  2.8, `memmove` 2.6, the poses' `lanes::transform` 2.5, `SleepingMobys::tick` 2.4, `pose_mobys` 1.8, `_malloc_r` 1.7
  and `_free_r` 1.5, `read_live_moby` 1.7, `openrac_guest_offset_far` 1.5, `particle_quads` 1.5. `bench run` does not
  fetch `pc-samples.txt`: take it off the card (`/switch/openrac`) by FTP after the run.
  The level load is in the first two windows (`sha256_block` is only there): count from window 2.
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

- Taken out, changes pictures: the ties' solid pass nearest first, by model. Novalis 53.8 -> 54.4 fps (1.26M -> 0.99M
  fragments), veldin no gain; 11 of 22 pictures differ, by 1-11 pixels each.
- Kept: the moby cutouts' translucent pass with only the triangles that read part alpha (short novalis 50.5 -> 52.5
  fps), the sky after the solid terrain (with it -> 53.7). Not done for shrubs: their mipmaps and anisotropy read
  texels far outside a triangle, so the check would not be exact.
- Kept, short novalis at stock: a relocated global's address where the code asks (46.1 -> 47.1 fps), functions found
  at code addresses until the program changes (-> 47.6), only the joints a vertex hangs on (-> 48.7), the mobys'
  vertices joined (-> 49.1), no point size or unused clip distances in the shaders (-> 50.0).
- Kept: the fading mobys' draws that no texel can pass left out (49.8-50.0 -> 50.6 fps). Build both sides of a comparison
  from the same tree but for the change: one with old shaders in it first credited this with their gain.
- Taken out, no gain: the sound mixer's direct path; direct field reads in `read_live_moby`. Triangles reordered for
  vertex reuse gained 0.3 fps but changed single pixels at equal depth. Zcull is worth 1.6 fps, not made exact yet.
- Look at a result that is too good: a field in `Primitive` (`scene/level.h`) changes the level cache's layout, and
  the game then runs with a black world at 60 fps (`grep 'world is black' run.log`).
- Kept: a function's own locals on the game stack without the region lookup (hostgen's `GLOCAL`/`GFRAMEP`: 38.4 ->
  45.3 fps), `openrac_ps2_*_ee` inline, `vu_times` without a stack frame.
- Kept: the port's region and the scratchpad first in `openrac_guest_offset_far`, not inlined; a global's address
  in another program from one table for all threads (`SharedAnswers`). Novalis 40.4 -> 43.8 fps, veldin 52.1 -> 52.5.
- Kept: the sampler set bound again only before a sampler's first read in a command list (veldin 44.5 -> 52.1 fps).
