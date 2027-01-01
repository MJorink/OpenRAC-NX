# First 17-client LAN run

Run `before-lan-17p-s1-230256` failed in the harness. **p12 never asked to join.**
It logged in as session 4, stayed at the online hub and received game lists
(`p12/run.log` lines 90, 207, 229 and 366). It sent no lobby request `1/0xf3`.
There is no reservation, rejection or party slot for it in `server.log`.
Its process reached the frame limit and exited successfully. p16 never launched.
Client line numbers refer to the decompressed `run.log.gz` files.

The old script pressed JOIN once at frame 3301. It started random inputs at
8081 even in menus. With seed 1 the next CROSS for p11, p13, p14 and p15 fell
at 8114, 8103, 8106 and 8283. Their admissions follow that timing. p12 pressed
SQUARE at 8093 before CROSS at 8238. SQUARE opens filters on FIND
(`port/mpui/front/screens/find.cpp`, `draw_find`). The log shows changes
in local player count from line 372. It cannot tell which row had focus at
3301 or prove the exact menu selection that followed.

| Evidence | What happened |
|---|---|
| `server.log` 1093, 1202-2583, 4078 | Capacity 24. START with p00-p10 and seven bots. Bot sessions 34, 36, 38, 40, 42, 44, 46 took slots 1, 2, 6, 14, 15, 16, 17. All seven tickets worked. |
| `server.log` 41628, 44013, 46236, 69954 | p11, p13, p14, p15 took slots 18-21. The host logged one seat each at +7.28, +7.67, +8.03, +11.27 s. Each guest received snapshots 1 and 2. Two places remained. |
| `mp_late.c` 216-235 and server `BotController.java` 146-154 | Late entry counts free settings slots. The server keeps bots when the incoming party fits and a slot is free. No member left during the first 300 s. |
| `p00/run.log` 5450, 5862, 7863 | START was enabled at 18/18. That was six places short of capacity and five short of the planned starting roster. The old runner checked for 23 only in the match. Neither machine began measuring. |

p00 first saw 22 together at +18.08 s. That was 15 real players and seven
bots. The old runner waited for 23 to launch p16, so it could never do so.
The incoming request was missing on p12 itself. Changing bot limits, ticket
handling or late admission would not have fixed that.

## What the clients showed

Times use the first p00 local probe as zero and subtract each machine's
`meta.json` clock offset. The saved result has no measurement window. These
are fresh `nettrace.compare` and `ticks` calculations on the 15 actual players,
210 directed pairs. All 210 yielded movement. The middle column uses the
overlap from the last local arrival to the first local stop. The last column
includes later play as people left. These are observations under overload.
There is no measured traffic window or valid 24-player benchmark.

| Statistic | First 300 s | All 22 present, 21.318-314.962 s | Full traces |
|---|---:|---:|---:|
| Median pair delay / median of pair p95s, ms | 110 / 860 | 110 / 870 | 100 / 780 |
| Jumps per moving minute, median / p95 across pairs | 0.48 / 1.93 | 0.45 / 1.89 | 0.67 / 2.16 |
| Stopped ms per moving minute, median / p95 across pairs | 516 / 1559 | 533 / 1302 | 518 / 1528 |
| Local ticks/s, median / slowest | 38.43 / 36.73 | 38.09 / 36.28 | 40.43 / 39.89 |
| Largest local tick gap, ms | 101 | 101 | 113 |

In the first 300 s all 11 box2 clients ran at 36.73-39.26 ticks/s, below the
harness floor of 58. The four box1 players ran at 59.94. Box1 played about
295-298 s, box2 about 477-496 s. The median delay is under netlab's 150 ms reference. The tail is long.
150 pairs exceeded 300 stopped ms/min and 59 exceeded one jump/min. Delay estimates match positions along a path,
so they include playback and simulation effects. Ping measures a different delay.

