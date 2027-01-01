# Taunter: sound and picture

What the scene lock needs to know about each version. `V` is the video rate the recordings were made
for. The values and their reasons are the plan's; none is confirmed here yet (T0.7 measures them in
PCSX2, and a measurement wins).

The ticks are those of the picture's mode. Since #1535 the games in a 60 Hz mode run at NTSC's 60,000 / 1,001 a second, 59.94, as
the console does, and the lock goes by that: where V is 59.94 a recording has its own tempo.

| Version | Ticks a second | V | Why |
|---|---|---|---|
| `rac1-ntsc` | 60 | 59.94 | 714 recordings at 44,056 Hz, which is 44,100 / 1.001 |
| `rac1-pal` (v2.00) | 60 | 59.94 | 718 recordings at 44,056 Hz |
| `rac1-pal1` (v1.00) | 60 | 59.94, to check | disc not scanned |
| `rac1-jp` | 60 | 59.94, to check | disc not scanned |
| `rac2-ntsc` (v1.01) | 60 | 59.94 | 18 recordings at 44,056 Hz |
| `rac2-ntsc2` (v2.00) | 60 | 59.94, to check | disc not scanned |
| `rac2-pal` | 50 | 50 | blocks of 80 ticks are 1.6 s |
| `rac3-ntsc` | 60 | 59.94 | blocks of 96 ticks |
| `rac5-ntsc` | 60 | 59.94, to check | 3,242 recordings at 44,100 Hz and 28 at 48,000, none at 44,056; made for this one console mode |
| `rac5-pal` | 50 | 50, to check | the same recordings; its scenes run at 25 steps a second |
| `rac3-pal` | 60 | 60 | 80 PAL frames spread over 96 ticks are 1.6 s |

What depends on `V`: the scene lock alone (T4.4), which turns ticks run into seconds of recording. The
timeline of T2.5 does not know it: it goes by the output's 48,000 frames a second and the time of
day, and a repeatable run by the frames of a tick. The code has this table in
[`scene_report.cpp`](../../port/game/common/program/scene_report.cpp).

## Groups (T0.6)

Known from the code: groups 0, 3, 4 and 5 carry effects, 1 music, 2 speech; rac2 also uses 6 for some
speech, and so does rac3.

Every recording started in the first minute of each level, by the phase the game was in when it
opened it (measured):

| Game | Group 1, music | Group 2, opened in a scene | Group 2, opened in play | Group 6 |
|---|---|---|---|---|
| `rac1-ntsc` | 44,100 Hz | 23: 16 at 44,100 Hz, 7 at 44,056 Hz | none | none |
| `rac2-ntsc` | 44,100 Hz | 8 at 44,100 Hz | 15 at 44,100 Hz | 1 at 44,100 Hz, in play |
| `rac3-pal` | 44,100 Hz | 10 at 44,100 Hz | 17 at 44,100 Hz, and 1 in the front end | 5 at 22,050 Hz, in play |

So a scene's recording is in group 2 in all three games. The phase at its start does not tell it
apart: of the scenes below, at least 12 of rac2's 20 and 9 of rac3's 19 had theirs opened in play. The
phase on the first tick it is heard does.

## Drift today (T0.5)

The opening scenes of every level in real time, on Windows (Ryzen 7 9800X3D), a real sound device,
one run each, the three games at once. The sound against the ticks run, both from the first tick the
recording is heard; above 0 the sound is early. What the device adds after it has taken the sound is
not in it (S6), nor is the video rate (S2).

| Game | Scenes | Length | At the end: middle of the sizes | At the end: range | Largest in a scene | Of it the sound's own |
|---|---|---|---|---|---|---|
| `rac1-ntsc` | 21 | 6 to 25 s | 27 ms | -57 to +117 ms | 137 ms | 9 ms at most |
| `rac2-ntsc` | 20 | 5 to 26 s | 37 ms | -77 to +80 ms | 93 ms | 7 ms at most |
| `rac3-pal` | 19 | 3 to 25 s | 43 ms | -63 to +150 ms | 150 ms | 7 ms at most |

- **S1 is the cause here**: ticks that come late in short hitches, and are only partly
  caught up. The sound card's clock and gaps (S3 to S5) add 9 ms at most, and no gap was logged.
