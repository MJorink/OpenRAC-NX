# Switch performance: where it stands

How to work: [SWITCH_BENCH.md](SWITCH_BENCH.md). Keep this under 80 lines.

## Next step

At stock the GPU is the first suspect: its span averages 19 to 20 ms, over the 16.7 ms tick, on both routes.

1. Split the GPU's time by pass at stock, one run a route:
   `bench run veldin --clocks stock --env OPENRAC_DK_PASS_TIMING=300`, and the same for `novalis`. The span is not
   busy time, so check here that the GPU really is the limit. Begin with the largest pass.
2. Then the game thread on novalis at stock (`OPENRAC_TICK_PHASES=300`).
3. At raised, the few swaps over 1.25 ticks (below).

## Baseline

Build of 6c71145ac, 2026-12-27, handheld, three runs each (the range where they differ). Folders in
`temp-logs/bench`: `1227-*-baseline`. Compare new builds with these at the same clocks.

| | veldin raised | novalis raised | veldin stock | novalis stock |
|---|---|---|---|---|
| fps | 60.01 | 60.00 | 44.39-44.49 | 36.63-37.98 |
| sd | 0.62-0.64 | 0.47 | 10.08-10.14 | 13.55-14.97 |
| even | 96.5-96.7% | 98.8-98.9% | 55.9-56.5% | 46.4-47.9% |
| p95 / p99 | 17.4 / 17.9 | 17.2 / 17.5 | 48.3-48.6 / 51.8 | 51.7-65.3 / 69.0 |
| max ms | 29.7-29.9 | 28.0-28.3 | 67.1-68.2 | 72.6-74.2 |
| over 1.25 | 10-11 | 8 | 1518-1525 | 1838-1889 |
| over 1.5 | 4 | 1 | 1507-1517 | 1835-1887 |
| over 2 | 0 | 0 | 941-976 | 1262-1330 |
| tick avg | 4.2-4.3 | 7.4 | 13.1-13.2 | 15.5-17.5 |
| tick p95 | 6.1-6.2 | 10.1 | 23.7-23.8 | 22.5-31.5 |
| record avg | 4.9 | 6.5-6.6 | 7.5-7.7 | 9.4-9.5 |
| record p95 | 6.9 | 10.1-10.4 | 10.8-11.1 | 14.7-14.9 |
| gpu avg | 9.8-10.1 | 10.5-10.7 | 18.7-18.8 | 19.8 |
| gpu worst window | 13.7 | 14.1 | 28.2-28.3 | 26.4-28.0 |

(p99 is the highest of the three.) `tick` counts from when the tick was due, so at stock it includes lateness and
is not the game code's own cost. novalis at stock varies most between runs: small gains there need care.

## Seen, not looked into

- veldin, raised: the same uneven swaps in all runs at ticks 166 (29 ms), 330 (30), 5041 (29) and 6639 (26);
  others near 2845-2885 and 6028.
- novalis, raised: the same in all runs at ticks 1074 (25 ms), 2998 (28), 3722 (24), 4898 (24) and 6199 (24).
- The worst swaps at stock are near tick 2850 on veldin, and 560, 1600, 6440-6860 and 7052 on novalis.
- smoke-veldin has its longest swap at tick 588 after control at both clocks (130 and 184 ms).
- The 92 ms swaps on novalis near ticks 2725 and 5645 in the recording and verify runs do not occur in timing
  runs (max 28 ms at raised); those runs write to the SD card every tick, the likely cause.

## Tried

Nothing yet in this series; earlier work is in `git log` (2026-12-26 and 27).
