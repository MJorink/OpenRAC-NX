# Switch performance: where it stands

How to work: [SWITCH_BENCH.md](SWITCH_BENCH.md). Keep this under 80 lines.
## Next step
1. Parked by the player (2026-12-28), to look at again later, not to apply now: `temp-logs/bench/tools/ties-nearest-first.patch`
   (see Tried): about 0.6 fps on novalis, but 1-11 pixels a picture change where ties meet at equal depth.
2. The GPU is still the limit in the heavy stretches at stock, and recording comes before it: a ms of either counts. Short
   novalis, average: mobys 2.6 ms, shrubs 2.3, ties 1.9 + 1.2 their depth, terrain 1.7. Next: split the mobys' and
   shrubs' time into vertices and fragments, the two largest. Recording, by the render worker's samples (short novalis,
   2026-12-29; it waits 46% of the time): `prepare_draw` 7.0% (spread thin), `memmove` 4.6, `draw_layer` 3.8, `draw_visible_layer` 3.8.
   Veldin from tick 6900 is fragments: effect quads 2.4M (3.2 ms).
3. Effect quads: 1.39 ms a million fragments, of it 0.4 blending, 0.3 texture, the rest about 0.015 an instruction. Left:
   a program per blend or without the second texture (-0.07 each, estimated); cutting quads to what their texture
   shows (46% of the fragments have alpha 0), which may change single pixels, as leaving out w does (-0.07).

SD card: do not use a run with `grep -E 'cannot (be )?read|a WAD (output|stream)' run.log` (four had; none since it was reseated).
## Baseline
Handheld, folders in `temp-logs/bench`. Stock: 2026-12-29, 29e724205, three runs each (the range where they differ),
`*-orphan-frame` (before: `*-alloc-frame`, 58.51-58.53 and 58.58-58.70 fps). Raised: 2026-12-28, 5fe9bbcd1, one run each, `*-packed-frame` (its stock: 57.66 and 55.79-56.24 fps).

| | veldin raised | novalis raised | veldin stock | novalis stock |
|---|---|---|---|---|
| fps | 60.01 | 60.00 | 58.51-58.53 | 58.93-58.99 |
| even | 97.0% | 98.4% | 84.1-85.8% | 92.5-92.6% |
| p95 / p99 | 17.5 / 17.8 | 17.3 / 17.6 | 18.5 / 30.8 | 17.9 / 28.8 |
| max ms | 29.2 | 28.7 | 33.4-34.5 | 33.4-33.9 |
| over 1.25 | 8 | 7 | 196-204 | 137-138 |
| over 2 | 0 | 0 | 2-6 | 1 |
| tick p95 | 3.4 | 6.2 | 15.0-15.2 | 14.6-14.9 |
| record avg | 4.7 | 6.4 | 6.5 | 7.8 |
| gpu avg | 7.2 | 7.0 | 12.9-13.1 | 12.9-13.1 |
| gpu worst window | 9.0 | 8.7 | 18.0-18.1 | 17.3 |

(p95, p99: the highest of the three.) `tick` counts from when it was due: at stock it includes lateness.

## The game thread on novalis (stock)

- Quick comparisons: `--env OPENRAC_CONTROL_FRAMES=2100` ends novalis after the first heavy stretch (70 s; 59.47 fps).
- Profile there at b5bc4ddfb: 29% waits and locks, then nothing over 3% (`Voice::run` 2.8, `memmove` 2.6). `bench run`
  does not fetch `pc-samples.txt`: take it off the card (`/switch/openrac`) by FTP after the run.
- MSAA does nothing in the deko3d renderer: GL_MAX_SAMPLES is 1 (`dkgl_gl.cpp`), so all numbers are at 1 sample.
- Not looked into: raised, the same uneven swaps in all runs: veldin at ticks 166, 330 and 5041; novalis at 1074, 2998, 3722, 4898, 6199.

## Building, a new checkout

