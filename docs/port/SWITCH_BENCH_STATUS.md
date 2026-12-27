# Switch performance: where it stands

How to work: [SWITCH_BENCH.md](SWITCH_BENCH.md). Keep this under 80 lines.

## Next step

1. The game thread on novalis at stock, still the limit in the heavy stretches (below). Next in the profile:
   the PS2 float helpers (`openrac_ps2_mul`/`sub`/`add`, about 6%), the sound's `Voice::run` and `Voice::at`
   (4%), `malloc`/`free` (3%), `func_0020ED48` (4%). Take a new profile first (`OPENRAC_PC_SAMPLES=10`).
2. The GPU at stock: still over the 16.7 ms tick in the heaviest stretches (worst window 22 to 24 ms). Most of
   what is left does not scale with pixels (below): look at the draws and vertices of ties, mobys and shrubs.
3. At raised, the few swaps over 1.25 ticks (below).

## Baseline

Stock: the stack's short way and the shared answers (Tried), 2026-12-28, handheld, three runs each (the range
where they differ), folders `*-far-shared` in `temp-logs/bench`. Raised: the build before that
(`*-rebind-first`), one run each.

| | veldin raised | novalis raised | veldin stock | novalis stock |
|---|---|---|---|---|
| fps | 60.01 | 60.00 | 52.48-52.49 | 43.70-44.06 |
| even | 96.9% | 98.7% | 71.7-72.1% | 55.7-56.5% |
| p95 / p99 | 17.4 / 17.8 | 17.2 / 17.5 | 33.4 / 35.0 | 47.4-48.0 / 52.9 |
| max ms | 30.1 | 28.6 | 49.6-49.7 | 68.0-69.8 |
| over 1.25 | 10 | 8 | 904-919 | 1577-1592 |
| over 2 | 0 | 0 | 305-327 | 898-939 |
| tick p95 | 6.2 | 9.8 | 19.3-19.6 | 20.0-20.1 |
| record avg | 4.7 | 6.3 | 7.6 | 9.4-9.5 |
| gpu avg | 8.4 | 9.1 | 15.5-15.7 | 17.0-17.2 |
| gpu worst window | 10.8 | 11.5 | 23.6 | 21.1-21.3 |

(p99 is the highest of the three.) `tick` counts from when the tick was due: at stock it includes lateness.

## The game thread on novalis (stock, before the last change)

- The heavy stretches (ticks 300 to 2000, 6300 on): game code 9.5 to 12.5 ms a tick, capture 2.1 to 3.6, audio
  1.2, prepare 0.6. Over 16.7 ms the thread runs late and draws 0.3 to 0.5 pictures a tick: the 50 to 70 ms swaps.
  The render worker needs 10 to 11 ms a picture and is idle two thirds of the time there.
- For quick comparisons: `--env OPENRAC_CONTROL_FRAMES=2100` ends novalis after the first heavy stretch (70 s a
  run). fps there: 30.7-31.9 before, 35.4-35.6 with the stack's short way, 37.5-37.6 with the shared answers.

## Where the GPU's time goes (stock)

- Before the sampler change: ties solid 5 to 6 ms, mobys opaque 3.4, terrain 2.6 to 3.3, shrubs 1.4 to 2.6, sky 1.
- At 854x480 (45% of the pixels) two thirds of ties solid and nearly 90% of mobys opaque stayed (smoke-novalis,
  before the change): mostly not the fragment shader.
- Memory at 1600 MHz: no gain. Anisotropy 1 in place of 16: about 1 ms.
- MSAA does nothing in the deko3d renderer: GL_MAX_SAMPLES is 1 (`dkgl_gl.cpp`), so all numbers are at 1 sample.

## A new checkout

`bench build` needs a configured `port/build-switch-dk`. The stock devkitPro image lacks Clang and has Python 3.11
(hostgen needs 3.12): `temp-logs/bench/tools/Dockerfile` adds both, `dk.sh` beside it runs a command in that image.
Both rac1 decomps must be checked out and patched, the disc image linked with `OPENRAC_RAC1_PAL_RETAIL_IMAGE`;
Makefiles, not Ninja. The scripts there also split passes (`stats.py`) and compare pictures (`shots2.py`: with
`OPENRAC_NO_BLEND=1` and no overlay, else pictures differ from run to run).

## Seen, not looked into

- veldin, raised: the same uneven swaps in all runs at ticks 166 (29 ms), 330 (30), 5041 (29) and 6639 (26);
  others near 2845-2885 and 6028.
- novalis, raised: the same in all runs at ticks 1074 (25 ms), 2998 (28), 3722 (24), 4898 (24) and 6199 (24).
- The worst swaps at stock are near tick 2850 on veldin, and 560, 1600, 6440-6860 and 7052 on novalis.
- The 92 ms swaps on novalis near ticks 2725 and 5645 in the recording and verify runs do not occur in timing
  runs (max 28 ms at raised); those runs write to the SD card every tick, the likely cause.
- Pictures: novalis 750 and 900 (a robot's head) differ between runs of one build. Veldin 3750 differed by 9
  pixels in a run that also recorded its path; without recording, old and new builds agree (three runs each).

## Tried

- Kept: the port's region (the game stack: every local whose address is taken) and the scratchpad first in
  `openrac_guest_offset_far`, not inlined (the program is 7.7 MB smaller); a global's address in another program
  from one table for all threads (`SharedAnswers`), not a thread-local one. Novalis 40.4 -> 43.8 fps, p95 63 ->
  48 ms; veldin 52.1 -> 52.5.
- Taken out: the same table for the function at a code address (`openrac_guest_function`): 36.6 to 38.2 fps against
  37.5 on the short novalis, within the spread.
- Kept: the sampler set bound again only before a sampler's first read in a command list, not at every switch
  between sampler sets. Stock: veldin 44.5 -> 52.1 fps, novalis 37.5 -> 40.4, gpu avg 3 ms less.
