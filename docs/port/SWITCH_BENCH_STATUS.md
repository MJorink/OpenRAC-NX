# Switch performance: where it stands

How to work: [SWITCH_BENCH.md](SWITCH_BENCH.md). Keep this under 80 lines.
## Next step
1. Parked by the player (2026-12-28), to look at again later, not to apply now: `temp-logs/bench/tools/ties-nearest-first.patch`
   (see Tried): about 0.6 fps on novalis, but 1-11 pixels a picture change where ties meet at equal depth.
2. The GPU is still the limit in the heavy stretches at stock. `OPENRAC_DK_PASS_CUT` times a pass without its fragments. Short
   novalis, average ms, of it vertices (and clipping): mobys 1.8, about 1.1 (+0.3); shrubs 2.3, 1.2 (+0.2); ties 1.9, 0.8 (+0.2) + 1.2
   their depth, 0.4; terrain 1.7, 0.1. A static vertex: 8 ns, 1.1-1.2 vertices a triangle. Next: the shrubs, whose cutout and
   translucent passes draw the same 43k triangles twice (0.44 ms of vertices each), and the mobys' lighting (0.3 ms).
   With Zcull, whole novalis: mobys 1.75, shrubs 1.53 (solid .31, cutout .65, translucent .58), ties 1.52 + .83 depth, terrain 1.05, present .5, effects .5.
   Left on novalis (`tools/spikes.py RUN.log`): only 2998 and 5410, the bench's own: speech read on the game thread (`OPENRAC_AUDIO_TICKED`);
   the others were `PictureHold` ending and beginning again (the swap moves 5-9 ms): with `switch_steady_frames` (on by default, the player's choice, 2027-01-01) it does not end.
   Off -> on: novalis over 1.25 7-8 -> 4, even 97.2-97.6 -> 99.4-99.5% (three runs), veldin 10-12 -> 5-6, 84-85 -> 99.6% (two); `--set switch_steady_frames=0` for off.
   With fewer misses the GPU's span can climb to 16.6 ms (2 of 3 runs, none before): it waits for a free screen image, finished pictures queue up. Perhaps a
   frame more input delay. Not clock drift; most likely a late picture puts all after it a refresh later until one is skipped. Not proven (no display times in the log).

SD card: do not use a run with `grep -E 'cannot (be )?read|a WAD (output|stream)' run.log` (four had; none since it was reseated).
## Baseline
Handheld, folders in `temp-logs/bench`. Stock: 2026-12-30, dd657fc89, three runs each (the range where they differ),
`*-zcull-frame` (before: `*-palette-frame`, 59.26-59.34 and 59.35 fps). Raised: 2026-12-28, 5fe9bbcd1, one run each, `*-packed-frame`.

| | veldin raised | novalis raised | veldin stock | novalis stock |
|---|---|---|---|---|
| fps | 60.01 | 60.00 | 59.61-59.62 | 59.51-59.54 |
| even | 97.0% | 98.4% | 87.6-87.7% | 95.0-95.4% |
| p95 / p99 | 17.5 / 17.8 | 17.3 / 17.6 | 17.8 / 19.4 | 17.5 / 19.8 |
| max ms | 29.2 | 28.7 | 33.8-34.3 | 32.7-32.9 |
| over 1.25 | 8 | 7 | 59 | 65-70 |
| over 2 | 0 | 0 | 3-5 | 0 |
| tick p95 | 3.4 | 6.2 | 7.5-7.6 | 13.0-13.6 |
| record avg | 4.7 | 6.4 | 6.3 | 7.8 |
| gpu avg | 7.2 | 7.0 | 10.6-10.8 | 11.0-11.7 |
| gpu worst window | 9.0 | 8.7 | 16.0 | 14.5-16.6 |
Now (stock): veldin 60.00 fps, over 1.25 5 (2027-01-01, `*-rac1-steady-vel`); novalis 60.00, 2, 9.9, record 7.4,
gpu 11.1 (see above), worst 13.4 (`*-rac1-keepfix`). (p95, p99: the highest of the three.) `tick` counts from when it was due: at stock it includes lateness.

## The game thread on novalis (stock)
- Quick comparisons: `--env OPENRAC_CONTROL_FRAMES=2100` ends novalis after the first heavy stretch (70 s; 59.91 fps).
- Profile there at b5bc4ddfb: 29% waits and locks, then nothing over 3% (`Voice::run` 2.8, `memmove` 2.6). `bench run`
  does not fetch `pc-samples.txt`: take it off the card (`/switch/openrac`) by FTP after the run.
- MSAA does nothing in the deko3d renderer: GL_MAX_SAMPLES is 1 (`dkgl_gl.cpp`), so all numbers are at 1 sample.

## Building, a new checkout
`bench build` builds in the `openrac/devkita64-clang` image (from `temp-logs/bench/tools/Dockerfile`: devkitPro's with Clang and
Python 3.13), which the build folder was set up in. Not during a bench: each repeat launches the built file.
A change to the pack's files alone does not repackage the NRO: delete `build-switch-dk/openrac-rac1-pal.nro` first.
A new checkout: configure `port/build-switch-dk` (Makefiles), both rac1 decomps checked out and patched, the disc
image linked with `OPENRAC_RAC1_PAL_RETAIL_IMAGE`. The scripts for comparing builds: `temp-logs/bench/tools/README.md`.

## Tried
- Kept: the three pages of text both games use made ready at the start, from `glyph-pages.bin` on the card (`glyph_pages.h`; novalis 4 -> 2; the first start ever
  still makes them in play). The pool's threads keep the rounding of the thread that starts them: started in the wrong one, the mobys changed by a colour step.
- Kept: a page of text's distance field in half the time (`glyph_field.cpp`; 12 -> 7-8 uneven swaps). Guessing where its time went failed three times: looped
  300 times with `OPENRAC_PC_SAMPLES=5` it showed at once. GCC narrows a vector to bytes a number at a time (`store_bytes`).
- Kept: Zcull (`OPENRAC_DK_ZCULL=0` without; gpu -1.2 to -1.6 ms on both routes). A new way to write a depth image must set
  `need_zcull_invalidate`; prove it with `OPENRAC_DK_SELFTEST=1`, whose depth scenes must hash the same with Zcull off (`tools/zfuzz.sh`).
- Kept: the strip clipper and shadow volumes reuse their memory (short novalis: recording 9.9 -> 8.8 ms, even 82 -> 96%): the worker waited
  for the allocator's lock, shared with the game thread. Groups out of view left alone in `draw_layer`: -0.15 ms.
  A change to `renderer.h`, `shadow_volume.h` or `gl.h` rebuilds nearly everything (7 min; one .cpp: 1 min).
- Kept: the mobys' joints from uniform buffers too (short novalis: mobys 2.59 -> 1.83 ms, gpu 12.90 -> 12.22, 59.47 -> 59.91 fps). A struct
  a joint: uam then makes one address of it, not four. The same for the light sets: 14 instructions of 560, not built.
- Kept: the static stage's light colours from uniform buffers (short novalis: gpu 13.22 -> 12.89 ms, 59.06 -> 59.35 fps).
  A storage buffer: half of that. The texture with `& 1023, >> 10`: 0.15 ms. uam rounds an address in a uniform buffer
  down to 16 bytes: `v[i][j & 3]` reads `v[i].x`. Look at a run's pictures before its times: that wrong version was fast too.
- Kept: the solid ties' depth ahead of the terrain and sky (`OPENRAC_DEPTH_FIRST=0` without; gpu passes on novalis 12.72 -> 11.72
  ms, recording +0.4). With the terrain in it too: slower (56.9 for 58.2 fps short).
  Without the ties that cover few pixels a triangle (`ties-depth-cover.patch`): no gain; nearest-first was measured without it.
