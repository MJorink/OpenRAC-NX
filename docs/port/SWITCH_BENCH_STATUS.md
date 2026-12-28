# Switch performance: where it stands

How to work: [SWITCH_BENCH.md](SWITCH_BENCH.md). Keep this under 80 lines.

## Next step

1. Parked by the player (2026-12-28), to look at again later, not to apply now: `temp-logs/bench/tools/ties-nearest-first.patch`
   (see Tried): about 0.6 fps on novalis, but 1-11 pixels a picture change where ties meet at equal depth.
2. The GPU is still the limit in the heavy stretches at stock. Novalis from tick 6300 (its last pass window, 15.9 ms) is
   vertices: ties 105k (3.6 ms), mobys 65k (3.0), shrubs' two cutout passes 46k each (2.0): try those next. Veldin from tick 6900 is
   fragments: effect quads 2.4M (3.2 ms), beside ties 3.9 ms.
3. Effect quads: 1.39 ms a million fragments, of it 0.4 blending, 0.3 texture, the rest about 0.015 an instruction. Left:
   a program per blend or without the second texture (-0.07 each, estimated); cutting quads to what their texture
   shows (46% of the fragments have alpha 0), which may change single pixels, as leaving out w does (-0.07).
4. The sky still shades 1.2-1.3M fragments on veldin (0.73 ms): the ties that cover it come later.

## The console's SD card (2026-12-28)

Four runs had failed or garbled reads of the disc image; none since the card was reseated. Do not use a run with
`grep -E 'cannot (be )?read|a WAD (output|stream)' run.log`.

## Baseline

2026-12-28, handheld, folders in `temp-logs/bench`. Stock: the leaner effect quads, three runs each (the range where they
differ), `*-smoke-frame`. Raised: commit 5fe9bbcd1, one run each, `*-packed-frame` (its stock: 57.66 and 55.79-56.24 fps).

| | veldin raised | novalis raised | veldin stock | novalis stock |
|---|---|---|---|---|
| fps | 60.01 | 60.00 | 57.82-57.83 | 56.02-56.29 |
| even | 97.0% | 98.4% | 79.9-82.7% | 77.3-77.8% |
| p95 / p99 | 17.5 / 17.8 | 17.3 / 17.6 | 19.7 / 30.8 | 29.7 / 32.0 |
| max ms | 29.2 | 28.7 | 33.5-34.5 | 38.9-44.4 |
| over 1.25 | 8 | 7 | 282-289 | 478-507 |
| over 2 | 0 | 0 | 3-4 | 10-19 |
| tick p95 | 3.4 | 6.2 | 15.9 | 17.2 |
| record avg | 4.7 | 6.4 | 7.6 | 9.8-10.0 |
| gpu avg | 7.2 | 7.0 | 13.7-13.9 | 13.7-13.8 |
| gpu worst window | 9.0 | 8.7 | 18.4 | 17.2-17.5 |

(p95, p99: the highest of the three.) `tick` counts from when it was due: at stock it includes lateness.

## The game thread on novalis (stock)

- Quick comparisons: `--env OPENRAC_CONTROL_FRAMES=2100` ends novalis after the first heavy stretch (70 s; 58.2 fps).
- Profile there at b5bc4ddfb: 29% waits and locks, then nothing over 3% (`Voice::run` 2.8, `memmove` 2.6). `bench run`
  does not fetch `pc-samples.txt`: take it off the card (`/switch/openrac`) by FTP after the run.
- MSAA does nothing in the deko3d renderer: GL_MAX_SAMPLES is 1 (`dkgl_gl.cpp`), so all numbers are at 1 sample.

## Building, a new checkout

`bench build` uses the stock devkitPro image, which lacks Clang: after a change to hostgen, the game's C or the pack's files, run
`temp-logs/bench/tools/dk.sh cmake --build build-switch-dk --target openrac-rac1-pal_nro -j4` (its image, from the
`Dockerfile` beside it, has Clang and Python 3.13). Not during a bench: each repeat launches the built file.
A new checkout: configure `port/build-switch-dk` (Makefiles), both rac1 decomps checked out and patched, the disc
image linked with `OPENRAC_RAC1_PAL_RETAIL_IMAGE`. The scripts for comparing builds: `temp-logs/bench/tools/README.md`.

## Seen, not looked into

- veldin, raised: the same uneven swaps in all runs at ticks 166 (26-29 ms), 330 (26-30) and 5041 (29).
- novalis, raised: the same in all runs at ticks 1074 (25 ms), 2998 (28), 3722 (24), 4898 (24) and 6199 (24).

## Tried

- Kept: effect quads in fewer instructions, and done where alpha is 0 (`effect_quad.frag`; 1.50 -> 1.39 ms a million
  fragments, veldin 57.66 -> 57.83 fps). Pictures and paths identical.
- Kept: the level's vertices packed, 56 bytes for 72, as half floats where exact (`port/scene/packed_vertex.h`; short
  novalis 57.85-57.87 -> 58.21 fps, gpu 13.92 -> 13.73 ms). Pictures and paths identical.
- Taken out, no gain: one vertex buffer binding for an interleaved vertex: `temp-logs/bench/tools/share-bindings.patch`.
- Taken out, changes pictures: the ties' solid pass nearest first (step 1): novalis 53.8 -> 54.4 fps, veldin no gain.
- Kept: lighter shader stages for the static layers and the lit mobys (`TWINS` in `dk_pack.py`; short novalis 53.7 -> 57.8
  fps; `OPENRAC_DK_TWINS_OFF=3` for the old ones; in use when `grep 'drawn with its lighter' run.log` finds them). Veldin's
  picture 3750 differed by 3 pixels in one of three runs with them, in none without: not explained.
- Kept: the moby cutouts' translucent pass with only the triangles that read part alpha (short novalis 50.5 -> 52.5
  fps), the sky after the solid terrain (-> 53.7). Not for shrubs: mipmaps read texels far outside a triangle.
- Kept: the fading mobys' draws that no texel can pass left out. Build both sides of a comparison from the same tree.
- Taken out, no gain: the sound mixer's direct path; direct field reads in `read_live_moby`. Triangles reordered for
  vertex reuse gained 0.3 fps but changed single pixels at equal depth. Zcull is worth 1.6 fps, not made exact yet.
- Look at a result that is too good: a field in `Primitive` (`scene/level.h`) changes the level cache's layout, and
  the game then runs with a black world at 60 fps (`grep 'world is black' run.log`).
