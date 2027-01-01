# taunter

Taunter, the port's audio, in one folder: the sound engine the games' sound library drives, the
playback device, the readers of the games' sound formats and the port's own sounds. The rebuild of
the audio, from the engine of before to this one, is told in
[docs/taunter/PROGRESS.md](../../docs/taunter/PROGRESS.md), and what it had to be as good as in
[GATE.md](../../docs/taunter/GATE.md).

All four games use the same library, 989snd, whose work ran on the console's I/O processor and sound
processor; on the PC the engine does that work, and `port/game/common/lib/snd.c` (the library
replaced at its API) calls it. OpenGOAL did the same for Jak and Daxter's build of the library, and
the engine follows its behaviour (https://github.com/open-goal/jak-project, `game/sound/989snd`; ISC
License, Copyright (c) 2020-2026 OpenGOAL Team), with [ReRAC](https://github.com/re-rac/rerac)'s
notes on RAC1's banks and voices (ISC License, Copyright (c) 2026 ReRAC contributors); the format
readers are converted from its `rc-formats` and its specs, and each file names its source. It is not
an emulation of the program or of the console: nothing runs the library's code or models the
processors' memory, registers or voices. The tones are mixed by a native float mixer.

What is not here: the voice chat's packets, codec and rules ([port/voice/](../voice)), the movies' container and picture
([assets/sound/](../assets/sound/README.md), [media/](../media/README.md)), and what opens the
output and sets its volume (`port/game/common/program/sound.cpp`).

## What is where

| Folder | Library | |
|---|---|---|
| `api/` | `openrac_taunter` | the engine as the rest of the port sees it |
| `control/` | `openrac_taunter` | the engine, and the game thread's half of it: its answers, and what goes between it and the mixer's thread. |
| `dsp/` | `openrac_taunter` | the voice: a decoded sample at a speed, through an envelope. |
| `effects/` | `openrac_taunter` | the effects: the game's reverb, and those a player may turn on ([Effects](#effects)). |
| `formats/` | `openrac_taunter_formats` | the games' sound data as it is on the disc, and WAV |
| `library/` | `openrac_taunter` | the port's own sounds and the packs' |
| `mix/` | `openrac_taunter` | the mixer: the game's 48 voices, the port's own, and the buses. |
| `output/` | `openrac_taunter`; `device_*` and `latency_*` are `openrac_taunter_output`, `capture.cpp` is `openrac_taunter_voice` (rac3 alone) | the output: the devices behind one interface, the ring, the mixer's thread, and the clock of what is heard |
| `sequencer/` | `openrac_taunter` | what turns the library's scripts into voices, on the mixer's thread. |
| `spatial/` | `openrac_taunter` | where a sound with a place is heard: stereo, headphones by a head's filters, 5.1 and 7.1 |
| `streams/` | `openrac_taunter` | the recordings: the worker that reads them, their rings, and how the mixer plays them. |

The code is in `openrac::taunter`, but for what moved here with its names: `formats/` is in `openrac::assets`,
`library/` and `sequencer/pitch.h` in `openrac::audio`.

## Interface

The engine is asked through `api/` alone. The other headers are the parts' own: the host program
uses the formats, the end of the mix (`mix/master.h`), the output and the menu's sounds directly.

| Header | What it declares |
|---|---|
| `api/engine.h` | `Engine`, the interface of a sound engine: `Sounds` (banks and 989snd's calls), `Streams` (recordings), `ModSounds`, and the mix; `make_engine` |
| `api/voice_source.h` | `ChatSound`: the other players' voices, each with a place; `Place` |
| `api/capture.h` | `ChatDevices`: the voice chat's microphone, and the output the player may choose for it; `SampleRing` |
| `api/echo_tap.h` | `EchoTap`: what the loudspeakers get, for whoever takes the echo out of the microphone's sound later |
| `api/types.h` | the plain types it takes and gives, and `Host`, what the engine asks of the program: the disc and the mods folder |
| `control/lanes.h` | `CommandLanes`: the commands to the mixer thread, a lane for each thread that sends, and the order they act in |
| `control/timeline.h` | `Timeline`: from the time of day to the frame a command acts at, and to how far the mixer is to have mixed |
| `control/silent_engine.h` | `SilentEngine`: for a program nobody hears, a copy of the game that plays a bot: the answers alone |
| `control/scene_lock.h` | `TickLine`, `TempoLoop`: how far the game's picture is, and at what tempo a scene's recording plays for it; and `kSlowing`, how it is slowed |
| `control/events.h` | `EventQueue`: what the mixer thread tells the game thread |
| `control/playing_engine.h` | `PlayingEngine`: the engine that plays, its parts put together |
| `control/movie_feed.h` | `MovieFeed`: a movie's sound on its way in, and which second of it is heard; `HeardDelay`, which moves a picture gently when the device's delay changes |
| `control/mod_sounds.h` | `EngineModSounds`: what the mods loaded, and which of it plays |
| `control/menu_sounds.h` | `MenuSounds`: the menu's sounds on their way to the mixer |
| `control/registry.h` | `Registry`: the banks and sounds there are, and every answer about them without waiting for the mixer |
| `control/recordings.h` | `Recordings`: the streams there are, and every answer about them without waiting for the mixer or the disc's reader |
| `control/later_log.h` | `LaterLog`: the game's lines for the log, which the recordings' worker writes, so that the game waits for neither the log's lock nor its file |
| `control/hold.h` | `Hold`: when the whole mix stands still, by the port's menu or for want of ticks |
| `control/game_calls.h` | `GameCalls`: which thread is the game's, and how much it asks for |
| `control/commands.h` | what the game's threads can tell the mixer |
| `control/waiting_commands.h` | `WaitingCommands`: what a full lane keeps on the sender's side, bounded by what there is |
| `control/loaded_bank.h` | `LoadedBank`: a bank as the game loaded it, its samples decoded |
| `control/bank_loader.h` | `BankLoader`: loads banks from memory or the disc, with the packs' sounds; and says what recording is at a sector |
| `control/snapshot.h` | the sound's part of a save state, written and read |
| `control/handles.h` | what two programs that play one game in step agree on: the handles the game holds and gets next |
| `control/lent_objects.h` | `LentObjects`, `ObjectSlot`: the big things the mixer uses, made and freed on the game thread |
| `control/spsc_queue.h` | `SpscQueue`: the queue between two threads under both, which never waits |
| `sequencer/sequencer.h` | `Sequencer`: does the commands about bank sounds, runs their scripts at 240 ticks a second, tells the voices what to play |
| `sequencer/script.h` | `Script`, one sound that plays, and `ScriptPool`, the fixed places for them |
| `sequencer/grains.h` | what each grain of a script does |
| `sequencer/lfo.h` | `Lfo`: a script's slow waves |
| `sequencer/library.h` | `Library`: what the scripts share (registers, random numbers, group volumes), and what a script does to its voices; `Family`, what it can do to other sounds, which the `Sequencer` does |
| `sequencer/voices.h` | `Voices`, what a mixer's voices can be told, and `VoiceTable`, whose each one is |
| `sequencer/duckers.h` | `Duckers`: the library's own ducking, four duckers, 60 steps a second, for sounds and recordings |
| `sequencer/library_rules.h` | `LibraryRules`: how loud each version of the console's library plays recordings, movies and a sound in the middle; a movie that another driver plays (`GameSound::library_movies`) has none of it |
| `sequencer/volume.h`, `sequencer/random.h` | the library's volumes, pans and random numbers. The third version squares the sound, tone and group volumes separately and keeps the requested volume linear |
| `dsp/sample.h`, `dsp/envelope.h`, `dsp/voice.h` | `Sample`, a sound decoded whole; `Envelope`, a tone's loudness over time; `Voice`, which plays the one through the other |
| `dsp/resampler.h` | `Resampler`: how a sample is read between its frames and at any speed: Clean (a sinc over 32 frames; recordings and the port's sounds) and Original (the console's, `dsp/console_weights.h`; the game's sounds) |
| `dsp/stretch.h` | `Stretch`: a sound slower or faster at its own pitch: it repeats beats of a voice, or leaves some out |
| `dsp/sinc.h` | Clean's sums in plain C++, for SSE2 and AVX2 (`sinc_x86.cpp`) and for NEON (`sinc_neon.cpp`) |
| `mix/mixer.h`, `mix/bus.h` | `Mixer`: the two pools of voices, what is summed where, and the player's volume of each `Bus` |
| `mix/tail_buffer.h`, `dsp/ramp.h` | `TailBuffer`: what is still heard of a sound that was cut; `Ramp`, and how long each fade takes |
| `mix/limiter.h` | `Limiter`: keeps the mix under full scale, down in time since it looks 1 ms ahead; `to_int16`, for a file |
| `mix/master.h` | `Master`: the end of the mix in the program's output: the player's volume, the limiters, and between the one for recordings and the one for the device the voice chat |
| `mix/port_board.h` | `PortBoard`: the mods' and the menu's sounds on their way to the mixer, in fixed places |
| `spatial/field.h` | `Field`: where the sounds with a place come together on the way to the loudspeakers or the ears |
| `spatial/hrtf.h` | `Hrtf`: sixteen directions as two ears hear them; `hrtf_data.inc` is written by [make_hrtf.py](../tools/hrtf/make_hrtf.py) from the SADIE II database |
| `spatial/panner.h`, `spatial/layout.h` | `pan`, `PlacedSound`: how loud a sound with a place is on each loudspeaker, and its way from one place to the next |
| `mix/mix_report.h` | `MixReport`: the lines of `OPENRAC_AUDIO_STATS` |
| `streams/track.h`, `streams/frame_ring.h` | `Track`: one recording, from the disc or a pack, decoded piece by piece into its ring |
| `streams/decode_worker.h` | `DecodeWorker`: the one thread that reads all of them ahead |
| `streams/stream_voice.h`, `streams/stream_player.h` | `StreamVoice` plays a recording and those put after it; `StreamPlayer`, all of them, by the game's commands |
| `streams/movie_player.h` | `MoviePlayer`: the mixer's half of a movie's sound |
| `streams/chat_player.h` | `ChatPlayer`: the mixer's half of the voice chat |
| `streams/positions.h` | `StreamPositions`: how far each stream is, from the mixer to the game's thread |
| `streams/scene_sync.h` | `SceneSync`: the recordings that are locked to a scene's picture, and how each does |
| `output/device.h` | `Device`: one playback device, by miniaudio, by SDL3 on iOS, or a test's; `FrameSource`, what it asks for frames |
| `output/output_core.h`, `output/ring.h` | `OutputCore`: all the output does but its threads: the ring and its size, a device that is late, silent, lost or another, a timer while there is none |
| `output/output.h` | `Output`: the same with its two threads, the mixer's and the one that opens devices |
| `output/tick_feed.h` | `TickFeed`: sound that a game's ticks mixed, for a device with a clock of its own (a game in step): some hundredths of a second between the two, played a little faster or slower to hold them together |
| `output/clock.h` | `HeardClock`: which frame leaves the speaker now, from what a device says; `SmoothClock` under it |
| `output/latency.h` | how each system is asked for a device's delay: `latency_windows.cpp`, `_apple`, `_linux`, `_android` |
| `mix/float_mode.h` | `AudioFloatMode`: how the audio threads count, held by their owner |
| `api/effects.h` | the effects a player may turn on: their names, words and needs, for settings, menu and mods |
| `effects/effect.h`, `effects/effect_table.cpp` | `Effect`: one of them; `EffectRow`: what the table has of it, a row each |
| `effects/effect_rack.h` | `EffectRack`: all of them in their places in the mix; runs those that are on |
| `effects/reverb.h` | `Reverb`: one of the library's effect types with its lines, made on the game's thread and lent to the mixer |
| `effects/reverb_network.h` | `ReverbNetwork`: the reverb as the console makes it, which `Reverb` has |
| `mix/renderer.h` | `Renderer`: the mixer thread's work, a quantum at a time, cut where its commands act |
| `formats/adpcm.h` | the console's sound ADPCM: 16-byte frames, their prediction filters, where a sample ends and loops (the same in all four games), and an encoder for what a pack replaces a sound with |
| `formats/vag.h` | VAG files: music and speech streams |
| `formats/sound_bank.h` | 989snd banks: the SFX block (sounds and their grain scripts) and the sample chunk; grain types as OpenGOAL names them for Jak's build of the same library |
| `formats/level_sounds_rac1.h` | what a RAC1 level says about its sounds beside the bank: the sound definitions and their remap, sound instances, environment sample points |
| `formats/wav.h` | WAV files: what a pack replaces a sound with, 16-bit PCM only |
| `sequencer/pitch.h` | notes to speeds, pitch bend |
| `library/ui_sounds.h` | the port's own menu sounds (not the game's): rounded pops (falling sines, a little filtered air) with a soft start, through a low-pass and a small room, handed to the engine whole (`Output`), while the game is paused too; the Infobot's and the receiving scenes' clips |
| `library/bank_replacements.h` | what a pack's sample does to a bank's sound: `BankReplacements`, `replace_sound_sample` |
| `library/sound_replacements.h` | `SoundReplacements`, the sounds packs replace (`audio/<key>.wav` of the mods folder, [extractor/AUDIO_MODDING.md](../../extractor/AUDIO_MODDING.md)): each sound's key, a hash of what it is, and its new sample |

The games drive it through their contract, `openrac/sound_engine.h`, whose
`port/game/common/lib/sound_engine.cpp` only checks arguments, stops exceptions and calls the
`Engine`. `snd.c` replaces the library at its API (rac1's calls, and Going Commando's and Up Your
Arsenal's client entry points, whose answers go to their callbacks at the next `snd_Pump` as the
library hands them on), loads banks, plays sounds, sets volumes and the reverb; rac1's command flush
passes the sounds the game batched. The game window's output pulls the mix through `make_engine`'s
`Engine::render`, and `Master` does the rest: the player's volume, the voice chat, the limiters. Music
and speech (VAG streams) are read ahead in pieces by one worker, a loop queued behind its intro; a
movie's sound, the menu's and the mods' go through the engine too. A movie's comes from the port's own
player (`program/movie.cpp`) or, by `openrac_movie_sound_push`, from a game that decodes its movies itself
(Size Matters' Bink). Not yet: reverb on streams.

A game that two computers play in step ([in_step.h](../game/common/include/openrac/in_step.h)) goes by what it is told
of its sounds, so both have to be told the same at the same tick. `Engine::go_in_step` has it as in a run that
repeats: the game's ticks render the sound, no clock is asked, and the output, on a clock of its own, takes it from
the `TickFeed`. `save_handles` and `load_handles` give both programs the same numbers for their banks and what comes
next. Deadlocked's campaign online has the same by `openrac_game_sound_by_ticks`: there each vertical blank mixes all
that the output would, and the device plays that from the `TickFeed`.

## Effects

What the port can add to the game's sound. All are off until the player turns them on (Game,
Sound, Extra effects; `sound_effects` in settings.ini, by the names here), and with all of them off the mix is what it
was without them, bit for bit. They read the game and never change it. In a match one that could give an advantage
has to be the same for every player; as long as nothing says so to all of them, it is off for each.

| Name | What it does | Where | In a match | Cost |
|---|---|---|---|---|
| `occlusion` | A sound behind a wall is dull (highs from 900 Hz) and 4 dB quieter; a voice half as much | each sound | off | 0.69 % |
| `team_radio` | A team mate near by speaks from his place; past 20 units his voice goes over to a radio, 400 to 3,200 Hz and a little overdriven, all of it from 40 on or when nobody knows where he is | each voice | off | 0.04 % |
| `distant_echo` | A blast more than 25 units away comes later, by the speed of sound at a metre a unit, and softer, down to 700 Hz and 4 dB at 100 units | each sound | off | 0.78 % |
| `room` | In a small room sounds ring as in the console's Studio A, in a large one as in its Hall, without a roof not at all; a voice less | each sound | off | 0.34 % |
| `underwater` | All but the port's menu and the voice chat is dull (from 700 Hz) while the camera is under water | the whole | off | 0.02 % |
| `ducking` | The music goes down by 8 dB while somebody speaks, unless the game has it lower already | the music | as chosen | 0.00 % |
| `stun` | For up to 1.2 s after a blast within 10 units all but the port's menu and the voice chat is dull (from 500 Hz) and 3 dB quieter | the whole | off | 0.01 % |

The cost is the most each takes, in percent of one core of an Intel desktop (`taunter_effect_table_test time`: 48 voices, all with
the effect); all together 1.8 %. What the game's thread reads for them, its lines through the level's walls among it, takes 0.04 ms a tick
on the same machine, 0.25 % of a core. The plan's limit for everything is 3 %.

An effect is made when it is first turned on, and kept: the far blasts then take 0.2 MB, the rooms 0.1, twice where the
voice chat has them too, the others next to nothing. A mod may put one of those whose row has a `mod_number` on a sound of its own
(`openrac_api.sound_effect_set`), whatever the player has on.

A new one is three things: a file in `effects/`, a row in `effects/effect_table.cpp`, a function in
[tests/taunter/effect_table.cpp](../tests/taunter/effect_table.cpp). The menu, the settings and the way into the mix come from the row, and
the tests all of them share go by the table. If it needs something of the game that no other does, it is asked for by
`EffectNeeds` and read once a tick by [sound_world.h](../game/common/sound_world.h).

## Depends on

- `openrac_taunter_formats`: `openrac_common` and `openrac_assets_core` (`assets/bytes.h`, the
  checked byte reader).
- `port/game/common/sound_world.h`, not here either, reads what the effects want to know of the game's world.
- `port/game/common/sound_slots.h`, which is not here, reads where the game's sounds are and hands that on
  (`Engine::place_sounds`).
- `openrac_taunter`: the formats, `openrac_common` (the log), `openrac_assets_disc` (the SHA-256
  the packs' keys are made from).
- `openrac_taunter_output`: `openrac_taunter` and miniaudio ([Miniaudio.cmake](../cmake/Miniaudio.cmake)), or SDL3
  on iOS, where miniaudio needs an Objective-C build. SDL is built without its audio on Windows, Linux and
  macOS; on Android it keeps it, since the Java side of SDL calls into it.

[port/tools/layering/rules.tsv](../tools/layering/rules.tsv) allows these edges within the layer,
and two into `formats/`: `assets`, whose PSS movies carry ADPCM, and `media`. The libraries are in
[cmake/Taunter.cmake](../cmake/Taunter.cmake), the output, which needs a window's build, in
[cmake/Window.cmake](../cmake/Window.cmake).

## State and threads

- The formats have none: every reader is a function of the bytes it is given, and the views it
  returns point into them. Any thread may call any of it.
- The contract makes the engine at its first call and never destroys it, since the output may still render while
  the program exits.
- The mixer thread's side (`CommandLanes::begin` and `next`, `EventQueue::send`,
  `ObjectSlot`) neither locks, waits, allocates nor frees. Each `CommandLane` belongs to the one
  thread that sends on it; `EventQueue::read`, the `BankLoader`, the `Registry` and its
  `LentObjects`, which owns every bank, to the game thread. The `Sequencer` is the mixer thread's as
  well: its scripts are in a pool made with it, and what a grain remembers from play to play is in
  the bank. So is the `Mixer`. A voice points to a sample that the game thread owns, and never after
  it has ended.
- The recordings have three threads. A `Track` is made and freed by the game's thread, its
  ring written by the `DecodeWorker`'s and read by the mixer's; it is freed once both have let go of it.
- The output has three threads: the device's (`OutputCore::take`), the mixer's (`mix`), and a worker
  (`tend`) that opens and closes devices, which can take long. The first two neither lock, wait, allocate
  nor free, but for the wait in which each spends its time. `HeardClock` is written by the mixer's and
  read by any.
- `PortBoard`, `MoviePlayer` and `ChatPlayer` stand between two threads each: the game's, or the voice chat's
  own, and the mixer's. They hold atomic numbers and fixed rings, and never wait.
- `SceneSync` is the mixer thread's; its two stretchers are made with the engine. The game's thread reads
  `now()` and `take_report()`.
- `Limiter` and `SoundReplacements` hold no lock either. `SoundReplacements` caches each sample it
  encodes, in a `const` call.
- `ui_sounds` keeps one state for the program behind a mutex: `play()` is called from the window's
  thread, which gives the sound to the engine.

## Errors

A damaged or unexpected file throws `AssetError` (`assets/bytes.h`) from the formats, with what was
being read and where; a lookup that may find nothing returns `std::optional` or null instead.

`LoadedBank` throws `assets::AssetError` for a bank that does not parse; the `BankLoader` turns that into a line in
the log and handle 0. `Registry::play` returns 0 when the sound does not exist, has no grains or its instance limit
refuses it; the other calls ignore a handle whose sound has ended. What a script asks for that is not done (a tone of
another bank, a word to a plug-in, a tone no voice is free for) is told once a kind, in the log.
`ui_sounds::play_pickup_audio` returns false when no clip is set for the item. `SoundReplacements`
logs how many sounds a pack replaces (info) and each file it cannot use (a warning; that sound stays
the game's own). A device that cannot be opened is asked for again, less and less often, and `OutputCore::why_not`
says why.

## Configuration

The module reads no setting itself: the program hands the player's volumes and filter on
(`openrac_sound_apply_settings`), and the delay they set for a device (`HeardLink`). `SoundReplacements::read` is given
the mods folder. It reads three variables ([docs/port/DEBUGGING.md](../../docs/port/DEBUGGING.md)):
`OPENRAC_AUDIO_FILTER` (`control/playing_engine.cpp`), `OPENRAC_AUDIO_REVERB` (`control/registry.cpp`) and
`OPENRAC_AUDIO_STATS` (`mix/mix_report.cpp`), which logs the mix's levels every 10 s, the limiter's counts
(`Limiter::take`) among them.

## Tests

The tests are in [tests/taunter/](../tests/taunter), a file each, on made-up data: nothing needs a
disc or a device. `ctest --preset release -R '^taunter_'` runs them all. Long made-up runs are held by what they came
to (`tests/taunter/record.h`): every answer to the last bit, the loudness of each part to a thousandth.

- `taunter_adpcm`: the SPU ADPCM decoder against values computed by hand, and the sample walk.
- `taunter_vag`, `taunter_sound_bank`: the VAG header; the 989snd bank reader on a synthetic
  two-sound bank.
- `taunter_level_sounds_rac1`: RAC1's sound remap, the gadget defs, the lookup by owner and the two
  sound sections of the gameplay file.
- `taunter_wav`: what a pack may replace a sound with, and what is refused.
- `taunter_pitch`: notes and bends as speeds.
- `taunter_duckers`: the library's ducking step by step, for every group, bank sounds and recordings; pause, hold, save
  state, two at once; the mix is the same bit for bit without one.
- `taunter_library_sounds`: on banks built by the test, through the whole core: volume and pan, a tone keyed on a voice
  and released, register and skipping grains, the registers all scripts read, instance limits, pausing
  groups and one sound alone, group volumes, mono, unloading.
- `taunter_sound_replacements`: the sounds packs replace and the keys, with the same answers as
  `extractor/test_audio.py`; a new sample as a voice plays it; what is left alone.
- `taunter_ui_sounds`: the menu sounds' soft starts, quiet peaks and short ends, and a held arrow's
  repeats no louder than one.
- `taunter_ui_sounds_characterisation`: the same as they are, by hash, so that a change shows.
- `taunter_lanes`: the commands' order in a lane and across lanes, a full lane, a wrong frame, the
  queue's wrap-around, and three senders against a mixer thread that may not use the heap.
- `taunter_events`: the events' order, a queue the game does not read, and that a lent object is
  freed on the game thread and only once the mixer is done with it, with both threads at work.
- `taunter_waiting_commands`: which command makes which other needless, and that those kept do the
  same as all of them.
- `taunter_registry`: the registry's answers in long made-up games as they were, a
  mixer that stands still for hours, one on its own thread, and the limits on banks.
- `taunter_bank_loader`: banks from memory, from a made-up disc and out of save states, with made-up
  packs on, off, switched and damaged.
- `taunter_timeline`: when a sound begins after the call, on a made-up device: always equally late,
  through late ticks, holds, device changes, sleep and save states.
- `taunter_device`: the output on a made-up device that is late, silent, lost, cannot be opened, runs at
  another rate or says wrong things of its position; the ring's size; sleep.
  `openrac_taunter_device_probe` shows how a real device serves it, and
  `openrac_taunter_call_to_sound` (Windows) measures from the game's call to the device.
- `taunter_output_threads`: the engine and the output on real threads, with a device that is lost on the way.
- `taunter_clock`: the clock of what is heard on noisy, wrong and missing positions: never back, and
  within 2 ms after 3 s.
- `taunter_scene_lock`: the plan's simulation of the scene's loop, with its numbers.
- `taunter_scene_sync`: S1 to S7 from the game's tick to the speaker, for 50, 59.94 and 60 ticks; the pitch
  of what is slowed; jumps, pauses, and what is left alone.
- `taunter_repeatable`: runs without a device repeat bit for bit, and give what they gave.
- `taunter_effects`: the reverb against the console's description, any change to it at any moment, the limiter and its
  look-ahead, and the reverbs' way to the mixer and back.
- `taunter_realtime`: that the guard on the mixer thread sees each thing that is not allowed, that a
  quantum asks the kernel for nothing, and what the audio threads' float mode changes.
- `taunter_game_thread`: that the game's calls about sounds and recordings never wait for the mixer.
- `taunter_volumes`: at 100 the mix is the one without volumes, each turns its own kind down, and the
  player's filter.
- `taunter_silent`: a program nobody hears: its banks load or are refused as anywhere, everything it plays is 0,
  and it has no thread and no output.
- `taunter_console_levels`: recordings, movies and sounds by their pan as loud as each version of the console's
  library plays them, through fades, pauses and every output.
- `taunter_movie`: a movie's flash and its click on a made-up device: together at any delay, through a lost
  device, a hitch and a hold; the whole tail, and nothing of a movie that was skipped.
- `taunter_space`: left, right, front, back and up in the four outputs, no jump while a sound goes around the
  listener, the game's volumes kept, a device with too few loudspeakers, and what eight moving voices cost.
- `taunter_port_sounds`: the mods' sounds as loud as their samples, their limits, and the menu's as they are
  made; held, turned down and stopped.
- `taunter_chat` (rac3 alone): the voices from made-up microphones to the ear: their place, their delay, a speaker's clock that is off, eight at once, mutes, and that a recording has none.
- `taunter_clicks`: that nothing which ends, pauses or changes a sound or a recording clicks, and that
  their starts are as sharp as ever.
- `taunter_streams`: recordings read in pieces against decoded whole, loops, chains and pairs without a
  seam, packs, a disc that is late, and made-up games as they were.
  `openrac_taunter_disc_recordings` does the first with every recording of a disc, for whoever has one.
- `taunter_grains`: each grain by itself, on voices that only take notes; the waves, which voice a
  tone gets, and the pool's limits.
- `taunter_sequencer`: random scripts with every kind of grain, as they were. `openrac_taunter_disc_banks` plays
  every bank of a disc, for whoever has one.
- `taunter_resampler`: the plan's quality table, SIMD against plain, Original against the console's
  documented formula, loops without a seam, speeds up to four times.
- `taunter_voices`: envelopes with the rates their fields mean, random tones as they were, how long each plays, and that a
  voice that has ended does not look at its bank again.
- `taunter_buses`: the port's sounds and the game's never take each other's voices, each bus has its
  share, a volume group goes on its bus, and an owner that is late changes no other's sound.
- `taunter_handles`: what two programs in step agree on comes back, and each way it can be damaged is refused.
- `taunter_tick_feed`: what a game's ticks mixed reaches a device whole, also when the two clocks differ a little; a
  hitch is silence without a click, and of too much the newest is kept.
- `taunter_snapshot`: a save state's sound comes back, and each way it can be damaged is refused.
- `taunter_contract`: the whole engine through the games' contract, with the guard on its mixer thread's part
  (`tests/taunter/watched_engine.cpp`); `taunter_sound_engine_watched` is `sound_engine` with it.
- `taunter_bench_smoke`, `taunter_scene_sound`: the bench's run without its times; a scene's drift
  counted
  ([docs/taunter/PROGRESS.md](../../docs/taunter/PROGRESS.md)).

Two tests of `port/game/common` use it: `snd_client` checks the native request client's
engine/callback ordering, synchronous waits, 64-bit callback arguments and dropping pending
callbacks on a program reset, without a game or device; `sound_engine` checks the VAG streams of
the game's sound engine on a disc made by the test, and a movie's sound in a run whose ticks make it.

## Further reading

- [SOUND_BANKS.md](../../docs/engine/formats/SOUND_BANKS.md) and
  [AUDIO.md](../../docs/engine/systems/AUDIO.md): the bank's format and the library's work, across
  the games; [MODS.md](../../docs/port/MODS.md): the sounds a pack replaces.
- [docs/port/DESIGN.md](../../docs/port/DESIGN.md), section 2: where the platform services and
  the assets sit.
- [extractor/AUDIO_MODDING.md](../../extractor/AUDIO_MODDING.md): how a sounds pack is made and
  named.
- [docs/port/DEBUGGING.md](../../docs/port/DEBUGGING.md): `OPENRAC_AUDIO_STATS` and the other
  sound variables.
