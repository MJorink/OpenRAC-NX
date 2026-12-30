# Switch performance: Going Commando, where it stands

How to work: [SWITCH_BENCH.md](SWITCH_BENCH.md). Keep this under 80 lines. Ratchet & Clank's page, with what was
tried in the renderer both games share: [SWITCH_BENCH_STATUS.md](SWITCH_BENCH_STATUS.md) (read it before renderer work).
## Next step
1. The game's own C on the game thread, which Ratchet & Clank never had as its limit. At stock it takes 7.3-17.5 ms of a
   tick's 16.7 (below), so ticks come late and pictures are left out. Find the functions: `--env OPENRAC_PC_SAMPLES=10`
   on the first 35 s (the report's `pc-samples.txt` stays on the card, `/switch/openrac`: fetch it by FTP).
2. Then recording on the worker (9.0-12.6 ms with the phases on) and the GPU (windows of 4.4-24.7 ms at stock).

## The route
`aranos`: level 0, the player's, 2026-12-31, 12098 ticks (202 s of play; about 290 s a run at stock).
- It repeats: `bench verify aranos --clocks stock` was identical over 802 points to the recording at raised clocks.
- The longest swap (1.4 s raised, 2.1 s in the stock run) is most likely the scene the player skips with Start at tick
  12026, near the end: the hero is elsewhere right after it. It counts in max, sd and fps; do not chase it.
- Quick comparisons: `--env OPENRAC_CONTROL_FRAMES=2100`, about 90 s a run. `smoke-aranos` (15 s, by hand) checks a build.

## Baseline
Handheld, folders in `temp-logs/bench`, one run each, caf13a368 with the uncommitted launcher work of 2026-12-30.
Raised is the recording itself (`*-record`), without GPU timing; stock is `*-baseline`.

| | aranos raised | aranos stock |
|---|---|---|
| fps | 54.57 | 26.50 |
| even | 68.3% | 45.3% |
| p95 / p99 | 21.5 / 66.4 | 92.0 / 113.7 |
| over 1.25 | 625 | 2699 |
| over 2 | 306 | 2185 |
| tick avg / p95 | 13.7 / 41.3 | 35.0 / 89.9 |
| record avg | 4.6 | 6.7 |
| gpu avg / worst window | - | 14.3 / 24.7 |

Worst stretches by tick, stock: 2700, 3000, 8100, 9300, 9900 (78-81 uneven swaps each). Raised: 8100, 3000, 7200, 9300.

## The game thread at stock
`*-phases` (`OPENRAC_TICK_PHASES=300`, first 2100 ticks; the phases cost time themselves). One row a 300-tick window,
in order; the first also holds the level's start.

| game code, mean / p95 ms | whole tick, mean ms | pictures a tick |
|---|---|---|
| 11.7 / 10.4 | 42.0 | 0.86 |
| 14.7 / 18.3 | 18.8 | 0.39 |
| 17.5 / 22.7 | 21.5 | 0.35 |
| 11.8 / 13.5 | 16.7 | 0.53 |
| 9.4 / 11.3 | 16.7 | 0.53 |
| 8.7 / 11.6 | 16.6 | 0.71 |
| 7.3 / 8.7 | 16.7 | 0.87 |

The rest of a tick there: capture 1.3-1.8 ms, prepare 0.8-1.2, audio 0.6-1.4 (the last four windows).

## Building
`bench build --game rac2` builds `port/build-switch-rac2` in the `openrac/devkita64-clang` image. `run` and `verify` take the
game from the route's first line. The console has the game set up from its ISO (`data/port/ntsc`).

## Tried
Nothing yet.