- In 10 of the 60 scenes the sound ends more than 45 ms early, about where people notice.
- Not measured yet: scenes longer than 26 s, a game that cannot hold its rate, a slower computer, a
  phone, and a scene with the game alone on the PC.

## Drift with the scene lock (T4.4)

The same opening scenes, 25 December 2026, both engines at the same time and three games of each, 60 s a level,
one run each, on the same PC and a USB headset; the scenes of 3 s and more. **Against the clock from the first
tick it is heard** is what T0.5 measured, now against `V`; the new engine's sound is moved on purpose there.
**Against the picture** is the engine's own number, with the device's delay in it: only the new one knows it.

| Game | Scenes | Engine | From the first tick: at the end, middle and range | Largest | Against the picture: at the end, middle and range | Largest after 4 s |
|---|---|---|---|---|---|---|
| `rac1-ntsc` | 21, 6 to 25 s | legacy | 9 ms, -39 to +1 | 48 ms | not known; some 35 ms later than the first number | |
| | | new | 19 ms, -27 to +27 | 54 ms | 5 ms, -9 to +5 | 28 ms |
| `rac2-ntsc` | 23, 4 to 26 s | legacy | 8 ms, -42 to +12 | 45 ms | as above | |
| | | new | 17 ms, -17 to +59 | 77 ms | 7 ms, -11 to +25 | 55 ms |
| `rac3-pal` | 19, 5 to 25 s | legacy | 3 ms, -43 to +7 | 47 ms | as above | |
| | | new | 18 ms, -14 to +45 | 80 ms | 10 ms, -11 to +15 | 30 ms |

- **At the start** a recording is heard 25 to 45 ms after its picture, with either engine: the sound takes that
  much longer to the ear than the picture to the screen. The new one makes up for it in the first second or two.
- **S2** took part in the 44 scenes of the NTSC versions, S3 to S6 in none: no gap, no lost device, the
  headset's clock is off by 20 ppm. **The path**: all 63 began stretched, for what the start is late, and none
  jumped.
- Four of the 63 went over 20 ms after their first 4 s: `rac1-ntsc` 12 (28 ms), `rac2-ntsc` 14 (55 ms, and 25 ms
  at its end), `rac3-pal` 22 (30 ms) and 27 (22 ms).

**What it was with those four**, each played alone on a quiet PC, five times:

| Scene | As in the table above | With the ticks read as now |
|---|---|---|
| `rac1-ntsc` 12, the second recording | 29 to 32 ms, five of five over | 16 ms |
| `rac2-ntsc` 14 | 10 to 12 ms, none over; -4 ms at the end | 9 to 13 ms in 16 of 18 with six at once, 22 and 23 ms in two; at most 11 ms at the end |
| `rac3-pal` 22 | 13 to 27 ms, two of five over | 11 ms |
| `rac3-pal` 27 | 11 to 39 ms, two of five over; 65 ms once in a later run | 11 to 17 ms |

- **It was how the loop read the ticks**, not the measurement alone. A game that is just fast enough gives its
  ticks in pairs, 31 ms and 2 ms apart. The rate was taken from the first and the last tick of a quarter of a
  second, and most of the time that was a late one behind an early one: up to 8 % too fast. The sound was driven
  ahead, and the loop, which corrects by 5 %, could not hold it. `rac2-ntsc` 14 was still being corrected as it ended (its
  tempo had gone down to 0.951), most likely against that error: that run left no trace of its ticks. In `rac1-ntsc` 12 a single late tick was taken for a picture that is late.
- Now a line is laid through all the ticks of that time, those in the middle counting most, and each tick counts
  from the time its picture does, as the window has it. `taunter_scene_sync` plays a minute of ticks in pairs:
  108 ms before, 15 ms now.

**All 63 again**, the new engine alone, three games at once:

| Game | Against the picture: at the end, middle and range | Largest after 4 s |
|---|---|---|
| `rac1-ntsc` | 5 ms, -10 to +18 | 19 ms |
| `rac2-ntsc` | 10 ms, -11 to +4 | 14 ms |
| `rac3-pal` | 8 ms, -10 to 0 | 15 ms |

All 63 are within the plan's 20 ms from their fourth second on. At their start they are not, as above.