| Check | Finding |
|---|---|
| Lost deaths | Two real deaths had seven missed displays in 1,214 comparable owner/viewer observations in the first 300 s. p06 kept showing 15 HP for p11 at 202.97-208.00 s. p01, p04, p06, p07, p08 and p09 missed p03 at 230.75-237.47 s. Counted complete local zero-HP intervals over a second with no remote zero between the first and last half-second margins. |
| Scores | All 15 recorded those deaths by 203.50 and 231.75 s respectively. Last complete 24-slot tables at or before 300 s agree exactly, 85 kills and 221 deaths. At 314 s all agree on 91 and 236. No lost score for either missed display. Comparing each log's final row mixes different end times. |
| Movement and relays | 14 movement summaries, 2,616,287 received, 1,411,998 repaired, 544,506 doubles, zero reported lost. p00 has no summary. Zero client refusals and zero server `Relay refused` or `Relay drop (invalid)`. Client queue drops are separate. All 6,617 malformed drops were before the first or after the last local snapshot. All 36 full gadget queues were before the first. |
| Wrong memory | Zero protected-value warnings (`mp_protected.c` 167), zero wide-table warnings. All 6,423 map snapshots reported `tables=1`. Five overlong collision lines took the guarded miss path (`coll_line.c` 109-125). |
| `world_missing_looks 2` | Brief. All 23 two-look runs involved dropped weapon packs. No longer disappearance. |
| `world_health_looks 115` | Persistent disagreement. From 367.51 to 482.92 s the same empty Turbo Slider had 50 HP on p00, zero on p01. Five other guests disagreed for 109-114 looks. Inside the first 300 s another empty Turbo Slider differed for 42 looks. Both exceed the five-look allowance in `netlab.py`. Cause unproven. |
| `world_two_masters_looks 1` | Three one-look overlaps on a pack and two pickups. One side had released ownership by the next look each time. Consistent with handoff. |
| `member_leaves 406` | Local callbacks during departures and teardown, starting at ~315 s. Each of 14 real guest logs counted 21 peers. The shared host and bot log counted 8 x 14, for 294 + 112. Server departures start on line 2472003, with 14 LEFT and seven AWAY in total. |
| 379 hit claims | Normal decisions in `mp_hits.c` 557-607 and 651-670. 354 passed to damage handling, 15 already handled, 10 late. Four late claims had no matching position in history and six had age zero while trust recovered. A claim records a decision on a hit. |

The three world numbers are longest runs per object across the whole log,
using the nearest guest snapshot within 600 ms of each host snapshot. Each
look is about one second apart. The host log mixes eight processes. Some
lines interleave, including 18 incomplete score rows. The long vehicle
difference is visible in the original readings on both sides.

## Rerun

Use the updated `netmany.py` and `online.py` in the configured tools folders.
Use the same machine file as `M.json`, box2 first and box1 second. The Linux
runners use the game's existing `--control` protocol. It uncaps vsync, so the
runner paces acknowledged ticks at 59.94 Hz. Each player's actions count from
its first local match probe. There is a separate arrival for a second match.
The host waits for 23 ready. If boot, login and staging exceed 210 seconds,
the run fails with the last observed counts in `machine.json` and `result.json`.
p16 boots with the others and presses JOIN 60 s after the host's first local
probe. Check its admission within five seconds and both snapshots. The run
will still fail the speed check if any client stays below 58 ticks/s.

```sh
mkdir -p .astra-tmp
export PYTHONUTF8=1 PYTHONDONTWRITEBYTECODE=1 TMPDIR="$PWD/.astra-tmp"
python -m unittest discover -s port/tools/game_checks/rac3 -p test_netmany.py
python -m unittest discover -s port/tools/game_checks/rac3 -p test_online.py
PYTHONPATH=port/tools/game_checks/rac3 python -m unittest test_netlab.CompareTest
python port/tools/game_checks/rac3/netmany.py run --machines M.json --players 17 --split 11,6 --bots 7 --late 60 --seconds 300 --tail 20 --room 24 --line lan --scenario random --seed 1 --start-timeout 210 --procs 2 --tag after --out .astra-tmp/netmany --keep-logs
```
