# Switch performance: where it stands

How to work: [SWITCH_BENCH.md](SWITCH_BENCH.md). Keep this under 80 lines.

## Next step

1. The game thread on novalis at stock (`OPENRAC_TICK_PHASES=300`): its p95 stayed at 63 ms when the GPU got
   3 ms faster, so the longest swaps have another cause.
2. The GPU at stock: still over the 16.7 ms tick in the heaviest stretches (worst window 22 to 24 ms). Most of
   what is left does not scale with pixels (below): look at the draws and vertices of ties, mobys and shrubs.
3. At raised, the few swaps over 1.25 ticks (below).

## Baseline

The sampler refresh at a sampler's first read (below), 2026-12-27, handheld. Stock: three runs each (the range
where they differ), folders `1227-*-rebind-first` in `temp-logs/bench`; raised: one run each.

| | veldin raised | novalis raised | veldin stock | novalis stock |
|---|---|---|---|---|
| fps | 60.01 | 60.00 | 52.05-52.14 | 40.16-40.46 |
| sd | 0.63 | 0.47 | 6.11-6.17 | 13.47-13.79 |
| even | 96.9% | 98.7% | 71.5-72.0% | 56.6-57.3% |
| p95 / p99 | 17.4 / 17.8 | 17.2 / 17.5 | 33.6 / 35.8 | 62.7-64.2 / 68.6 |
| max ms | 30.1 | 28.6 | 49.6-50.8 | 72.0-74.7 |
| over 1.25 | 10 | 8 | 928-935 | 1578-1585 |
| over 1.5 | 4 | 2 | 914-922 | 1576-1581 |
| over 2 | 0 | 0 | 392-405 | 1012-1037 |
| tick avg | 4.3 | 7.2 | 10.9-11.0 | 15.9-16.7 |
| tick p95 | 6.2 | 9.8 | 19.4-19.6 | 27.1-31.9 |
| record avg | 4.7 | 6.3 | 7.6-7.7 | 9.3-9.4 |
| record p95 | 6.7 | 9.8 | 10.9-11.0 | 14.5-14.6 |
| gpu avg | 8.4 | 9.1 | 15.5-15.8 | 16.8-16.9 |
| gpu worst window | 10.8 | 11.5 | 23.6 | 21.8-22.9 |

(p99 is the highest of the three.) `tick` counts from when the tick was due, so at stock it includes lateness and
is not the game code's own cost. novalis at stock varies most between runs: small gains there need care.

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
- smoke-veldin has its longest swap at tick 588 after control at both clocks (130 and 184 ms).
- The 92 ms swaps on novalis near ticks 2725 and 5645 in the recording and verify runs do not occur in timing
  runs (max 28 ms at raised); those runs write to the SD card every tick, the likely cause.

## Tried

- Kept: the sampler set bound again only before a sampler's first read in a command list, not at every switch
  between sampler sets. Stock: veldin 44.5 -> 52.1 fps, novalis 37.5 -> 40.4, gpu avg 3 ms less. 102 pictures of
  the two routes are the same to the bit.
- Earlier work is in `git log` (2026-12-26 and 27).
