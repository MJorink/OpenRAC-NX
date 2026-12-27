# Switch performance: where it stands

How to work: [SWITCH_BENCH.md](SWITCH_BENCH.md). Keep this under 80 lines.

## Next step

1. Baseline: `bench run veldin --repeat 3` and `bench run novalis --repeat 3`, at `raised` and at `stock`.
2. From those, name the limit at stock (game thread, render worker or GPU) and begin with the largest.

## Numbers

The routes are recorded and replay with an identical path (`veldin` 7218 ticks, `novalis` 7245; about 2.5 min a
run with loading). No timing run of them has been made: these are their verify runs, which write to the SD card
every tick, so take them as a rough picture only (handheld, 1785/768/1600, 2026-12-27).

| Route | fps | even | over 1.25 | over 2 | max ms | tick avg / p95 | record avg / p95 |
|---|---|---|---|---|---|---|---|
| veldin | 59.8 | 67.4% | 106 | 7 | 97 | 5.7 / 8.9 | 4.8 / 6.8 |
| novalis | 59.8 | 69.9% | 87 | 10 | 92 | 9.1 / 12.3 | 6.6 / 10.3 |

Smoke routes only (15 s, one run each, handheld, 2026-12-27):

| Route | Clocks | fps | even | over 1.25 | max ms | tick avg | record avg |
|---|---|---|---|---|---|---|---|
| smoke-veldin | 1785/768/1600 | 59.6 | 95.5% | 5 | 130 | 3.8 | 4.4 |
| smoke-veldin | 1020/307/1331 | 40.5 | 46.5% | 253 | 184 | 14.2 | 6.8 |
| smoke-novalis | 1785/768/1600 | 59.6 | 97.7% | 9 | 34 | 8.4 | 6.9 |
| smoke-novalis | 1020/307/1331 | 32.1 | 22.5% | 280 | 79 | 17.1 | 10.0 |

They were made before the frame-time graph was turned on for every run. The raised smoke-novalis run had the phase and pass timers and screenshots on.

## Seen, not looked into

- smoke-veldin has its longest swap at tick 588 after control at both clocks (130 and 184 ms).
- novalis: 92 ms swaps near ticks 2725 and 5645 in both the recording and the replay, so they belong to the route
  (or to the SD writes both had: a timing run tells).

## Tried

Nothing yet in this series; earlier work is in `git log` (2026-12-26 and 27).
