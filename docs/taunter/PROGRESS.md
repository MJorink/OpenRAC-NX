# Taunter: progress

Taunter is the rebuild of the port's audio: one engine for the three games, in step with the
picture. The work follows its implementation plan ("Taunter", 24 December 2026, written against
develop at 62b617c). This page says where it stands; the next session starts here.

The hard rule: nothing may be worse than before. Since [stage 8](#stage-8-clean-up) the new engine is the only one. The
stages below were written while both were there: "legacy", "the old engine", its switch `OPENRAC_AUDIO_ENGINE` and the
filter `cubic` are gone, and what a test compared with them is held by numbers now.

## Stages

| Stage | State |
|---|---|
| 0. Measure first | in progress, below: what is open needs devices, PCSX2 or the owner's ear |
| 1. One folder | done, below |
| 2. New core | [done](#the-whole-stage-t28) for bank sounds, below; to be accepted |
| 3. Quality and recordings | [done](#volumes-and-the-limiter-t35), below; to be accepted |
| 4. Output, clock and sync | [written](#stage-4-output-clock-and-sync), below; to be accepted. Open: the owner's ear, a phone, Bluetooth, macOS, Linux on a real device |
| 5. Movies, chat and space | [written](#stage-5-movies-chat-and-space), below; to be accepted. Open: a real surround device, the owner's ear for the headphones, a real match with voice chat |
| 6. PS2 fidelity | [written](#stage-6-ps2-fidelity), below; reviewed, but for [the console's levels](#the-console-s-levels), which came after. Open: `rac4`, a real console |
| 7. Effects | [written](#stage-7-effects), below; to be accepted. Open: the owner's ear, what a match has on, a phone; one effect of the plan is not made |
| 8. Clean up | [written](#stage-8-clean-up), below; to be accepted. Open: a phone, the installers, and what the owner accepts |

## Stage 0

No behaviour changes in this stage.

| Task | State | Result |
|---|---|---|
| T0.1 The bench | done | `openrac_audio_bench` ([source](../../port/tests/taunter/audio_bench.cpp)). Two runs with `--no-time` are identical. Its numbers are in [GATE.md](GATE.md) |
| T0.2 Golden files | done on Windows for `rac1-ntsc`, `rac2-ntsc` and `rac3-pal` | [`golden.py`](../../port/tools/audio_golden/golden.py) hashes the mixes of `regress.py` runs. Two runs of all 72 levels are the same bit for bit. They hold for Windows, Clang 23.1.7, RelWithDebInfo. The files are in [golden/](golden); the other versions are open |
| T0.3 Peaks | done for the same three | [GATE.md](GATE.md#peaks-t03) |
| T0.4 The "today" column | started | What the bench and the scene runs give, on Windows |
| T0.5 Drift counter | done | A log line a scene, `scene sound: ...` ([`scene_sound.h`](../../port/game/common/program/scene_sound.h)). 60 scenes measured: the cause is late ticks, S1 ([SYNC.md](SYNC.md#drift-today-t05)) |
| T0.6 Group, phase and rate of every recording | done for the opening of each level of the same three | `OPENRAC_SOUND_LOG` says them; the table is in [SYNC.md](SYNC.md#groups-t06). Later scenes and the other versions are open |
| T0.7 Scene tempo in PCSX2 | open | Needs PCSX2 and the discs |
| T0.8 miniaudio on real devices | Windows with a USB headset done ([stage 4](#stage-4-output-clock-and-sync)) | macOS, Linux, a phone and Bluetooth need devices |
| T0.9 Listening samples | started | The owner, 25 December 2026, on the pairs of stage 3, legacy against new: no difference heard in the music and speech, nor in the loud passage at the limiter. The cut that fades was unclear to them; the short loop is not judged. Of the slowed scenes of stage 4 they heard `rac1` level 1: the old one, 50 ticks stretched, 50 ticks by Sonic and 60-50-60 all sound the same to them, only the one with the lower pitch does not. So `kSlowing` stays `Stretch`, and Sonic is not needed |
| T0.10 Tests that pin today's behaviour | done | `taunter_contract` ([source](../../port/tests/taunter/contract.cpp)), 20 tests over the calls of `openrac/sound_engine.h`; the rest is pinned by `sound_engine`. Both pass on the old engine |

## Stage 1

No behaviour changes in this stage.

| Task | State | Result |
|---|---|---|
| T1.1 The folder | done | [`port/taunter/`](../../port/taunter/README.md), the libraries `openrac_taunter_formats`, `openrac_taunter` and `openrac_taunter_output` ([Taunter.cmake](../../port/cmake/Taunter.cmake)), the layering rows. The checker finds nothing to fix |
| T1.2 The moves | done | The table below. Only moves and the lines that name the files |
| T1.3 The interface | done | [`api/engine.h`](../../port/taunter/api/engine.h). The sound code of `game/common/lib/sound_engine.cpp` is `legacy/sound_engine.cpp`, body for body; the contract's file went from 1,780 lines to under 400 |
| T1.4 The switch | done | `OPENRAC_AUDIO_ENGINE=legacy` or `taunter`. `legacy` is the default; `taunter` warns and plays `legacy` until stage 2. `taunter_contract_switched` runs the contract's tests with it |
| T1.5 Docs, tests and paths | done | No tracked file outside `games/` names an old path, but for the restructure's record of when `port/audio/` was done |

| From, in `port/` | To, in `port/` |
|---|---|
| `assets/sound/` `adpcm`, `level_sounds_rac1`, `sound_bank`, `vag`, `wav` (`pss` stays) | `taunter/formats/` |
| `audio/` `limiter`, `mixer`, `reverb`, `sound_player` | `taunter/legacy/` |
| `audio/pitch` | `taunter/sequencer/` |
| `audio/` `sound_replacements`, `ui_sounds` | `taunter/library/` |
| `platform/audio.*`, `platform/audio_ring.h` | `taunter/legacy/` |
| the sound code of `game/common/lib/sound_engine.cpp` | `taunter/legacy/sound_engine.cpp` |
| `tests/audio/*`, `tests/sound/*` but `pss` | `tests/taunter/`; `audio_<name>` and `sound_<name>` are now `taunter_<name>` |

Proof, on Windows (Clang, RelWithDebInfo): `openrac_audio_bench --no-time` prints the same before
the stage and after each of its commits, the hashes of its mixes included, and every test of the
sound passes before and after.

The golden runs match too: all 72 levels of `rac1-ntsc` (19), `rac2-ntsc` (26) and `rac3-pal` (27)
have the same mix bit for bit before and after the stage, and the same game trace tick for tick.

The golden files were made again from `develop` (25 December 2026) before that comparison. Two levels
had changed since stage 0, both in `rac3-pal` and neither by Taunter:

- 08, one sample by the smallest step: a looped tone that has faded to silence now ends (#1495).
- 11, four stretches of up to 2 s: the level runs its own copy of a routine that level 1's had stood
  in for (#1486), so the game's random numbers fall differently and its sounds get other pitches.

A build with both changes undone gives the old files again. A change to `develop` that alters the mix
on purpose does this each time: make the files again from `develop` first, then compare.

## Stage 2

The new core grew beside the old engine. It plays with `OPENRAC_AUDIO_ENGINE=taunter` alone, a switch for
developers; without it the legacy engine plays, as before.

| Task | State | Result |
|---|---|---|
| T2.1 Command lanes, events, retired objects | done | [`lanes.h`](../../port/taunter/control/lanes.h), [`events.h`](../../port/taunter/control/events.h), [`lent_objects.h`](../../port/taunter/control/lent_objects.h) over one [`spsc_queue.h`](../../port/taunter/control/spsc_queue.h). `taunter_lanes` and `taunter_events` pass, on Linux under the thread sanitizer too. No engine uses them yet |
| T2.2 Registry and all bank-sound answers | done | [`registry.h`](../../port/taunter/control/registry.h), [`commands.h`](../../port/taunter/control/commands.h), [`snapshot.h`](../../port/taunter/control/snapshot.h). `taunter_registry` asks it and the legacy engine the same 120,000 things in eight made-up games: every answer, save state and sample is the same. The contract's tests pass on it, with a [stand-in](../../port/tests/taunter/stand_in_mixer.h) for the mixer and the legacy engine's recordings and mod sounds. |
| T2.3 Sequencer, split into small files | done | [`sequencer/`](../../port/taunter/sequencer): `sequencer`, `script`, `grains`, `lfo`, `library`, `voices`, `volume`, `random`. `taunter_grains` tests each grain by itself; `taunter_sequencer` plays 960 random scripts in it and in the legacy player, sample for sample the same. So are all sounds of all banks of three discs ([below](#every-sound-of-three-discs-t23)). It plays on the legacy voices until T2.4; no engine a game can run uses it yet |
| T2.4 One voice type, buses, the port's pool | done | [`dsp/`](../../port/taunter/dsp) (`voice`, `envelope`, `sample`, `resampler`) and [`mix/`](../../port/taunter/mix) (`mixer`, `bus`). With the filter of today it gives the legacy voices' samples to the last bit: random tones and envelopes in `taunter_voices`, scripts in `taunter_sequencer`, and every sound of three discs. `taunter_buses` checks the pools and the buses. 48 voices take 1.14 % of a core, where the legacy ones take 1.25 % (Windows, the middle of five runs). |
| T2.4b Loading banks for the new core | done | [`bank_loader.h`](../../port/taunter/control/bank_loader.h): from memory, from the disc and out of a save state, with the packs' sounds in place of their own. `taunter_bank_loader` asks it and the legacy engine the same on a made-up disc with made-up packs: the same handles, save states and samples. No bank takes longer to load than in the legacy engine, and the samples take half the memory ([below](#loading-a-bank-t24b)). |
| T2.5 Timeline, stamped commands, repeatable mode | done | [`timeline.h`](../../port/taunter/control/timeline.h), and [`renderer.h`](../../port/taunter/mix/renderer.h), which lets each command act at its own frame. On a made-up device a sound begins equally late every time, to the frame ([below](#when-a-sound-begins-t25)): `taunter_timeline`. Runs without a device repeat bit for bit and give the legacy engine's samples: `taunter_repeatable`. |
| T2.6 Reverb and limiter as effects | done | [`effects/reverb.h`](../../port/taunter/effects/reverb.h) and [`mix/limiter.h`](../../port/taunter/mix/limiter.h). `taunter_effects` runs both against the old ones: every type, delay, feedback, depth and glide, changes at any moment, blocks of any length, and every sample is the same. A reverb is made on the game's thread and lent, so the mixer thread allocates nothing any more. |
| T2.7 The guard on the mixer thread | done | [`realtime_guard.h`](../../port/tests/taunter/realtime_guard.h) ends a test in which the mixer thread uses the heap, takes a lock, logs, touches a file, throws or calls the system ([below](#what-the-mixer-thread-may-not-do-t27)). It is in every test of the new core, the contract's included, and in no build of the port |
| T2.8 An engine a game can run | done | [`new_engine.h`](../../port/taunter/control/new_engine.h): bank sounds from the new core, recordings and mod sounds from the legacy engine. All 72 levels of three versions give the golden hashes and the legacy engine's game traces ([below](#the-whole-stage-t28)) |

## Stage 3

| Task | State | Result |
|---|---|---|
| T3.1 Clean and Original filters | done | [`dsp/resampler.h`](../../port/taunter/dsp/resampler.h): Clean, the default, with sums for SSE2, AVX2 and NEON; Original, the console's; and today's curve for tests. Every row of the plan's quality table is met ([below](#the-filters-t31)). Recordings have them since T3.2. Only with `OPENRAC_AUDIO_ENGINE=taunter` |
| T3.2 Decode worker, rings, loop, chain, stereo pair, pack files | done | [`streams/`](../../port/taunter/streams) and [`control/recordings.h`](../../port/taunter/control/recordings.h). All 10,069 recordings of three discs, read in pieces, are the same as decoded whole. `taunter_streams` plays 12 minutes of made-up games in the new engine and in the legacy one: every answer and every sample is the same. No call about recordings waits any more ([below](#the-recordings-t32)) |
| T3.3 16-bit samples, filter tails for loops | done | Both came with the voice (T2.4) and the filters (T3.1): [`dsp/sample.h`](../../port/taunter/dsp/sample.h) keeps 16-bit frames with 15 before the first and 31 after the last, which in a loop are the loop again. Now `taunter_resampler` holds every length from 1 frame on to it, and `taunter_streams` does the same for recordings: a loop shorter than the filter, alone or behind an intro, is the same as one written out |
| T3.4 Fades of chapter 10 | done | [`dsp/ramp.h`](../../port/taunter/dsp/ramp.h) has the plan's numbers, [`mix/tail_buffer.h`](../../port/taunter/mix/tail_buffer.h) what is left of a sound that was cut. `taunter_clicks` finds no click in 19 kinds of event at 50 moments each, where the legacy engine's way clicks in nearly all; a sound's first frames are the same with and without ([below](#no-clicks-t34)) |
| T3.5 Limiter with look-ahead, new volumes and settings | done | [`mix/limiter.h`](../../port/taunter/mix/limiter.h), [`mix/master.h`](../../port/taunter/mix/master.h) and the buses' volumes in [`mix/mixer.h`](../../port/taunter/mix/mixer.h). `taunter_volumes`: at 100 the mix is the one before to -128 dB ([below](#volumes-and-the-limiter-t35)). The menu shows the settings only while the new engine plays |

## Choices made

- The bench is in `port/tests/taunter/`, not `port/tools/audio_bench/` as the plan has it. It prints
  to the console and defines the host globals the engine reads, which the conventions allow in tests
  only; `render_bench.cpp` is there for the same reasons. It shares its made-up sounds with the
  tests.
- The bench measures a bank sound's quality through one voice of the mixer, with a decoded sample.
  Through a bank file the ADPCM's own error, the same for any engine, would hide the filter's.
- The voice chat did not move in stage 1, and `openrac_taunter_voice` and a CMake file of miniaudio's
  own do not exist yet: no task of the stage names them, and nothing but the voice chat uses
  miniaudio. They come with the code that needs them, miniaudio in stage 4 and the voice's sound half
  in stage 5.
- What moved keeps its namespace (`openrac::audio`, `openrac::assets`, `openrac::platform`), so that
  the diff is moves. New code is in `openrac::taunter`.
- The reverb and the limiter are in `legacy/`, though the plan has files of those names in
  `effects/` and `mix/`: stage 2 writes them anew. `pitch`, `ui_sounds` and `sound_replacements` are
  in their final places.
- `assets/sound/pss` decodes ADPCM, so `assets` may include `taunter/formats`. The plan's layering
  names `media` and the extractor alone.
- `api/` is not yet the only way in: the host program still includes the formats, the limiter, the
  output and the menu's sounds directly. Stages 2 to 5 give each a place in the engine.
- The engine is made by the contract's file at its first call, as the old one was; `program/sound.cpp`
  owns it once there is a device to own (stage 4).
- The engine reaches the disc and the mods folder through functions it is given
  (`taunter::Host`), since the game's side is above it in the layers.
- The contract's calls go through `c_boundary::call`, as the plan has it: an exception that ended the
  program before is now logged, and the call gives its failure value.
- The contract test uses `openrac/sound_engine.h` alone, so that the new engine is judged by the same
  program.
- The mixer counts what is in each lane when a quantum starts and leaves what comes later to the next
  one. Else the order across lanes would depend on when it looks.
- A command with a frame before its lane's last one counts as that one's. So a lane is always in
  frame order, and the mixer merges three heads and never sorts.
- A command that comes late acts at the start of the next quantum.
- A command's frame may be 100 ms past what is mixed at most (`kMostAhead`, a START VALUE); one
  further off counts as that far. A command waits for its frame and its lane waits behind it, so a
  wrong frame, from before a device change say, would else hold a stop back for as long as it is
  wrong. The mixer's count of frames never goes back, whatever a device does.
- A full lane keeps what the mixer will have to do, not all that was asked
  ([`waiting_commands.h`](../../port/taunter/control/waiting_commands.h)): a value set again
  replaces the one that waits, a cut drops what waited for the sounds it cuts, a bank unloaded
  before the mixer saw it goes back with its sounds. So it is bounded, at about 4,400 commands, and
  a stop goes only with its sound. Nobody drains the lanes while no mixer runs; T4.3's timer, which
  mixes without a device, will.
- 1,024 sounds may be there at once, 40 times the peak. More only come together while no mixer runs;
  a play then answers 0, as at an instance limit, and the log says so once.
- A bank that cannot be lent (128 are loaded, or the mixer still has 1,024) answers 0, as a damaged
  file does, with a warning in the log. The handle is not used up, and plays from bank 0 answer 0.
- A sound the game released is over for it once its end is heard, as in the legacy engine. The
  plan's chapter 9 has it over at its end in the mix, "without waiting for the ring", 20 ms earlier;
  its chapter also asks for today's answers, and those are kept. One the game stops after its end in
  the mix is over at once, in both.
- The mixer's events carry the number of the last save state loaded: handles start again there, and
  an end from before must not be taken for a new sound's.
- With the `cubic` filter, which is for the golden files, all volume groups are on one bus. With several
  the voices are added in another order, which changes a float's last bit, and the hashes could not be the
  proof. With the others each group is on its own bus since T3.5.
- Until stage 4 the new engine plays through the legacy output, which has no clock: a command acts at the
  next quantum, as today. What T2.5 brings is heard with the new output.
- A sound call from another thread than the game's does nothing, answers 0, and is said once in the log.
  There is none ([below](#the-whole-stage-t28)). The legacy engine took them.
- What a sound's script leaves out is in the log with `OPENRAC_LOG=verbose`, once a kind.
- Only the game thread lends objects, 1,024 at most, and it owns them all along: what is still out
  when the engine goes is freed then, wherever it is.
- The event queue has 4,096 slots. `Unsupported` and `Underrun` are for the log alone and may use
  1,024 of them; what is beyond is counted. The others have 3,072 slots of their own:
  one for each sound (1,024 at most) and lent object (1,024) there is, two for each stream.
- The mixer has a place for 1,024 scripts, one for each sound the registry can have started, where the
  plan starts with 512: so a sound the game has a handle for always has a script, and there is no
  answer to give for one that has not. Should it happen all the same, the sound ends at once.
- A script that runs 4,096 grains without time passing is ended, and counted. It is a loop with no wait,
  in which the legacy player never returns. The most in the three games is 251.
- Child sounds are the mixer thread's alone, in 64 places beside the registry's 1,024, so no sound of the
  game gives way for one ([stage 6](#stage-6-ps2-fidelity)).
- What a sound's script leaves out is told to the game thread once a kind (`Unsupported`), and counted.
- A sound's `Ended` carries the frame its quantum ends at, as the legacy engine counts it, not the
  script tick's.
- **Who decodes, and who owns.** The thread that loads: a `Sample` is whole and decoded before the
  mixer hears of it, in 16 bits, half of what the legacy player keeps. The game thread owns it (a
  bank's are in its `LoadedBank`); a voice only points to it, and lets go of it at its end,
  whichever way it ends. So the mixer thread never frees one, and there is no moment at which a bank
  sound's data is missing. The mods' sounds will come the same way, whole (T5.3), a pack's as part
  of its bank (T2.4b). Recordings are the one source that can come late: the decode worker fills a
  ring, and one that runs dry fades out, waits and fades in (T3.2, the plan's chapter 11).
- **The port's 48 voices are shared out by bus**: 2 effects, 4 music, 6 speech, 2 movie, 8 menu, 16
  mods, 10 chat (START VALUES but for the mods' 16, which their interface promises). A bus with none
  left does not start the sound and says so; nothing that plays gives way by itself. The game does
  not notice: its bank sounds have their own 48 voices with the library's own rule, and of its
  recordings, which will play on the port's, two at once is the most measured.
- **A voice of the port's is named with the sound on it** (`PortVoice`: the place, and which sound there
  it is). Its place is free for another once the sound ends, so an owner that changes or cuts its
  sound late, as the mods' and the menu's may, changes nothing. `taunter_buses` holds the mixer to it.
- A bank is loaded whole by the game's thread, as today, and not by a worker: the game gets its handle
  from the call and may play from it in the same tick.
- A pack's sounds go into a bank through the legacy player's own `replace_sound_sample` and
  `SoundReplacements`, so there is one place that says what a replacement does. It moves out of
  `legacy/` when that goes.
- A bank keeps its file without the pack's sounds, for the save states, and lets go of the ADPCM once it
  is decoded.
- A bank whose head says it is over 64 MiB is none. The legacy engine asks the disc for all of it first.
- **What one tick asks for acts at one frame**, that of its first call, as long as the mixer has not
  come to it. Else a sound would begin a few samples before the volume the same tick then gives it.
- A command acts in the middle of a quantum: the mixer cuts the quantum there.
- The timeline follows its line by itself when the output says nothing. So the mixer goes on without
  a device, and no commands gather.
- A mixer more than 200 ms behind (START VALUE) does not catch up: the computer has slept.
- During a hold the frames go on and commands act, on sounds that stand still. So the lanes do not
  fill during a load, and a sound that had ended just before the hold is over for the game once it
  is heard. The legacy engine says so only after the hold.
- **Who ticks a lane.** `CommandLane::tick()` belongs to the lane's own sender. The game's is ticked by
  `Registry::tick()`. The menu runs on the same thread and ticks its own once a picture, also while it
  holds the game and the game does not tick (T5.2). The voice chat's worker ticks its own once a round
  of its loop (T5.3). No thread ticks another's.
- A reverb is one lent object with its lines, its filter and its depth. A new type, or a new length of
  an echo, is a new one: that cuts the tail, as today. New numbers for the same type change the one
  that is there.
- The mixer may have 8 reverbs at once (START VALUE), each up to 560 KB. More come together only while
  no mixer runs; the last one set then waits, and `Registry::tick()` sends it when one is back.
- The plan's `Effect` interface and its table come with the second effect ([stage 7](#stage-7-effects)). With one effect
  they would only be in the way.
- `OPENRAC_AUDIO_REVERB=0` holds for the new core too.
- The guard ends the program at once and on the spot, instead of counting: a test cannot forget to ask,
  and the name of the call is the first thing one wants to know.
- With several buses the voices are added in another order than in the legacy mixer, which changes
  the last bit of a float, 120 dB below the sound. The comparisons use one bus, and are exact.
- Clean is what the new engine plays with. `OPENRAC_AUDIO_FILTER` names another, for developers and tests:
  `original`, or `cubic`, the legacy engine's, without which the golden files cannot hold. The player's
  setting is T3.5's.
- Clean's window (Kaiser, beta 10) and its highest tone (95 % of what a sample has) are START VALUES of
  this task: the plan leaves them open. They take 0.1 dB of a tone of 18 kHz in a sample at 44.1 kHz and
  0.7 dB at 19 kHz.
- Clean has 32 frames at every speed, as the plan says. Faster than the output's rate its cut-off is
  lower, in eighths of an octave, but also less sharp: see the folding below. Twice the frames at twice
  the speed would keep it sharp at twice the cost.
- A loop is read on past its end for as many frames as the filter looks back, and only then goes back:
  so what lies before it there is the loop itself, and there is no seam. Cubic goes back at the end, as
  the legacy engine does.
- Original has plain C++ alone, as the plan's table says: four whole-number products have nothing to win
  from SIMD that is worth a second version. It costs about what today's curve does.
- Original rounds a voice's speed to 1/4096, as the console does. A sound's end can move by a few
  frames with it. Clean and Cubic end every sound at the same frame.
- Every command sets something to a value, and none adds to what is there. That is what lets a later
  one replace an earlier.
- The drift is measured against the tick rate, not `V`: `V` is not confirmed yet, and what it adds is
  arithmetic, 1 ms a second for 59.94.

## Decided by the owner

- **Which recordings a scene locks** (25 December 2026): a recording is locked to the picture on the
  first tick it is heard in a scene, when it is in a scene group, and not only when the game says
  "scene" as it starts. In rac2 and rac3 many scene recordings (at least 21 of 39 measured) are opened
  while the game still says "play" and are first heard in the scene. This replaces the rule of the
  plan's chapter 13; no decision of chapter 5 changes.

## When the answers are given (T2.2)

The legacy engine answers under a lock: a call waits until the block being mixed is done, up to 5
ms, and then sees it whole. The registry never waits, and answers from the events it has. The two
differ in one thing: a sound that ends in the block being mixed at that moment is still there for a
call made during it. That is the answer the legacy engine gave a call made just before the block, so
it is none the games have not had, at a moment they could not choose before either. A command acts
at the start of the next block, as a call under the lock did. With `OPENRAC_AUDIO_TICKED` nothing is
mixed during a call, and the answers are the same tick for tick.

## When a sound begins (T2.5)

From the game's call to the moment the sound leaves the ring; what the device adds after that is the
same in both. 400 sounds on a made-up device ([`fake_device.h`](../../port/tests/taunter/fake_device.h)),
in the new core; "before" fills the ring and takes commands as the engine of before Taunter does.

| The device asks for | Ticks a second | Before | On average | New |
|---|---|---|---|---|
| 480 frames, 10 ms (Windows) | 60 | 20.0 to 29.9 ms | 25.2 ms | 19.0 ms, always |
| the same | 50 | 24.9 to 27.9 ms | 26.4 ms | 19.0 ms, always |
| 256 frames, 5.3 ms | 60 | 16.0 to 24.5 ms | 20.6 ms | 19.0 ms, always |
| the same | 50 | 19.9 to 22.9 ms | 21.4 ms | 19.0 ms, always |
| 960 frames, 20 ms | 60 | 26.6 to 42.8 ms | 34.7 ms | 29.0 ms, always |
| the same | 50 | 39.9 to 42.9 ms | 41.4 ms | 29.0 ms, always |

- The 19 ms are the plan's: 14 ms of ring and 5 ms of command lead (chapter 12, "Ring and delay").
  The limiter's look-ahead (T3.5) makes them 20 ms.
- With requests of 5.3 ms the luckiest sounds began up to 4 ms sooner before; the average did not.
- With 20 ms requests the ring has to hold one and a little more. The test takes 4 ms more; T4.3
  decides.

| What happens | What the sounds do |
|---|---|
| Ticks come late, and are caught up | Each is as late after its call as ever. Ticks caught up 1 ms apart sound 1 ms apart, as before |
| The menu holds the game, or it loads without a tick | They stand still. A stop acts; a sound started then begins with the end of the hold, as before |
| Faster than real time | They follow the calls; nothing piles up |
| The device changes, or is gone | The mix goes on. The new device's ring sets the delay |
| The computer sleeps | The time asleep is left out, and what played goes on. Sounds asked for in the first moment may be up to 0.1 s late |
| A save state is loaded | Nothing from before is left; a sound asked for right after it is as late as ever |

What stage 4 has to keep for this to hold:

- `Timeline::follow` takes a position as it is. The device's own positions jump about, so T4.2's
  smoothed clock has to stand in between. The frame it gives is the one before a request, not after.
- The mixer mixes `quanta_due()` whether or not the ring has room: without a device the frames are
  dropped (T4.3), and the ring's count goes on.
- With 10 ms requests the 14 ms ring leaves the mixer 4 ms to be late in; today it has 10 ms (T4.3).
- The plan's chapter 12 also says that button to sound must not be later than today on the same device.
  With 5.3 ms requests the average is not, but the earliest sounds began up to 4 ms sooner before, and
  the limiter adds 1 ms. So T4.3 measures it on real devices, the old output against the new, with the
  average and the spread (G5). If one is later, the owner decides.

## The whole stage (T2.8)

The plan: "Done when repeatable runs with the test-only filter equal the golden hashes for bank sounds,
game answers are the same tick for tick (port/tools/regress), and the game thread never waits."

**Hashes and answers.** All levels in the repeatable mode, on Windows, 25 December 2026, with `develop` at
a52f864c0 merged in. The mix is the bank sounds of the new engine with the legacy engine's recordings.

| Version | Levels | Legacy against the golden files | New against the golden files | Game traces, new against legacy |
|---|---|---|---|---|
| `rac1-ntsc` | 19 | 0 different | 0 different | the same bytes |
| `rac2-ntsc` | 26 | 0 different | 0 different | the same bytes |
| `rac3-pal` | 27 | 0 different | 0 different | the same bytes |

No level needed the plan's exception for a last bit.

**In real time**, `rac1-ntsc` level 3, `rac2-ntsc` level 4 and `rac3-pal` levels 2, 5 and 7 for 65 s each
on a real sound device, silent, first with one engine and then with the other. The guard was linked into
the new engine's programs for it, and a call put in on purpose ended such a program. No crash, no hang,
no gap and no word from the guard. Of the lines `OPENRAC_AUDIO_STATS` gives every 10 s, 30 for each
engine, the loudness (RMS) differs by 0.1 dB at most and the peak by 0.3 dB, the most voices, sounds and
calls by one at most: two runs in real time are never the same to the tick. The loudest stretch:

| Level | Engine | Peak | RMS | Voices | Recordings | Sounds | Calls a tick |
|---|---|---|---|---|---|---|---|
| `rac1-ntsc` 3 | legacy | -3.5 dBFS | -17.0 dBFS | 14 | 2 | 16 | 16 |
| | new | -3.5 dBFS | -17.0 dBFS | 14 | 2 | 16 | 16 |
| `rac2-ntsc` 4 | legacy | -2.8 dBFS | -14.8 dBFS | 12 | 2 | 12 | 13 |
| | new | -2.8 dBFS | -14.8 dBFS | 12 | 2 | 12 | 13 |
| `rac3-pal` 5 | legacy | 2.5 dBFS | -12.3 dBFS | 11 | 2 | 8 | 11 |
| | new | 2.4 dBFS | -12.3 dBFS | 11 | 2 | 7 | 11 |

**The game's thread never waits** in a call about a bank sound: `taunter_game_thread` makes them against a
mixer that never rests, with the guard on the game's thread. Loading a bank is not among them; it reads
the disc and logs, as before. Calls about recordings, and the group calls that are for both, waited for
the legacy engine's lock until T3.2; now they are in the same check.

### Which threads call

| Caller | Thread |
|---|---|
| `game/common/lib/snd.c`, `kernel.c`, the games' `host/` files | the game's: the game's code runs on one thread, `CreateThread` of its kernel starts none |
| `main.cpp`, `program/vsync.cpp`, `movie.cpp`, `scene_sound.cpp`, `sound.cpp`, `frontend/interpolation.cpp` | the game's. On Windows the program is a fiber of it |
| The mods' SDK: `sound_load`, `sound_play`, `sound_set`, `sound_stop`, `hero_sound_play`, `moby_sound_play`, savestates | the game's: "Everything runs on the game's thread" (`openrac_mod.h`), and none of these says "any thread" |
| The output (`program/sound.cpp`): `openrac_sound_render_float`, `openrac_sound_limited` | the output's own |
| `openrac_sound_stop_readers` | whoever ends the program; the legacy recordings' alone |

The threads there are besides (drawing, reading ahead, rac3's network, the voice chat, the control
program's reader) make no sound call. A mod's own thread that calls the SDK breaks its rule already; the
mods' sounds stay with the legacy engine, whose lock takes such a call, until stage 5 (T5.2 has to see to
it).

## Stage 4: output, clock and sync

The new engine has its own output now and keeps a scene's recording with its picture. The legacy engine and
its output are as they were, and still the default.

**The output (T4.1, T4.3).** One interface, `Device`, with miniaudio (the default), SDL3
(`OPENRAC_AUDIO_OUTPUT=sdl`, and iOS) and the tests' made-up device behind it. The device asks on its own
thread and gets what is in the ring; the mixer fills the ring by the timeline; a worker opens and closes. The
numbers are the plan's: 14 ms of ring, one request more after a gap, 60 ms at most, one step back after 60 s
without; a device is dead after 1.5 s without a request, the wait doubling to 30 s; without one a timer takes
the frames, so the sounds and the game's answers go on. A named device that vanished is taken again when it
returns; there is no setting that names one yet.

| Made-up device | What happens (`taunter_device`) |
|---|---|
| Asks up to a period late, or in bursts | no gap; the ring grows when it has to |
| Asks for nothing any more | opened again after 1.5 s, then after 3, 6 ... 30 s |
| Lost, or cannot be opened | the mix goes on by the timer; back with a fade of 5 ms at the place the mix is at |
| Its clock is off, by 200 ppm to 8 % | the timeline follows it, no frame is twice there or left out |
| Says nothing, or wrong things, of its position | thrown away; the clock goes by what the device was given |

**Gaps, and who runs first.** With every core at work the mixer has 4 ms to be late in; the legacy one has 10.
Both had the same priority, below the real-time range, and so had miniaudio's thread; SDL's thread for the device
is in that range by Windows' multimedia scheduler ("Pro Audio"). Now both of ours are too. `rac3-pal` 5 in real
time, among five games at full speed, compilers on Windows and in WSL, and busy loops; the old and the new
priority ran at the same time, the legacy engine by itself after them:

| | Runs | Together | Runs with a gap |
|---|---|---|---|
| New engine, the priority as it was | 3 of 31 min, 9 of 8 min | 168 min | 11 of 12, one of 1.0 ms each; the ring has grown then |
| New engine, now | the same | 168 min | none |
| Legacy engine | 3 of 30 min | 90 min | none |

So the ring stays at 14 ms, and no other size was tried. Busy loops alone gave no gap even with the
priority as it was (90 min).
On a Linux desktop SDL asks RealtimeKit when the system refuses, as for the legacy mixer; that is not tried on a
device. On macOS SDL asks for a fixed priority of 37, by its code, and ours for the class of what the user waits for; nothing
was changed or tried there.

**The clock (T4.2).** `HeardClock` makes a line of the system's word: Windows `IAudioClock`, macOS the
device's latencies, Linux PulseAudio's or ALSA's delay, Android AAudio's timestamps. It never goes back. With
5 ms of noise, wrong readings among them, and a clock off by up to 500 ppm it is within 0.9 ms after 3 s
(`taunter_clock`). Only Windows was tried on a real device: within 0.04 ms of even.

**When a sound begins, on a real device.** From the game's call to Windows' mixer, an inaudible tone found in a
recording of what the device gets (`openrac_taunter_call_to_sound`; HyperX Cloud III, 10 ms requests; 6 starts
of each, in turn, 12 sounds a start):

| Ticks a second | Legacy, by start | Middle | New, by start | Middle |
|---|---|---|---|---|
| 60 | 25.5, 25.6, 25.7, 26.3, 35.5, 35.5 ms; within a start over 7 ms | 26.0 ms | 23.9 ms five times, 24.9 ms; within a start 0.1 ms | 23.9 ms |
| 50 | 24.0, 24.5, 24.6, 24.6, 33.8, 34.8 ms | 24.6 ms | 23.9 ms five times, 24.9 ms | 23.9 ms |

- At first it was 33.9 ms, later than the legacy engine: miniaudio asks for the next period as soon as it has
  written one, and keeps it until there is room. Now the frames are taken when there is room, on Windows. On
  ALSA miniaudio works the same way; that is not looked into.
- The open question of T2.5, devices that ask every 5.3 ms: none is here, and Windows' mixer does not go below
  10 ms on this one. On the made-up device it is 20 ms with the limiter, always, against 20.6 ms on average at
  60 ticks and 21.4 ms at 50 before: not later on average. A lucky sound was up to 4 ms sooner before.

**The scene (T4.4).** The loop is the plan's chapter 13 (`control/scene_lock.h`), and gives the numbers of its
table. A recording of group 2 is locked on the first tick of a scene on which it is heard, by the owner's
decision, and measured from the tick that started it. `taunter_scene_sync` plays a recording with a short tone
every half a second through the whole engine and a made-up device, and compares when each tone leaves the
speaker with when its picture is there:

| Cause | At most, once settled | Afterwards | The plan's target |
|---|---|---|---|
| S1, a sixth slower | 45 ms | under 20 ms after 3 s | 60 ms, 20 ms after 3 s |
| S1, half as fast | 212 ms | 14 ms after 4 s | about 230 ms, 20 ms after about 4 s |
| S2, 0.1 % too fast, 88 s | 14 ms | does not grow | 20 ms |
| S3, 200 ppm either way, 88 s | 14 ms | does not grow | 20 ms |
| S4, the mixer 80 ms late | 79 ms | 17 ms after 3.5 s | back to 20 ms |
| S5, no device for 2 s | 25 ms | 16 ms after 2 s of sound | back to 20 ms |
| S6, a device 200 ms later | 23 ms in the 4th second | 13 ms | 20 ms after about 4 s |
| S6 and S1 | 67 ms | 11 ms after 3 s | 80 ms |
| S7, the same call at any moment | heard within 0.1 ms | | |
| Ticks in pairs, 60 s | 15 ms | does not grow | 20 ms |

These are the worst of 50, 59.94 and 60 ticks; the three differ by 5 ms at most. With nothing done the first row
is 977 ms.

- **How it is slowed**: by a stretcher of our own (`dsp/stretch.h`), the owner's choice by ear of 26 December 2026. It
  plays the recording as it is, and every now and then repeats a stretch of 2.5 to 17 ms, or leaves one out, where
  the sound is most like what follows: one beat of a voice. It is measured below as "own period". It does that rather
  where it is quiet, not where something begins, and at the latest when it is 10 ms from its place, 12 ms where
  something begins. Both sides go on from the same place. It takes 0.2 % of a core while it works, 0.05 ms in its
  longest quantum, and 0.1 MB, twice, made with the engine. `kSlowing` in `control/scene_lock.h` is the place to
  choose the pitch that goes with the tempo instead. It took the place of Signalsmith Stretch 1.4.0, whose two
  libraries are gone.
- <a id="the-place-of-the-beats"></a>**Its place and the picture's**: a stretcher that moves by whole beats is up to half a
  beat beside its place, and that must not come on top of the scene's error. So the loop still steers the place the
  tempo has, and the stretcher is told of the loop's error and keeps its beats around the picture, up to 10 ms from
  that place. What the log, the overlay and the numbers here say is where the sound is, beats included; the tones
  `taunter_scene_sync` finds in the mix say the same. Back to the plain recording it slides at 0.3 %, 5 cents, and
  goes over when it is there to the frame.

  | Cause, the worst of 50, 59.94 and 60 ticks | Stage 4: at most, then settled | Now |
  |---|---|---|
  | S1, a sixth slower | 46 ms, 12 | 41 ms, 3 |
  | S1, half as fast | 211 ms, 14 | 208 ms, 12 |
  | S2, 0.1 % too fast, 88 s | 11 ms | 5 ms |
  | S3, 200 ppm either way, 88 s | 12 ms | 6 ms |
  | S4, the mixer 80 ms late | 78 ms, 17 | 68 ms, 8 |
  | S5, no device for 2 s | 15 ms, 13 | 5 ms, 3 |
  | S6, a device 200 ms later | 21 ms, 11 | 13 ms, 5 |
  | S6 and S1 | 68 ms, 10 | 63 ms, 9 |
  | Ticks in pairs, 60 s | 14 ms | 11 ms |
  | Paused for 2 s | 11 ms, 10 | 15 ms, 15 |

  In the games, the opening scenes of 5 s and more, in real time on a USB headset, three games at once, against the
  picture. Stage 4's numbers have the place the tempo gives, these the place that is heard:

  | Game | Scenes | Stage 4: at the end, middle; largest after 4 s | Now |
  |---|---|---|---|
  | `rac1-ntsc` | 21 | 5 ms, 19 ms | 5 ms, 20 ms |
  | `rac2-ntsc` | 22 | 10 ms, 14 ms | 3 ms, 14 ms |
  | `rac3-pal` | 19 | 8 ms, 15 ms | 4 ms, 16 ms |

  None is over 20 ms and none jumped. With a reach of 12 and 16 ms in place of 10 and 12 two scenes had 21 ms.
- <a id="the-metallic-scene"></a>**The metallic scene**: with the stretcher's own preset, blocks of 120 ms and a new one
  every 30, the owner heard a `rac2` scene at 50 ticks as metallic and robotic. The way to the stretcher was right:
  the recording is 44.1 kHz mono, in 24 s it began once, never ran dry and never changed path but at the start; the
  tempo was the 0.834 due, and the place held within 10 ms. What was lost is the voice's pulses, the beat of its
  pitch in the tones from 2 to 6 kHz. Of their depth is left, in four scenes of `rac2` and `rac3`: 50 to 57 % with
  120 ms, 69 to 73 % with 40 ms, 96 to 99 % with Sonic. Of the original, these three and a slower play without
  stretching, the owner heard no metal in the original and chose the 40 ms.
- **What the short blocks cost**, at 50 ticks, against 120 ms:

  | What | 120 and 30 ms | 40 and 10 ms |
  |---|---|---|
  | One tone, 40 to 3,000 Hz, also at 45 and 55 ticks and 60-50-60 | within 0.2 cents | within 0.7 cents |
  | A made-up voice of 160 Hz and more | keeps its pitch | keeps its pitch |
  | The same of 80 to 130 Hz | keeps its pitch | **3 semitones lower**, as if only played slower |
  | Real recordings with deep tones, six looked at | all within a semitone | five the same; in one, `rac3-pal` 0x201ba2, 24 % of the deep pieces are not |
  | A steady 60 Hz under the `rac2` scene, at 0.15 of full scale: its quietest 5 % | -1.0 dB | **-8.7 dB** |
  | The same at 0.05 of full scale: in the middle, its quietest 5 % | -0.8, -5.9 dB | **-5.6, -16.1 dB** |
  | Music, a pair of sides: under 150 Hz | -0.5 dB | -0.7 dB |
  | Its tones' error, 40 ms pieces | 0.7 dB | 1.5 dB |
  | Its width, and the likeness of its sides | off by 0.12 dB, 0.011 | 0.24 dB, 0.020 |
  | One of them at work | 0.88 % of a core | 0.83 % |

  Overtones nearer to each other than some 100 Hz are one to blocks so short. Only the speech groups are ever
  stretched, never the music beside them. A sample of that deep voice is with the owner.
- <a id="one-way-for-every-voice"></a>**One way for every voice** (26 December 2026): the owner heard the 40 ms blocks as good
  for the usual voices and too robotic for a deep one. Measured at 50 ticks on that scene, on the `rac2` one and on
  made-up voices; "own period" is the splicer of ours that the engine has since:

  | What is left | 120 / 30 | 40 / 10 | 80 / 20 | Sonic | Own period |
  |---|---|---|---|---|---|
  | Beat at its own pitch, made-up voices of 80, 95, 110, 130 Hz | 0.49 to 0.61 | 0.06 to 0.17 | 0.35 to 0.84 | 0.80 to 1.00 | 1.00 |
  | Pulses, usual scene and deep scene | 0.58, 0.50 | 0.71, 0.75 | 0.61, 0.53 | 0.98, 1.00 | 0.99, 0.99 |
  | Deep pieces within 0.4 of a semitone, alone and with music under them | 100, 100 % | 75, 97 % | 100, 100 % | 100, 94 % | 100, 100 % |
  | Steady 60 Hz under the `rac2` scene, its quietest 5 % | -1.0 dB | -8.7 | -1.3 | -21.1 | -9.6 |
  | Music: its tones' error | 0.73 dB | 1.52 | 0.76 | 0.68 | 0.67 |
  | Attacks heard, of 30 short ones | | 54 | | 30 | 30 |
  | One at work | 0.9 % of a core | 0.8 % | 0.8 % | 0.03 % | 0.3 % |

  Middle blocks of 55 to 90 ms suit neither: below 80 ms a deep voice loses its pitch, and from there on the usual
  one is back near what was metallic. Of blocks chosen by the recording there was no need. The owner picked our own.
  From the engine itself it measures as that sample did, on the usual, the deep and the `rac3` scene: pulses 0.99 to
  1.00, deep pieces 99 to 100 % within 0.4 of a semitone. **Known weakness**: a steady 60 Hz under speech still dips by
  13 dB for moments (its quietest 5 %; 9.6 in the sample the owner heard, which reached further), for the beats are
  chosen by the voice. The owner confirmed the engine's own samples on 26 December 2026: the usual and the deep scene are
  as good as the sample they had picked, and the `rac3` scene as good as the one before. So G4 is green, with that weakness left in.
  45 and 55 ticks were not listened to.
- `kPlainTempo` is 0.0022 and not the plan's 0.002: a game of 60 ticks with recordings of 59.94 is at 1.002001
  while a small error is corrected, and would never have left the stretcher.
- It is stretched for the first 5 to 15 s of nearly every scene. A recording is heard some 30 ms after its
  picture on a device like this one, that is made up for in about a second, and by the plan's rule the stretcher
  goes on until the error is under 8 ms, at 1 ms a second. With 15 ms there, up to which the plan only resamples
  anyway, it would be some 4 s. A start value, for the owner's ear.
- After a gap the clock needs some 3 s to believe the new delay, so S4 is made up for in 3.5 s and not in the
  simulation's 2.
- A scene that is far behind jumps once, over what is read ahead (1.3 s), then waits in silence for the rest. A
  game that stands (a load) is no drift: the sound stands too.
- `cubic` and repeatable runs lock nothing: the golden files need it.

**For the player and the log (T4.5).** Game, Sound: Audio delay, 0 to 500 ms for each device, and Audio delay
test, a light and a click ([SETTINGS.md](../port/SETTINGS.md)); neither shows with the legacy engine. The debug
overlay's game section shows the delay, the trust, the gaps, and the scene's error, rate, tempo and path. A scene
ends with a line `scene sync: ...` that names the causes S1 to S6 that took part.

**Found on the build server.** A recording that is read too late is said in the log, and the game's thread wrote
that line: it waited for the log's lock and its file, when the computer was behind already. The new engine's
lines from the game's calls and ticks now go to the recordings' worker (`control/later_log.h`).
`taunter_game_thread` holds the disc back, so that it happens every time. What the game's thread still writes
itself: the lines about loading banks and packs, where it reads files anyway, and one about a call from a wrong
thread.

| Check, 25 December 2026 | Result |
|---|---|
| All 72 levels, new engine with `cubic`, and legacy engine, against the golden files | 0 different, both |
| Game traces, new against legacy | the same bytes in all 72 |
| 63 opening scenes in real time, old and new | [SYNC.md](SYNC.md#drift-with-the-scene-lock-t44) |
| GCC on Linux: the new core's 26 test programs, plain, with the thread sanitizer, and with the address and undefined-behaviour sanitizers | no failure and no report |
| `taunter_game_thread` 20 times with every core busy, plain and with the thread sanitizer | 20 of 20, both |

**Open**: Bluetooth, a TV, macOS, Linux and a phone on real devices; sleep and a change of the default device
tried by hand; whether the light and the click of the delay test come together for the eye and the ear; slowed
scenes at 45 and 55 ticks for the ear. The code for macOS and Android has not been compiled here.

## Stage 3 as a whole

The plan: "Done when G1, G8 and G9 are green in the container and on Windows." They are, for what is
measured ([GATE.md](GATE.md)): the tones and the clicks, a long track's memory, its time to ready, and the
banks' loading. A whole level's memory is the same with either engine but for noise. How long a game takes to
its first music has not been measured, and nobody has listened yet.

| Check, 25 December 2026, Windows | Result |
|---|---|
| All 72 levels, new engine with `cubic`, against the golden files | 0 different |
| All 72 levels, legacy engine, against the golden files | 0 different |
| Game traces, new against legacy, with `cubic` and with `clean` | the same bytes |
| Every sound of every bank of three discs in both engines; every recording in pieces against whole | 0 different |
| Real time on a sound device, silent: 65 s of `rac1-ntsc` 3, 35 s of `rac2-ntsc` 4, five times 30 s of `rac3-pal` 5, each with either engine | no crash, no gap, no recording that ran dry; loudness (RMS) of every 10 s within 0.2 dB of the legacy engine's once both play, peaks within 1.1 dB |
| GCC on Linux: all tests of the new core, plain, with the address and undefined-behaviour sanitizers, and with the thread sanitizer | no report but the one below |

The one report is the legacy player's: `legacy/sound_player.cpp:999` overflows a signed number, as known
since stage 2.

What a player hears of it beside the filter is that nothing clicks. In each of the 72 dumps, some half a
minute long, the step from one sample to the next that stands out the most in the legacy mix was looked at. In
24 levels it is a jump of 3,000 to 17,000 of 32,768, and at the same place the new engine's largest step is a
quarter of that or less. In the other 48 it is the sound's own, and both have it.

No loop of the three discs is shorter than 224 frames, and no recording shorter than 13,440: the shorter
ones are in the tests alone.

## The recordings (T3.2)

The plan's table calls this task T3.2, and the 16-bit samples T3.3; earlier pages here had the two the
other way round.

- One thread, the decode worker, reads every recording a piece of 163 ms at a time into its ring, up to
  1.5 s ahead. The mixer begins with the first piece. The disc is read where the port reads it, or a
  pack's WAV file in its place.
- A loop goes on in the ring from its beginning, and a chained recording has a ring of its own, filled
  before the first one ends: neither has a gap, and the filter reads on across both.
- A stereo pair is one ring of two channels. So its sides cannot drift apart.
- The game's thread keeps the list of streams and gives every answer from it. Where a stream is it reads
  from a place the mixer writes after each quantum (`streams/positions.h`); nobody waits.
- In a repeatable run there is no worker: the game's thread fills the rings, before `play` returns and
  before each mix.

| Check | Result |
|---|---|
| Every recording of the three discs in pieces, against decoded whole (`openrac_taunter_disc_recordings`), once through and as a loop | `rac1-ntsc` 1,738, `rac2-ntsc` 1,971, `rac3-pal` 6,360: 0 different |
| Made-up recordings of 1 to 6,000 blocks: alone, in pairs of unequal length, looped; packs in mono, stereo and on one side of a pair; damaged files and discs | the same samples; what cannot be read fails as before |
| Six made-up games of two minutes with everything the games can ask of recordings, against the legacy engine, half of them with an output that mixes ahead | every answer and every sample the same |
| A disc that says nothing for a while | the recording fades out in 5 ms, stands still, fades in and goes on from the sample it was at; the log says for how long |
| The game's calls against a mixer that never rests | none takes a lock or waits |

What differs from the plan, and from today:

- **The exact length** needs no scan for the ADPCM's end flag: today's decoder does not look at the
  flags, so a recording is as long as its header says, to the frame, and that is what the game is told
  today. The header is read before `play` returns, in every run.
- `buffered` is true with the first piece, not with the whole track.
- Up to 64 streams, and 16 recordings one after the other in a stream; the most measured is 2 streams.
  More come together only when no mixer runs. A play then answers 0, as for sector 0, and the log says so.
- A pair whose files are not equally long has its last frame before the shorter one's end another way, by
  one step between two frames. No recording of the golden levels is such a pair.
- With the `cubic` filter recordings are read by straight lines and added after the reverb, as today: that
  is what the golden files need. With `clean` and `original` they are read by that filter, and with
  `original` at their exact speed, not rounded to 1/4096: how far a recording is, is what the game is told.

What looked like mistakes in the legacy engine and was kept:

- Music that starts while the music is held, with none there to answer for it, plays at full volume once
  the hold ends, whatever volume it was given.
- `playing()` says no for a recording that plays, and yes only while its last frames are still being heard.

## No clicks (T3.4)

A sound that is cut plays its next frames, falling in a line to silence: 64 when its voice is taken, 128
when all are cut or their bank goes, 240 at a pause and a hold, and 240 up again when it goes on. A new
volume or pan takes 64 frames. The start of a sound is never softened.

- The rest of a cut sound is worked out **at the cut, all at once**, from a copy of the voice, into a small
  buffer of its bus. The plan has a spare pool of voices for it. This way the sound is over, or stands
  still, at the very frame it was before; the game is told the same; the bank can be given back at once;
  and there is no pool that could be empty. All 48 voices cut at once cost what 128 more frames do, once.
- At a hold everything stands where it was, and fades in from there: 5 ms are heard twice, falling and
  rising. Only the reverb, whose lines are too long to copy, moves on by those 5 ms.
- A sound asked for during a hold, and a recording that starts paused, begin sharp when they may.
- A reverb that is exchanged or turned off fades as a cut sound does. The plan's table does not name it.
- With `cubic` nothing fades, as before Taunter: the golden files need it.
- The mods' sounds were the legacy engine's until [stage 5](#stage-5-movies-chat-and-space).

How it is measured: `taunter_clicks` plays a low tone, does one thing to it at any moment, and looks for a
step from one frame to the next that is larger than the tone's own steepest and the whole loudness over 64
frames together. "Before" is the same with the `cubic` filter.

| What happens | Clicks now | Before |
|---|---|---|
| A voice is taken; all sounds are cut; a bank is unloaded | 0 of 150 | 27 of 30 |
| A save state is loaded | 0 of 50 | 10 of 10 |
| A sound's group is paused and goes on | 0 of 100 | 19 of 20 |
| A sound with its reverb is held and goes on | 0 of 100 | 19 of 20 |
| A sound's volume, pan, group's volume | 0 of 300 | 57 of 60 |
| Another reverb, and none | 0 of 100 | 5 of 20 |
| A recording is stopped; also a paused one, and one that is held | 0 of 300 | 30 of 60 |
| A recording, its group or the music is paused or held, and goes on | 0 of 400 | 80 of 80 |
| A recording's volume, its group's | 0 of 200 | 40 of 40 |

## Volumes and the limiter (T3.5)

**Settings**, as the plan names them: `volume_effects`, `volume_music`, `volume_speech`, `volume_movies`,
`volume_menu`, `volume_chat`, 100 each, and `sound_filter` (`clean` or `original`) for the plan's decision
D1, which gives it no name ([SETTINGS.md](../port/SETTINGS.md)). They are in the menu under Game, Sound,
below Volume, on both kinds of screen. While the legacy engine plays the menu does not show them, they do
nothing, and the file gets a line only for one that was changed.

- Music, speech and effects are the volumes of the buses, over the game's own, which are not touched. The
  reverb gets as much less of a sound as is heard of it. A scene's recording is speech.
- Groups 2 and 6 are speech, 1 is music, the rest effects, in one table for all versions: no version was
  seen to use a group for something else ([SYNC.md](SYNC.md#groups-t06)). The banks of the three discs name
  groups 0, 3 and 4 alone.
- The mods' sounds follow the effects: the plan has no volume for them. Movies, the menu's sounds and the
  chat are not on the engine's buses before stage 5; their volumes act where each is mixed today.
- The volume of everything, muting and photo mode's silence now take 5 ms too, with the new engine.

**The limiter** looks 48 frames (1 ms) ahead. Its gain goes down in a line over those and is there when the
peak is; back up it takes 80 ms, as before. Below 0.98 the samples come out as they went in. The dump file
has one of its own, before the chat joins. Everything is heard 1 ms later, and the game is told so.
In a repeatable run the dump is 48 frames late too, and ends 48 frames short.

**At 100 the mix is the one before.** Said exactly, since the groups are on buses of their own now:

| What is compared | Result |
|---|---|
| The `cubic` filter on one bus, everything as before Taunter: all 72 levels against the golden files | 0 of 72 different |
| All 72 levels with the `clean` filter: each group on its own bus against all on one bus, as the dump's 16 bits after the limiter | 53 of 181 million numbers differ, by one step; the game traces are the same bytes |
| A made-up minute of a crowded game with the `clean` filter, in floats before the limiter: each group on its own bus, against all on one bus, which is the mix before this task | 68 % of the numbers differ, by 1.1e-6 at most, the loudest being 2.78: -128 dB |

The second and the third are not bit for bit. The 53 are all in `rac3-pal`, the loudest of the three. On
buses of their own the sounds are added in another order, and a sum of floats is rounded after each:
(a + b) + c is not always a + (b + c). That is a float's last bits, below the plan's -120 dB. A volume of 100
itself is no multiplication at all.

## The filters (T3.1)

A tone against everything else in the mix, in dB, measured by `openrac_audio_bench` on a voice of the
new core. The plan's goal for Clean is its column within 1 dB, or better.

| Source and tone | Bank sounds today | Console: plan | Original | Clean: plan | Clean |
|---|---|---|---|---|---|
| 44.1 kHz, 5 kHz tone | 46.5 | 56.3 | 56.4 | 92.7 | **91.9** |
| 44.1 kHz, 10 kHz tone | 26.4 | 35.9 | 35.9 | 82.2 | **91.8** |
| 44.1 kHz, 15 kHz tone | 13.8 | 19.8 | 19.8 | 71.2 | **91.5** |
| 22.05 kHz, 5 kHz tone | 26.4 | 35.9 | 35.9 | 82.2 | **91.8** |

- The first row is met by 0.2 dB, and no filter could do much better: the tone, at half of full scale
  and rounded to 16 bits, is itself only 91.7 dB above its rounding. The four rows are all at that limit.
- The three ways of the sums give the same numbers. SIMD differs from the plain one by less than 1e-6 of
  full scale, 120 dB down (`taunter_resampler`). NEON is written and has not run on anything yet.
- The tone is looked for at the pitch it is really played at: a voice's speed is a 32-bit float, and
  Original's a whole number of 1/4096. At the nominal pitch that tiny error of pitch would count as noise.

**Loudness** of the 15 kHz tone: Clean 0.00 dB, today -1.65 dB, Original -6.16 dB. The plan has the
console at -6.2 dB.

**Original against the console.** Its 512 weights are those of psx-spx ("4-Point Gaussian
Interpolation"), and `taunter_resampler` holds it to that document's formula in whole numbers, bit for
bit, at any speed. The document is about the first console's sound processor. That the PlayStation 2's
has the same table is assumed. A comparison with PCSX2 would only tell what PCSX2's authors took for it;
to settle it takes a recording of a real console's digital output.

**Tones too high for the output**, when a sample is played faster than it was recorded: how loud they come
back as other tones, against how loud they went in. Today they all come back whole.

| Speed | Tone in the sample | Where it would be | Today | Original | Clean |
|---|---|---|---|---|---|
| 2 | 13 kHz | 26 kHz | 0.0 dB | -3.6 dB | -16.8 dB |
| 2 | 16 kHz | 32 kHz | 0.0 dB | -5.1 dB | -81.9 dB |
| 2 | 20 kHz | 40 kHz | 0.0 dB | -7.0 dB | -102.1 dB |
| 4 | 8 kHz | 32 kHz | 0.0 dB | -1.4 dB | -24.4 dB |
| 4 | 14 kHz | 56 kHz | 0.0 dB | -4.1 dB | -99.8 dB |

**Cost**, of one core of a Ryzen 7 9800X3D (Clang, RelWithDebInfo):

| | One voice, mono | One voice, stereo | 48 voices with their scripts | The same with the reverb |
|---|---|---|---|---|
| Legacy engine | | | 1.59 % | 1.67 % |
| Cubic | 0.028 % | 0.040 % | 1.44 % | 1.57 % |
| Original | 0.031 % | 0.041 % | 1.59 % | 1.71 % |
| Clean, plain | 0.092 % | 0.162 % | | |
| Clean, SSE2 | 0.040 % | 0.055 % | | |
| Clean, AVX2 | 0.028 % | 0.035 % | 1.51 % | 1.61 % |

Clean's weights take 0.56 MB and 1.2 ms, once, when the engine is made.

**In the games**, all 72 levels in the repeatable mode with the new engine: with `cubic` every golden
hash holds. With Clean and with Original every mix is another, as it should be, and every game trace is
the legacy engine's, byte for byte: the filter changes nothing the game does. A level's loudness (RMS)
moves by 0.1 dB at most with either.

## What the mixer thread may not do (T2.7)

The rules are the plan's chapter 7. A test's mixer holds a `RealtimeGuard` for each quantum; the first
call that is not allowed is named and ends the program.

| Rule | How it is caught |
|---|---|
| No heap | `operator new` and `delete` everywhere; on Windows and Linux `malloc` and its kind too |
| No locks | Windows: the libraries' and the system's lock functions. Linux: pthread's, and the first use of a static value |
| No log | three times over: it formats on the heap, takes the log's lock, and writes to a stream |
| No files, no exceptions | the streams' and files' functions; the throw itself |
| No system calls but the time | Windows: any other function of a DLL. Linux: `taunter_realtime` has the kernel refuse a mixer's thread every call, for a second of a game |
| Tiny numbers are 0, on these threads only | [`float_mode.h`](../../port/taunter/mix/float_mode.h), which the thread's owner holds; stage 4 makes that thread. The mixer itself does not touch the mode |

- **Windows (x64)**: before `main` every address in the program's import table is replaced by a small
  piece of code that looks at the thread and goes on to the function. So nothing has to be listed but
  what is allowed: copying memory, mathematics, the time.
- **Linux (glibc)**: the test program has functions of the C library's names, which note the call.
- Under a sanitizer, on macOS and on other processors only `operator new` and `delete` are caught.
- What the mixer thread does besides quanta, to wait and to write the ring, is not there yet. T4.1 puts
  a guard around it.

**What tiny numbers as 0 change.** A reverb's tail that dies away. Over 100 s of the tail of each of the
nine types 37 % of the samples differ from the legacy engine's, by 7.5e-37 of full scale at most, 720
dB down. In 16 bits all are the same. Every comparison with the legacy engine runs without the mode
and stays exact; `taunter_realtime` measures the mode by itself.

**Whose float mode a repeatable run has.** Such a run mixes on the game's thread, which rounds towards
0 and takes tiny numbers as 0, as the console does. The golden files were made so. The new core leaves
that mode alone, and in it too gives the legacy engine's samples bit for bit (`taunter_repeatable`). On
Linux a thread begins with the mode of the thread that made it, so the audio threads set their own
rounding.

## Every sound of three discs (T2.3)

`openrac_taunter_disc_banks` finds every bank on a disc, those in packed data too, and plays each of
its sounds in the new sequencer and in the legacy player: alone, alone and changed while it plays,
and in crowds that take each other's voices. Every sample and every answer is compared. Run on
Windows, 25 December 2026:

| Disc | Banks | Sounds | Plays | Blocks compared | Different |
|---|---|---|---|---|---|
| `rac1-ntsc` | 21 | 5,397 | 79,176 | 867,018 | 0 |
| `rac2-ntsc` | 91 | 6,119 | 95,356 | 1,102,587 | 0 |
| `rac3-pal` | 121 | 15,965 | 238,384 | 2,738,884 | 0 |

On `rac3-pal` four more places look like banks, and both readers refuse them. Until T2.4b the tool
missed the 29 banks in packed data. With them, every bank the golden runs load has one of its number
of sounds among those compared.

## Loading a bank (T2.4b)

The game's thread loads a bank, in both engines, and waits for it. `openrac_taunter_disc_banks
--load` measures that without the disc's own time and without a pack: the least of five loads, on
Windows, 25 December 2026. A tick is 16.7 ms. The memory is the file kept for save states and the
samples; the last two columns are the run with the most of it among the golden runs of all levels,
all the banks it loaded together. Banks are matched to a run by their number of sounds, and the
largest with that number counts.

| Disc | Slowest bank, legacy | Slowest bank, new | Banks slower in the new | Most in a run, legacy | Most in a run, new |
|---|---|---|---|---|---|
| `rac1-ntsc` | 8.9 ms | 6.4 ms | 0 of 21 | 18.8 MB, 9.5 ms | 9.4 MB, 6.8 ms |
| `rac2-ntsc` | 7.4 ms | 5.4 ms | 0 of 91 | 24.6 MB, 10.9 ms | 12.3 MB, 8.2 ms |
| `rac3-pal` | 7.6 ms | 5.5 ms | 0 of 121 | 32.5 MB, 13.4 ms | 16.3 MB, 10.7 ms |

A slower computer takes longer in both. If a load in the middle of a level is ever to cost less than a
tick there, the decoding can go to a worker with the handle given at once; nothing measured asks for it.

## Stage 5: movies, chat and space

All of it is the new engine's; the legacy engine and what it plays are as they were.

**Movies (T5.1).** A movie's sound goes into the engine as it is read, and its picture goes by the frame that
leaves the loudspeaker. The reserve of 150 ms stays. When the device's delay changes, the picture gets there by a
tenth of its pace, and never goes back. Without a device both go by the output's timer. The tail plays to its end;
the padding frame, the subtitles and the language channel are as they were.

| `taunter_movie`, a flash and a click on a made-up device | Apart at most (goal: 20 ms) |
|---|---|
| Delay 0, 60 and 250 ms, 60 pictures a second | 10.6, 16.3 and 10.6 ms |
| The same, 50 pictures a second | 15.0, 15.0 and 5.0 ms |
| The device gone for 3 s, back with another delay | up to 117 ms for a second, then 16.0 ms |
| A movie that is skipped | nothing of it is heard after its short fade |

**The menu's and the mods' sounds (T5.2).** Both are sounds of the mixer now, on their own buses. A mod still has
16 voices and every call as before, up to 64 times a sound's speed; what is stopped or held fades instead of
clicking. The menu's sounds are made whole at their first use, with their room, and play on while the game is held.
Neither can fill a queue: each sound has a place on a board that the mixer looks at before each block. The
legacy engine is not made any more beside the new one.

**The voice chat (T5.3).** Each player is a sound with a place; the rules of
[MP_VOICE.md](../port/MP_VOICE.md) stay. Delay from the made-up microphone to the ear in `taunter_chat`, eight runs
of a minute each, the packets 20 ms on their way at least:

| Packets late by up to | The chat's thread late by up to | Before Taunter | Taunter |
|---|---|---|---|
| 0 ms | 0 ms | 110.4 ms | 110.4 ms |
| 10 ms | 2 ms | 128.4 ms | 127.6 ms |
| 40 ms | 0 ms | 135.2 ms | 135.3 ms |
| 40 ms | 5 ms | 145.4 ms | 145.3 ms |
| 40 ms | 15 ms | 155.6 ms | 147.6 ms |

A speaker whose clock is 0.3 % off lost packets and had gaps of 150 to 210 ms in a minute before; now it has
none. Eight speak at once in the test; in a game it is four until the server lets more. With all their buffers four
take 877,326 bytes of the budget of 1,000,000 on Windows, the filters for headphones included; eight would take
1,054,526, so the budget has to grow, or something shrink, before the server lets eight speak. A recording made
while eight voices drive the limiter is, bit for bit, the one of a game in which nobody speaks. The microphone and the
chat's own output are in `output/capture.cpp`. The engine offers what the loudspeakers get as `EchoTap`; nothing uses it yet.

**Where the game's sounds are (T5.4).** Each game keeps a table of the sounds it plays, a slot each, with the
library's handle and the place in the world. The host reads it once a tick through the game's profile
([`sound_slots.h`](../../port/game/common/sound_slots.h)); no game code is changed. The plan has one layout for all
games. That is rac3's; the first two games have another:

| Program | First slot | Slots | Bytes a slot | From |
|---|---|---|---|---|
| `rac1-pal`, `rac1-jp` | `0x0013E6C0` | 30 | 0x70 | the decompilation's `voice_pool`; NTSC-J by its release's check |
| `rac1-ntsc`, `rac1-pal1` | `0x0013E5C0` | 30 | 0x70 | NTSC-U's own decompilation; PAL v1.00 by its release's check. The plan has PAL v2.00's address here |
| `rac2-ntsc`, `rac2-ntsc2` | `0x001886D0` | 52 | 0x70 | `g_sound_state`; v2.00 by its release's map |
| `rac2-pal` | `0x00188750` | 52 | 0x70 | its release's map |
| `rac3-pal`, `rac3-ntsc` | `0x001A3170` | 52 | 0x80 | the same on both |
| their multiplayer | `0x001FE0E0`, `0x001FE260` | 52 | 0x80 | the maps of the multiplayer programs |
| `rac5-ntsc` | `0x01FD1988` | 64 | 0x58 | the decompilation's `gSounds`; the handle, the place and the flags are elsewhere in a slot |

`rac4-ntsc` reaches no gameplay yet and has none. Checked on two levels a game with `OPENRAC_SOUND_LOG`: every
handle in the table is one the engine plays, and the direction against the pan the game works out itself:

| Run | Sounds with a place | Direction and pan compared | Within 4 degrees |
|---|---|---|---|
| `rac1-ntsc` 2 and 4 | 52 | 45 | 45 |
| `rac2-ntsc` 1 and 3 | 146 | 132 | 117 |
| `rac3-pal` 1 and 5 | 333 | 258 | 226 |

31 of the other 47 follow one another in the opening of `rac3-pal` 1, half a turn off: there the game seems to pan by
another camera than the one it draws with. In stereo that stays as it is; the other outputs go by the picture. The
other 16 are single sounds that were not looked into. The other discs and the multiplayer were not run.

**The four outputs (T5.5).** `audio_output` is `stereo`, `headphones`, `surround51` or `surround71`, in the menu as
Sound output. In stereo nothing changes: the places are not even asked for. In the others a sound keeps the loudness
the game gives it and comes from its place; until the table names it, from where its pan says. Music, speech, movies,
menus and the reverb are front left and right. Its way to a new place takes a tick, so it does not step. With two
players on one screen the sound is stereo. A device is opened with all its loudspeakers and each gets its own; one with
too few gets stereo, the log says so once, and the menu shows "(now stereo)".

The headphones' filters are the University of York's SADIE II measurements of a dummy head (Apache-2.0,
[THIRD_PARTY_NOTICES.md](../../THIRD_PARTY_NOTICES.md)): sixteen directions, 128 taps, 8 KB. A direction and its mirror
image are done as sum and difference, which makes it sixteen filters and not thirty-two.

| `taunter_space` | Stereo | Headphones | 5.1 | 7.1 |
|---|---|---|---|---|
| A voice once around in 4 s, against the front | -1.4 to 3.2 dB | -1.3 to 3.3 dB | 0.0 dB | 0.0 dB |
| The most in 50 ms | 0.56 dB | 0.79 dB | 0.0 dB | 0.0 dB |
| Eight moving voices (T5.6), Windows, Clang | 0.24 % of a core | 0.72 % | 0.30 % | 0.35 % |
| The same, Linux, GCC -O2 (WSL) | 0.24 % of a core | 1.25 % | 0.30 % | 0.36 % |

The middle of five runs on a Ryzen 7 9800X3D. None of the eight has a gap in any of them. The plan has 1.2 to 1.8 %
for the headphones. The chat has filters of its
own, since the dump must not have it, so with sounds of the game around the head they are paid for twice while somebody
speaks.

Choices:

- A team mate's voice stays in the middle, as MP_VOICE.md has it. The plan would have it come from the player's
  place when they are near; that changes what players hear, so it is the owner's to say.
- The codec, the jitter buffer and the mixing for the chat's own output stay in `port/voice` until stage 8; the
  plan's layout has them in `taunter/voice`.
- No setting of the port's own is changed: `stereo` is the default, and the legacy engine shows no Sound output.
- Own numbers for how a voice gets quieter with its distance, the same as miniaudio's, against which
  `taunter_chat` holds them.

**Checks.** All 72 levels of the golden files have the same mix with `cubic` in stereo, with the new engine and with the
legacy one, and the same game traces with both. Thread sanitizer, and address and undefined-behaviour sanitizer: 41
test programs each, no report (Linux, GCC, the voice chat's two included). In real time on a USB headset, silent:
`rac1-ntsc` 2 and 4 and `rac3-pal` 1 with `headphones`, no gap.

**Not checked.** A real device with six or eight loudspeakers; a match with real players; the headphones' sound by
ear; the multiplayer's table of sounds in a run; macOS, Android and iOS, whose microphone code was moved and not
compiled here.

## Stage 6: PS2 fidelity

**What was left out (T6.1).** The rules are read in the disassembly of the `989snd.irx` on the discs of `rac1-ntsc`,
`rac2-ntsc` and `rac3-pal`. All of it is the new engine's alone, and off with the filter `cubic`, which stays as before
Taunter for the comparisons.

| What | On the discs | Now |
|---|---|---|
| Sounds that start others | 17 sounds of `rac3` | the child has the volume and pan its grain gives, and goes with its parent: volume, pan, pitch, pause, stop, place |
| Stopping one, going on as another | none | as the library does it |
| Noise | 1 sound of `rac3` | the console's generator, whose pace is the tone's note |
| Tones for the reverb alone | 3 sounds of `rac3`, among others of theirs | heard in the reverb alone; the discs' own lack the flag that sends them there, and are silent as on the console |
| What follows an `OnStopMarker` | 30, 66 and 301 sounds with a tone there | plays when the sound is stopped, or when its script ends in silence; not when its last tone is over later, nor for a limit's sake |
| Sounds that play alone | some 3 of `rac2`, 10 of `rac3` | a new copy stops the others |
| Pans that close in | 1 of `rac1`, some 40 of `rac3` | by the volume asked for: all of the pan from 854 of 1,024 on, none from 170 down |

`openrac_taunter_disc_banks --left-out DISC.iso` plays every sound of a disc for a second and stops it: on ten discs (four
of `rac1`, three of `rac2`, two of `rac3`, one of `rac4`) nothing is left out, and each of the 21 sounds of `rac3`
is heard. A tone's random volume goes to 127, as in the library, and not to 126.

**The reverb (T6.2).** It is measured in PCSX2 2.9.250 with `rac1-ntsc`, standing in the first level and swinging the
wrench. The emulator repeats itself to the last bit from a save state, so a recording with a reverb less the same one
without is the reverb alone; at a half and an eighth of the depth it is a half and an eighth to -44 dB and better. What
is sent to it is not known, but five types give ten equations for its two sides at every frequency: it is worked out
from four types, and each reverb run on it.

| Type | Before: 60 dB down after, loudness | The console and now | Error against PCSX2 | Loudness |
|---|---|---|---|---|
| 1, room | 0.65 s, -1.1 dB | 0.70 s, -5.2 dB | -41 dB | 0.00 dB |
| 2, studio A | 0.77 s, -0.3 | 0.81 s, -0.7 | -43 dB | 0.00 dB |
| 3, studio B | 0.78 s, -1.3 | 0.85 s, -2.3 | -37 dB | 0.00 dB |
| 4, studio C | 1.74 s, -0.9 | 1.97 s, -1.6 | -33 dB | 0.00 dB |
| 9, pipe | 0.61 s, 2.3 | 1.45 s, 4.0 | -17 dB, -41 and less where it does not clip | -0.02 dB |

The plan asks for a decay within 10 % and a level within 1.5 dB. Without the pipe the four agree to -56 to -59 dB, which is what
rounding to 16 bits leaves.

- It is not tuned but written anew, from the console's public description, with the table that libsd has on the disc
  (`effects/reverb_network.h`). The one of before Taunter was as much as 4 dB too loud, its pipe died away in less than half
  the time, and its two sides were nearly alike, where on the console a sound on the left has no reverb on the right.
- **Presets per game**: one set. The table is the same, byte for byte, in the `libsd.irx` of all four games.
- The game reserves the room for type 4 as it starts, and the library refuses a type that needs more: hall, space,
  echo and delay never sound in `rac1`, whose levels ask for 3, 4 and 9 alone. They follow the same description and are
  not measured.
- **Music and speech** have no reverb: the library sends a recording there by its flag 2, and of 239 that the opening
  scenes of the three games play none has it.
- A new type does not cut the tail as the console does, which is silent for some 10 ticks then: the old one fades
  under the new one for a quarter of a second (START VALUE).
- It takes 0.15 % of a core, against 0.09 before.

**The hard scenes (T6.3).** The emulator is stopped at every frame, and what the game sends to the sound library is read
from its memory: every call with its volume, pan and pitch, which change each frame. The same calls go into our
engine, and its sound is compared with the emulator's own. For one action the same seconds are run with and without the
button: the difference is that action's sounds and nothing else. "Thirds" is how far the level is off in the middle, in
each third of an octave and 43 ms, where there is something to hear; the waveforms cannot agree better than some -20
dB, for the console rounds a pitch to 1/4,096.

| Heard | Loudness, filter `Original` | Thirds: before Taunter | `Original` | The default, clean |
|---|---|---|---|---|
| `rac1-ntsc`, a swing of the wrench | +0.02 dB | 0.86 dB | **0.12** | 1.01 |
| `rac1-ntsc`, five steps | +0.10 | 0.94 | **0.16** | 1.13 |
| `rac2-ntsc`, a swing | +0.01 | 0.80 | **0.12** | 0.95 |
| `rac2-ntsc`, three shots; the script takes one of three samples at random | +0.34 | 1.83 | **0.67** | 2.40 |
| `rac1-ntsc`, music, 5 s, at the console's level | -0.13 | 0.29 | **0.22** | 0.52 |
| `rac2-ntsc`, music, 5 s, the same | -0.23 | 0.34 | **0.32** | 0.59 |
| `rac3-pal`, the fight on Veldin, 4.5 s with music and 91 sounds, over the whole, at the console's levels | +0.33 | 1.07 | **0.52** | 1.43 |

- With `Original` the new engine is nearer to the console than the one before in every row. With the default filter it
  is a little farther than that: it leaves out what the console adds above a sample's own range, 5 to 6 dB from 6 kHz
  on, which is what it is for.
- Recordings were 6 dB too loud beside the sounds and `rac3`'s sounds 3 dB too quiet in the middle, before Taunter as
  after: the rows with music are at the console's levels, which [came afterwards](#the-console-s-levels).
- Not measured: `rac4`, a scene with a reverb in it but for the reverb by itself, and a real console. All
  numbers are PCSX2 2.9.250's.

**The checks at the end** (26 December 2026): 72 levels of three games against the golden files, with the new engine's
`cubic` and with the legacy engine, 0 different, and 72 traces the same; 54 tests on Windows, Clang; 42 programs on
Linux, GCC 15, as they are, with the address and undefined-behaviour sanitizers and with the thread sanitizer, 0
bad. `rac1-ntsc`'s opening scenes once more on the last code, 21 of them and the tightest level three times more: 17 ms at most
after the fourth second.

<a id="the-console-s-levels"></a>**The console's levels (T6.3).** The owner decided on 26 December 2026 that the new
engine follows the console in both. The legacy engine and the filter `cubic` stay as they were, and so do the golden
files. The numbers are in `sequencer/library_rules.h`, by the version of the sound library a game came with, which its
profile names (`GameProfile::sound`).

*Recordings and movies, 6.02 dB down.* The library starts a tone with the envelope its bank gives it, and a recording
with one that is fixed in its code: `0x000F` and `0x1FC0` in `rac1`, `0x080F` and `0x1FC0` in `rac2` and `rac3`, and
for the sound of a movie `0x000F` and `0x1FC0` in all four games. The attack goes to 32,767. The decay is the fastest
there is, and takes its first step, half of the level, before it is found that the sustain's level is reached already.
What is left, 16,383, stays. Our envelope for tones does the same, and the test gives it those numbers. `rac4`'s
library has `0x88FF` and `0x9FC6`, whose first step is next to nothing: its recordings stay as loud as they are on the
disc, but not its movies. That is by its code; nothing of `rac4` is measured.

*Sounds of `rac3` and `rac4`, 3.01 dB up in the middle.* `rac1`'s and `rac2`'s library squares the volumes and the pan
together, which leaves half the power in the middle. The newer one squares the volumes alone. At a side nothing
changes. In headphones and with loudspeakers around the listener a sound's place says where it is, and the power of
its two sides how loud: so it gets the 3 dB there too, and once.

| Speech and movies | Gain in PCSX2 | By the library's code | Ours before | Ours now |
|---|---|---|---|---|
| `rac1-ntsc`, opening scene on Veldin, on two voices | 0.316 | 0.320 | 0.640 | 0.320 |
| `rac2-ntsc`, opening scene, on one voice | 0.246 | 0.250 | 1.0 | 0.250 |
| `rac3-pal`, message in the fight on Veldin, on one voice | 0.349 | 0.354 | 1.0 | 0.354 |
| `rac1-ntsc`, the movie before the title | 0.493 | 0.500 | 1.0 | 0.500 |
| `rac2-ntsc`, the same | 0.301 | 0.305 | 1.0 | 0.305 |
| `rac3-pal`, the same | 0.490 | 0.500 | 1.0 | 0.500 |

- Music and all of `rac1`'s recordings play on two voices, one at each side. `rac2`'s and `rac3`'s speech and messages
  play on one in the middle, and lose there what a sound loses: another 6.02 dB in `rac2`, 3.01 in `rac3`
  (`LibraryRules::one_voice`). That makes them 6 and 3 dB softer beside the music than they were.
- **What the owner heard**, 26 December 2026: a scene of `rac2` and one of `rac3` with speech, each as before, with
  speech 6 dB down like the music, and with speech as on the console: all sound good. Three pairs of music and effects
  before and after: no difference heard. There was no preference, so the project's rule chose: as on the console.
- A recording that the game fades, holds, or turns down with its group, and one the port turns down, keeps the shape
  of all that: the rule is one gain on the whole. On the console a recording's own volume is squared like its group's,
  and a fade is steeper than ours; that is as before Taunter, and left.
- `rac2`'s movies are another 4.3 dB down, for the game puts them in group 5, at `0x320` (`GameSound::movie_volume`). That
  volume is a number here: on the console it goes with the effects' volume in the game's own options, and a player who has
  those off would have silent movies.
- The port's menu, mods' sounds and the voice chat are not the library's, and stay. Beside the music and the
  movies they are 6 dB louder than they were, beside `rac2`'s movies 10, and beside the speech 6 in `rac1`, 12 in `rac2`
  and 9 in `rac3`.

The hard scenes again, all calls and the music in the engine as it is now, over the whole of 8 to 10 seconds, thirds
of an octave from 100 Hz to 16 kHz. What had begun before the recording is missing in ours: some of the surroundings
in `rac1` and `rac2`.

| Passage | Loudness: before, now | Thirds, `Original`: before | Now | The default: before | Now |
|---|---|---|---|---|---|
| `rac1-ntsc`, Veldin, the wrench and steps, music | +2.1, -0.8 dB | 2.9 dB | **0.8** | 3.8 | 1.2 |
| `rac2-ntsc`, the ship, shots and the wrench, music | +1.2, -1.0 | 1.5 | **0.5** | 3.0 | 1.9 |
| `rac3-pal`, the fight on Veldin, 141 sounds, music | +3.5, -0.4 | 3.0 | **0.5** | 4.0 | 1.4 |

In that fight, played by the port, the limiter turned down 38 % of the frames of the loudest ten seconds, by 3.3 dB at
most; now none. The mix as a whole is 3 to 6 dB quieter than it was.

One difference is meant: the library lets go of the voices of a stopped sound as if they were nobody's, and here they stay
its own, for a bank that is unloaded has to end them.

## Stage 7: Effects

What each effect does, its place in the mix and its cost are in
[port/taunter/README.md](../../port/taunter/README.md#effects). All are off, for the campaign and everywhere else,
until the player turns them on (Game, Sound, Sound effects), and only the new engine has them.

**The table (T7.1).** An effect is a file in `effects/`, a row in `effects/effect_table.cpp` and a function in
`tests/taunter/effect_table.cpp`. The menu, `sound_effects` in settings.ini, `OPENRAC_AUDIO_EFFECTS`, the way into the
mix and the tests that all share come from the row. What an effect needs of the game that no other does is one bit and
a few lines in `game/common/sound_world.cpp`.

- One that is off is not called, and not even made before it is first wanted: the mix, and the memory, are then what
  they were.
- One that is on and has nothing to do leaves the mix as it is, bit for bit; one that is turned off is gone, bit for
  bit, once it has faded.

**What the game tells (T7.2).** All of it is read from its memory once a tick, and only while an effect asks.

- **Walls**: at most eight lines a tick through the level's own tree of walls, for sounds, voices and the room
  together; three are kept for sounds that begin, which have to be dull from their first frame, one for the room. What
  the game itself lets through walls is never behind one. Doors, crates and lifts are not walls. The three games'
  trees are the same. A tree that a map editor wrote for a larger memory is not read: such a map has no walls and no
  rooms.
- **Water**: the game's own word for its camera.
- **Blasts**: `rac1` makes its explosions by one function. In `rac2` and in `rac3`'s levels a blast is what goes
  through the function that hurts whatever a ball touches, with a ball of two units or more: a shot's or a swing's is
  smaller. A sound that begins by such a place in the next tenth of a second is the blast's. One that hurts nobody
  that way is not heard as a blast, and neither is anything in the multiplayer of `rac3`. In the runs there were
  blasts in `rac1` and one in `rac2`; in `rac3` none came up.
- **Size Matters** (`rac5-ntsc`) keeps the same in other forms. Its walls are a grid of triangles with ready planes
  ([`level_grid.h`](../../port/game/common/level_grid.h)), which has the surfaces of its waters too, so whether the
  camera is under water is found by a line upwards; y is up there. A blast is what makes the smoke of one
  ([`blast_sound.c`](../../port/game/rac5-ntsc/host/blast_sound.c)).
- With two players on the screen each sound is as far away as from the nearer one.

**In a match** an effect that could give an advantage has to be the same for every player (the plan, D9). Nothing
tells all of them what is on: neither the server's messages nor the game's. So those are off for everybody in a match,
whatever the player has chosen, and the menu says so. That is all of them but the ducking. The team radio, which there
is nowhere else, is written and tested and not heard yet.

**Not made**: "Importance", dangerous steps that stay clear in a loud fight. The plan has it last, and only if it
helps. It would be for a match alone, where it would be off as said above, and whether it helps is for an ear in a
real fight.

**A mod's own sounds (T7.3).** Interface 1.43 has `sound_play_at`, `sound_move` and `sound_effect_set` at the end of
the table; every call of before is as it was. A sound from a place begins with the tick after the call, so that an
effect set right after it counts from its first frame. The engine of before Taunter plays it in the middle, as loud as
it is there, and has no effects.

**The checks at the end** (26 December 2026): the default sound is measured against a build without any of this
stage's code: the end of stage 6 with [the console's levels](#the-console-s-levels). With nothing turned on, the mix
and the trace of `rac1-ntsc`'s 19 levels, of three of `rac2-ntsc` and three of `rac3-pal` are bit for bit the same,
and so are the bench's made-up sounds. 72 levels of three games against the golden files, with the new engine's
`cubic` and with the legacy engine, 0 different, and 72 traces the same; eleven levels with six effects on have the
trace they have without. 70 tests on Windows, Clang; 44 programs and the world's test on Linux, GCC 15, as they are,
with the address and undefined-behaviour sanitizers and with the thread sanitizer, 0 bad. All effects together take
1.8 % of a core with 48 voices that all have them, and the game's thread 0.25 %: 2.0 of the 3 % the plan allows, on
this PC. The phone is not measured.

**To be decided by the owner**: how each sounds, for every number is a START VALUE; whether any is on from the start;
and what a match has on, and who says so.

## Stage 8: Clean up

### The last comparison

On 26 December 2026, before anything was removed, with one build that had both engines:

- **72 levels** of `rac1-ntsc` (19), `rac2-ntsc` (26) and `rac3-pal` (27), 9,000 frames each, the new engine with the filter
  `cubic`: every trace and every mix is the old engine's, bit for bit. Against the golden files, which were older than a
  merge of develop, one level of `rac2-ntsc` (23) and one of `rac3-pal` (11) differed, with both engines alike: the game
  had changed, not the sound.
- **Cost and start**, five runs in turn: [GATE.md](GATE.md#measured-on-made-up-sounds).
- **After the removal** the same 72 levels as a player has them, with the usual filter, against that last build:
  every trace the same, 71 mixes bit for bit, and one (`rac3-pal` 14) with a single sample of 1.9 million off by the last of
  its 16 bits. Each build repeats itself there, so it is a float's last bit in code that was compiled anew.
- Then develop was merged once more, whose games run at 59.94 ticks a second and no more at 60 (#1535). The lock is told so:
  an NTSC scene has its recording's own tempo now, where it played 0.1 % faster before.
  Six levels of the three games on a real device after that: the opening scenes of `rac1-ntsc` 1 and 2 end 5 ms off the picture, and
  are 5 ms off at most after their first 4 s; `rac3-pal`'s short ones 2 and 6 ms. With three games at once on a busy computer the
  longest was 25 ms off for a moment.

### What went, what stayed

| | |
|---|---|
| `port/taunter/legacy/` | gone: the player, its mixer, reverb and limiter, the streams, SDL's output with its ring |
| `OPENRAC_AUDIO_ENGINE` | gone. A run that still sets it plays as any other |
| The filter `cubic` | gone, and with it what made the new engine sound like the old one: one bus, no fades, no look-ahead, the old reverb |
| `openrac_sound_has_settings` | gone: the menu always shows the sound's settings |
| The voice chat's own way into SDL's mix | gone, with its ring of 80 ms |
| SDL's audio | not built any more on Windows, Linux and macOS. **iOS** plays through it, since miniaudio needs an Objective-C build there. Android's SDL keeps it unused, because SDL's Java side calls into it |
| `OPENRAC_AUDIO_OUTPUT` | `device` or `none`. `SDL_AUDIO_DRIVER=dummy`, which the scripts set, still means silence |
| Settings files | every key is as it was, and an old file loads (`settings`) |

A program nobody hears, a copy of the game that plays a bot (#1532), has a small engine of its own that answers and
neither mixes nor opens anything (`control/silent_engine.h`, `taunter_silent`).

### The tests

What was compared with the old engine is a record now ([`record.h`](../../port/tests/taunter/record.h)): the same long made-up
runs, every answer in one number that has to be the same to the last bit, and the loudness of each part to a thousandth.
The numbers were taken right after the last comparison. A sample that is wrong without being louder or quieter would
no longer be seen there; the quality table, the clicks and the golden files look for that.

| Test | Now |
|---|---|
| `registry`, `sequencer`, `streams`, `repeatable`, `voices`, `effects` | the same runs, as records |
| `sound_player` | `library_sounds`: its nine behaviours through the whole core |
| `mixer` | the envelopes' rates and how long a voice plays are in `voices`, the notes in `pitch`, the limiter in `effects` |
| `bank_loader`, `sound_replacements`, `port_sounds` | the same checks without the second engine, the mods' loudness by its number |
| `sound_player_characterisation` | gone: it pinned the old player's own samples |
| `platform`: the output, its ring, a stalled device | gone with that output; `device` and `output_threads` test the new one |
| `contract` on both engines | once, on a watched mixer; `sound_engine` on both the plain and the watched one |

**Links on Linux.** Five tests compile game code that since stage 7 asks the runtime for the walls or tells of a blast. Windows'
linker drops such code when nobody calls it, lld on Linux does not. They have stand-ins now, and all 485 tests and tools were
linked on Windows with `/OPT:NOREF`, which asks for such symbols as well.

**Found while they were turned**, because the old filter had hidden both:

- A sound that was started and set silent in the same tick was heard for 64 frames, 1.3 ms, as it faded. Now it has its
  gain from its first frame, as [T2.5](#when-a-sound-begins-t25) has it. None of the 72 levels does this.
- On Windows the mixer's thread took a lock, once in its life, when it first looked for the usual filter's weights. A
  `Resampler` has them from its making now.

### The golden files

They are made anew, from the engine as a player has it: the usual filter, the fades, the buses, the console's levels. Kept
with `cubic` they would have needed a filter nobody hears, and would have said nothing about most of what is heard. What is
lost is the tie to the engine of before; it is the comparison above that holds it.

### Proposal: how loud the port's own sounds are

Since [the console's levels](#the-console-s-levels) the music, the speech and the movies are 6 dB down and more, and the port's
menu and the voice chat are not. Whoever turns the volume up for the game then has both louder than before. Proposed, and
**not done**: the menu and the voice chat 6 dB down as well, one gain on each of the two buses. They would be beside the music
what they were, and the chat still 6 dB above the speech of `rac2` and 3 dB above that of `rac3`. The mods' sounds
stay: they go with the game's effects, which have not moved.

## After the merge: the games' own ducking

Two findings of Keros, checked in the `989snd.irx` of every disc and in PCSX2.

**The library turns music and effects down under a message (#1527): so it is, and now here too.** Command `0x60` sets one
of four "duckers": while a sound of its source group is heard, the groups it names go down step by step, and come back
the same way.

| | `rac1` | `rac2` | `rac3` | `rac4` |
|---|---|---|---|---|
| Setting, step, gain of a group in the module | none | `0x192F8`, `0x19080`, `0x18DE8` | `0x1BD48`, `0x1BAD8`, `0x1B82C` | `0x1CBAC`, not looked for, `0x1C68C` |

`rac1`'s module is the same on its four discs, `rac2`'s on its three and `rac3`'s on both. `rac2` and `rac3` set one
ducker as their sound starts: source group 6, the messages during play; down go 0, 1, 3, 4 and 5, the music and the
effects; to 0.4, which is squared: 0.16, 15.9 dB down; in 16 steps of a 60th of a second, 0.27 s, each way.
**Scenes duck nothing**: their speech is group 2.

In `rac2` PCSX2 has shown the ducker as set, and a scene's speech that ducks nothing; no message came up there.

| `rac3-pal`, the first message on Veldin | PCSX2 | Before | Now |
|---|---|---|---|
| The library's factor under the message | 0.400 in 16 steps, back in 16 | 1 | the same steps |
| The music's gain before or after it | 0.26 | 0.28 | 0.28 |
| The music's gain under it | 0.03 to 0.04 | 0.25 to 0.28 | 0.04 |
| The message's own gain | 0.349 | 0.34 | 0.34 |

- The levels measured for the speech in [the console's levels](#the-console-s-levels) stand: `rac2`'s is of a scene,
  `rac3`'s is of the message, and no ducker names group 2 or 6. The fight was measured with none active: 15.9 dB would
  have shown.
- A message that is paused does not count, as in the library: the music comes back meanwhile. A save state that is loaded
  puts the duckers back as the game set them, from the top. A new level leaves them set.
- Our own ducking effect adds nothing to it: the music is as far down as whichever of the two has it lower. It is still
  of use in scenes and in all of `rac1`.
- The mods' sounds go down with the game's effects, group 0. The menu and the voice chat do not.

Of the golden files' 72 levels 10 changed: two of `rac2-ntsc` and eight of `rac3-pal`, those with a message in them. No
trace of a game did. That is against the files of `chore/golden-files`, which these take the place of.

**`rac3` does not square the asked volume (#1528): not so.** Its function can leave the asked volume as it is, by a flag its
callers pass. But a switch in the module, `0x1D718`, overrules the flags, and the module's start sets it (`0x72E4`); nothing
clears it. In PCSX2 it is 1, and of 4,139 volumes read from the running library 4,114 are those of a squared asked
volume, within 3 %. `rac4` has the same switch at `0x1E57C`; that is read, not run. The pan is not squared, as we have it.

### Open points

- The music of `rac2` and `rac3` has its sides the wrong way round, since before Taunter. The first file of a pair goes to
  the left: the library gives it the pan 270 (`rac3`: `0x1506C`), and it is on the left in recordings of both games from
  PCSX2. `snd.c` calls it the right one. Not changed yet.

## Found on the way

- The legacy engine's voice chat has a ring of up to 80 ms behind its mixer, which a local mute does not empty: that
  much is still heard. And it does not follow a speaker's clock (the numbers are in [stage 5](#stage-5-movies-chat-and-space)).

- What follows an `OnStopMarker` grain never plays: the marker ends the script, and a stop only
  releases the voices. By its name it is what the library plays when a sound is stopped, and 395 sounds
  have a tone there (30 in `rac1-ntsc`, 65 in `rac2-ntsc`, 300 in `rac3-pal`). So it is, in all three games'
  libraries; the new engine plays it since [stage 6](#stage-6-ps2-fidelity).
- The legacy player draws two random numbers for a random wave in one expression, whose order C++
  leaves to the compiler. The new one draws them in the order Clang does.
- The legacy player has no guard against a loop without a wait (it never returns), a volume group below
  0, or a jump to before the first grain (it reads outside its arrays). No bank of the three discs has
  any of them.
- A `rac3-pal` bank has a wave so fast that its step runs over 32 bits. The legacy player's sum is then
  one C++ does not define; it wraps with the compilers in use, and the new one wraps by itself, to the
  same value.

- A sound's own volume is squared too, not only its group's: the library's `group_volume` squares the
  product. Half volume is `(63 / 127)^2` of the sound, about a quarter. The plan names the master
  volume only.

- rac3 comes to 42 of the library's 48 voices. The port's own sounds must stay out of that pool, as
  the plan has it.

## Commands

From `port/`:

```sh
cmake --build --preset release --target openrac_audio_bench taunter_contract_test sound_engine_test
ctest --preset release -R '^(taunter_|sound_)'
build/release/openrac_audio_bench
```

Every sound of a disc, from `port/` and with a disc image. It prints counts alone:

```sh
cmake --build --preset release --target openrac_taunter_disc_banks
build/release/openrac_taunter_disc_banks DISC.iso
build/release/openrac_taunter_disc_banks --load DISC.iso    # how long each bank takes to load
build/release/openrac_taunter_disc_banks --left-out DISC.iso    # what the new engine does not play
```

The golden files, from the repository root, with a game built and its data extracted. Give the data
folders as absolute paths:

```sh
python3 port/tools/regress/regress.py run --game rac1-ntsc --setting render_scale=25 \
    --env OPENRAC_AUDIO_DUMP=mix.wav --out build/regress/runs/new
python3 port/tools/audio_golden/golden.py check build/regress/runs/new docs/taunter/golden/rac1-ntsc.tsv
```

A scene's drift: play it in real time on a real sound device (`volume = 0` in the settings keeps it
silent; SDL's dummy device has no clock worth measuring) and read the log's `scene sound` lines.
