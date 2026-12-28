# Switch performance: where it stands

How to work: [SWITCH_BENCH.md](SWITCH_BENCH.md). Keep this under 80 lines.

## Next step

1. Parked by the player (2026-12-28), to look at again later, not to apply now: `temp-logs/bench/tools/ties-nearest-first.patch`
   (see Tried): about 0.6 fps on novalis, but 1-11 pixels a picture change where ties meet at equal depth.
2. The GPU is still the limit in the heavy stretches at stock. Novalis from tick 6300 (its last pass window, 15.9 ms) is
   vertices: ties 105k (3.6 ms), mobys 65k (3.0), shrubs' two cutout passes 46k each (2.0). Veldin from tick 6900 is
   fragments: effect quads 2.6-2.8M (4.1 ms), beside ties 3.9 ms.
3. First finish the baseline with the packed vertex (5fe9bbcd1, `temp-logs/bench/packed-5fe9bbcd1.nro`, label
   `packed-frame`): novalis stock has two runs (55.79 and 56.24 fps, over 1.25: 536 and 480, gpu 13.74-13.76); still to
   do: novalis stock once and raised once, veldin stock three times and raised once.
4. The sky still shades 1.2-1.3M fragments on veldin (0.73 ms): the ties that cover it come later.

## The console's SD card (2026-12-28)

Four runs had failed or garbled reads of the disc image, three of them crashed while loading (old and new builds alike);
the same pieces read back right over FTP afterwards. The player reseated the card; 951 MB then read back right, no run
since. After a crash or an odd run: `grep -E 'cannot (be )?read|a WAD (output|stream)' run.log`, and do not use its numbers.

## Baseline

2026-12-28, commit 532005470, handheld: stock three runs each (the range where they differ), raised one each;
folders `*-twins-frame` in `temp-logs/bench`. Before it (b5bc4ddfb) stock was 54.5 fps on veldin, 53.9-54.2 on novalis.

| | veldin raised | novalis raised | veldin stock | novalis stock |
|---|---|---|---|---|
| fps | 60.01 | 60.00 | 57.42-57.43 | 55.61-56.05 |
| even | 96.9% | 98.7% | 79.2-79.6% | 76.1-76.9% |
| p95 / p99 | 17.5 / 17.8 | 17.3 / 17.6 | 20.6 / 31.2 | 30.0 / 32.2 |
| max ms | 29.3 | 28.9 | 33.9-34.4 | 43.3-44.4 |
| over 1.25 | 8 | 7 | 335 | 511-562 |
| over 2 | 0 | 0 | 4-6 | 11-15 |
| tick p95 | 3.4 | 5.9 | 16.2-16.4 | 17.2-17.6 |
| record avg | 4.7 | 6.2 | 7.6-7.7 | 9.9-10.1 |
| gpu avg | 7.1 | 7.2 | 13.7-13.9 | 13.9-14.4 |
| gpu worst window | 9.1 | 8.8 | 18.6 | 17.4-17.5 |

(p95, p99: the highest of the three.) `tick` counts from when it was due: at stock it includes lateness.

## The game thread on novalis (stock)

- For quick comparisons: `--env OPENRAC_CONTROL_FRAMES=2100` ends novalis after the first heavy stretch (70 s a
  run). fps there: 58.2 now.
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

- Kept: the level's vertices packed, 56 bytes for 72, as half floats where exact (`port/scene/packed_vertex.h`; short
  novalis 57.85-57.87 -> 58.21 fps, gpu 13.92 -> 13.73 ms). Pictures and paths identical.
- Taken out, no gain: one vertex buffer binding for the inputs of one interleaved vertex, not one each (short novalis
  57.67-57.81 fps against 57.73): `temp-logs/bench/tools/share-bindings.patch`. Measured with the wide vertex only.
- Taken out, changes pictures: the ties' solid pass nearest first, by model. Novalis 53.8 -> 54.4 fps (1.26M -> 0.99M
  fragments), veldin no gain; 11 of 22 pictures differ, by 1-11 pixels each.
- Kept: lighter shader stages for the static layers and the lit mobys (`TWINS` in `dk_pack.py`; short novalis 53.7 -> 57.8
  fps; `OPENRAC_DK_TWINS_OFF=3` for the old ones). First they were built for programs these draws do not use and
  measured exactly nothing: check `grep 'drawn with its lighter' run.log`. Veldin's picture 3750 differed by 3 pixels in
  one of three runs with them, in none without: taken for a difference between runs, not explained.
- Kept: the moby cutouts' translucent pass with only the triangles that read part alpha (short novalis 50.5 -> 52.5
  fps), the sky after the solid terrain (with it -> 53.7). Not done for shrubs: their mipmaps and anisotropy read
  texels far outside a triangle, so the check would not be exact.
- Kept earlier: only the joints a vertex hangs on, the mobys' vertices joined, no point size or unused clip distances.
- Kept: the fading mobys' draws that no texel can pass left out (49.8-50.0 -> 50.6 fps). Build both sides of a comparison
  from the same tree but for the change: one with old shaders in it first credited this with their gain.
- Taken out, no gain: the sound mixer's direct path; direct field reads in `read_live_moby`. Triangles reordered for
  vertex reuse gained 0.3 fps but changed single pixels at equal depth. Zcull is worth 1.6 fps, not made exact yet.
- Look at a result that is too good: a field in `Primitive` (`scene/level.h`) changes the level cache's layout, and
  the game then runs with a black world at 60 fps (`grep 'world is black' run.log`).
- Kept, on the CPU (the reasons are in `git log`): locals on the game stack and the port's region without a lookup, the
  `_ee` helpers inline, one table for relocated globals. On the GPU: samplers bound only before a list's first read.