- Kept: no render graph for raster passes (`OPENRAC_RASTER_GRAPH=1` with; recording 10.7 -> 9.8 ms on short novalis); a group's uniforms sent only when they change (-0.3 ms).
- Kept: lighter shader stages for the static layers and the lit mobys (`TWINS` in `dk_pack.py`; short novalis 53.7 -> 57.8
  fps; `OPENRAC_DK_TWINS_OFF=3` for the old ones; in use when `grep 'drawn with its lighter' run.log` finds them). Veldin's
  picture 3750 differed by 3 pixels in one of three runs with them, in none without: not explained.
- Kept: the moby cutouts' translucent pass with only the triangles that read part alpha (short novalis 50.5 -> 52.5
  fps), the sky after the solid terrain (-> 53.7). Not for shrubs: mipmaps read texels far outside a triangle.
- Taken out, no gain on recording (short novalis, patches in `temp-logs/bench/tools`): fewer cache misses in the visibility loop and
  effect quads told apart sooner (`groups-quads-no-gain.patch`), effect uploads compared by hash (`upload-hash-no-gain.patch`, two runs).
- Taken out, no gain: the tiled cache (effects the same, +2 ms a frame in geometry); effect quads' texture alpha tested first (6.77 -> 6.83 ms).
- Taken out, no gain: one vertex buffer binding (`share-bindings.patch`); the sound mixer's direct path; direct field reads in `read_live_moby`. Triangles reordered for vertex reuse gained 0.3 fps but changed single pixels at equal depth.
- Look at a result that is too good: a field in `Primitive` (`scene/level.h`) changes the level cache's layout, and the game then runs with a black world at 60 fps (`grep 'world is black' run.log`).