`bench build` uses the stock devkitPro image, which lacks Clang: after a change to hostgen, the game's C or the pack's files, run
`temp-logs/bench/tools/dk.sh cmake --build build-switch-dk --target openrac-rac1-pal_nro -j4` (its image, from the
`Dockerfile` beside it, has Clang and Python 3.13). Not during a bench: each repeat launches the built file.
A change to the pack's files alone does not repackage the NRO: delete `build-switch-dk/openrac-rac1-pal.nro` first.
A new checkout: configure `port/build-switch-dk` (Makefiles), both rac1 decomps checked out and patched, the disc
image linked with `OPENRAC_RAC1_PAL_RETAIL_IMAGE`. The scripts for comparing builds: `temp-logs/bench/tools/README.md`.

## Tried

- Kept: the strip clipper and shadow volumes reuse their memory (short novalis: recording 9.9 -> 8.8 ms, even 82 -> 96%): the worker waited
  for the allocator's lock, shared with the game thread. Groups out of view left alone in `draw_layer`: -0.15 ms.
  `renderer.h` includes `shadow_volume.h`: a change to either rebuilds nearly everything (7 min; one .cpp: 1 min).
- Kept: the static stage's light colours from uniform buffers (short novalis: gpu 13.22 -> 12.89 ms, 59.06 -> 59.35 fps).
  A storage buffer: half of that. The texture with `& 1023, >> 10`: 0.15 ms. uam rounds an address in a uniform buffer
  down to 16 bytes: `v[i][j & 3]` reads `v[i].x`. Look at a run's pictures before its times: that wrong version was fast too.
- Kept: the solid ties' depth ahead of the terrain and sky (`OPENRAC_DEPTH_FIRST=0` without; gpu passes on novalis 12.72 -> 11.72
  ms, recording +0.4). With the terrain in it too: slower (56.9 for 58.2 fps short).
  Without the ties that cover few pixels a triangle (`ties-depth-cover.patch`): what it saves comes back in the colour passes. Nearest-first (step 1) was measured without it.
- Kept: no render graph for raster passes (`OPENRAC_RASTER_GRAPH=1` with; recording 10.7 -> 9.8 ms on short novalis); a group's uniforms sent only when they change (-0.3 ms).
- Novalis' pictures from tick 550 on vary between runs in one small moving object, without the above too: compare several runs.
- Kept: effect quads in fewer instructions, done where alpha is 0 (`effect_quad.frag`; veldin 57.66 -> 57.83 fps).
- Kept: the level's vertices packed, 56 bytes for 72 (`port/scene/packed_vertex.h`; short novalis 57.86 -> 58.21 fps).
- Kept: lighter shader stages for the static layers and the lit mobys (`TWINS` in `dk_pack.py`; short novalis 53.7 -> 57.8
  fps; `OPENRAC_DK_TWINS_OFF=3` for the old ones; in use when `grep 'drawn with its lighter' run.log` finds them). Veldin's
  picture 3750 differed by 3 pixels in one of three runs with them, in none without: not explained.
- Kept: the moby cutouts' translucent pass with only the triangles that read part alpha (short novalis 50.5 -> 52.5
  fps), the sky after the solid terrain (-> 53.7). Not for shrubs: mipmaps read texels far outside a triangle.
- Kept: only what was sent of the effects' vertex store is copied (recording 8.6 -> 8.3 ms on short novalis; novalis 58.6 -> 59.0 fps, veldin unchanged).
- Taken out, no gain on recording (short novalis, patches in `temp-logs/bench/tools`): fewer cache misses in the visibility loop and
  effect quads told apart sooner (`groups-quads-no-gain.patch`), effect uploads compared by hash (`upload-hash-no-gain.patch`, two runs).
- Taken out, no gain: one vertex buffer binding (`share-bindings.patch`); the sound mixer's direct path; direct field
  reads in `read_live_moby`. Triangles reordered for vertex reuse gained 0.3 fps but changed single pixels at equal depth. Zcull is worth 1.6 fps, not made exact yet.
- Look at a result that is too good: a field in `Primitive` (`scene/level.h`) changes the level cache's layout, and
  the game then runs with a black world at 60 fps (`grep 'world is black' run.log`).
