# Taunter: the gate

Twelve rows. None may be worse than today; one red row means the project is not finished. Compare
like with like: default settings, stereo, new effects off, the same device and build type, old
engine against new in turn, at least five runs, medians. Only the project owner can accept an
exception, in writing. "Today" is the engine of before Taunter, which is gone since stage 8; the last
comparison with it is in [PROGRESS.md](PROGRESS.md#the-last-comparison).

| ID | Row | Passes when | Today | Taunter |
|---|---|---|---|---|
| G1 | Quality | less distortion on every tone, no new clicks | tones below; clicks at nearly every cut, pause and jump of a volume | **green**: 91.5 to 91.9 dB on the tones, bank sounds and recordings alike; no clicks ([T3.4](PROGRESS.md#no-clicks-t34)). The owner heard no fault in the listening samples |
| G2 | PS2 fidelity | not further from the PS2 than today | measured in PCSX2: a swing, steps, shots and music 0.3 to 1.8 dB off in the middle, by third of an octave | **green** with the filter `Original`: 0.1 to 0.7 dB, nearer in every scene of the three games, loudness within 0.4 dB; the reverb to 0.02 dB, and nothing of a script left out ([stage 6](PROGRESS.md#stage-6-ps2-fidelity)). **Missed** by the default filter, 0.5 to 2.4 dB: it leaves out the console's own treble above a sample's range, on purpose. Since 30 December 2026 the game's sounds always have `Original`, and the default filter is for recordings alone: half of `rac3`'s tones have a rate under 15 kHz, and the default filter left nothing above half of it, which a player heard as muffled. Recordings, and `rac3`'s sounds in the middle, are at the console's level since 26 December 2026, by the owner's word ([the numbers](PROGRESS.md#the-console-s-levels)): passages with music and effects are 0.5 to 0.8 dB off now, 1.5 to 3.0 before. Speech and movies are within 0.2 dB of it in the scenes measured. A real console: not measured |
| G3 | Sync | never worse, does not grow with time | 60 scenes of three games: 150 ms at most, 27 to 43 ms at the end in the middle ([SYNC.md](SYNC.md#drift-today-t05)). Slow games, gaps, device changes and movies: open | 63 scenes: against the picture 5 to 10 ms at the end in the middle, 18 ms at most, and it does not grow ([SYNC.md](SYNC.md#drift-with-the-scene-lock-t44)). Slow games, gaps, a lost device and a late one on a made-up device within the plan's targets ([stage 4](PROGRESS.md#stage-4-output-clock-and-sync)). **Missed**: the plan has 20 ms for the whole scene, and a recording starts 25 to 45 ms late, which is made up for in the first second or two. After the first 4 s all 63 are within it; 4 were not until the loop read uneven ticks rightly. The flash-and-click movie is within 16.3 ms at 0, 60 and 250 ms of delay ([stage 5](PROGRESS.md#stage-5-movies-chat-and-space)). Open: a movie on a real device, Bluetooth, macOS, a phone |
| G4 | Stretching | steady pitch, no crackle; the owner approves by ear | nothing stretches today | **Green**: the owner confirmed it from the engine on 26 December 2026, on a usual, a deep and a `rac3` scene ([what was heard](PROGRESS.md#one-way-for-every-voice)). 45 and 55 ticks are measured and were not listened to. A stretcher of our own, which repeats beats of the voice: made-up voices of 70 to 300 Hz keep their pitch and 0.93 of their pulses at 0.75 to 1.05 of the tempo, tones their pitch within 1 cent, attacks their number, no step at the changes of path. The owner, 25 and 26 December 2026: of what was there before, blocks of 120 ms made the `rac2` scene metallic and blocks of 40 ms a deep voice robotic; of two ways for both they picked this one. **Known weakness**: a steady low tone under speech, 60 Hz, dips by some 13 dB for moments ([numbers](PROGRESS.md#one-way-for-every-voice)). The headphones sample of stage 5: no fault named |
| G5 | Delay | not later on any platform: average and spread, old output against new, on real devices ([why](PROGRESS.md#when-a-sound-begins-t25)) | needs a device; 20 ms are mixed ahead on a desktop, 0 on Android | **green** for button to sound on Windows with a USB headset: 23.9 ms at 60 ticks and at 50, against 26.0 and 24.6 ms; spread 0.1 ms against 7. Android, macOS, Linux, other devices, and microphone to headphones: open |
| G6 | Gaps | not more than today, goal zero | none in 63 levels of a minute on a fast PC; 30 minutes under load: open | **green** on Windows for this load: none in 168 minutes with every core busy, and none in 90 with the legacy engine. It was missed at first, one gap of 1.0 ms in most runs, until the mixer's and the device's threads got the priority SDL gives its own ([why](PROGRESS.md#stage-4-output-clock-and-sync)). Other systems and weaker computers: open |
| G7 | CPU | audio threads and the game's waits together not higher | the mix below; the waits need game runs | **green** on a desktop: 1.40 % of a core for 48 voices against 1.60 %, and no call of the game waits any more. A weak phone: **open** |
| G8 | Memory | peak not higher | one track below; a level needs game runs | **green**: 1.0 MB for the track against 20.4 MB; a whole level the same but for noise, below. Voice chat has a budget of its own, 1,000,000 bytes: 952,638 for eight voices, 821,486 for the four a server lets speak at once |
| G9 | Start | first music and bank loads not later | one track below; the rest needs game runs | **green**: the track is ready after 3.0 ms against 17.2 ms; banks load no slower ([T2.4b](PROGRESS.md#loading-a-bank-t24b)). In a game the music is asked for on the same tick as before, by the traces of 72 levels; from the start of the program to its first note is not measured by itself |
| G10 | Size | installers not bigger | needs the installers | **Open**: no installer was built. The programs are 0.17 MB smaller than with both engines (`rac1-ntsc` 42.66 MB, `rac2-ntsc` 47.73 MB, `rac3-pal` 74.50 MB); how much bigger than before Taunter is not measured |
| G11 | Battery | 30 minutes on the phone not worse | needs a device | **Open**: needs a phone |
| G12 | Features | all work | the contract is pinned by `taunter_contract` and `sound_engine`; the rest needs game runs | **green** by tests and by 72 levels, but for what is said [below](#the-features-g12); a phone and `rac4` with sound: open |

## The features (G12)

| Feature of the plan's list | Where it is proved |
|---|---|
| The SDK's sounds | `taunter_port_sounds`, `mod_*` |
| Sound packs, with the same file names | `taunter_sound_replacements`, with the answers of `extractor/test_audio.py`; `taunter_bank_loader`, `taunter_streams` |
| `OPENRAC_AUDIO_TICKED`, `_DUMP`, `OPENRAC_SOUND_LOG` | the runs of 72 levels |
| `OPENRAC_AUDIO_STATS`, `_REVERB`, `_BUFFER_MS` | as in stages 2 to 6; the output's ring in `taunter_device` |
| `OPENRAC_VOICE_TONE` | `voice` |
| Save states, old files too | `taunter_snapshot`, `taunter_registry`: the file's form is version 1, as it was |
| The moment the game learns that a sound has ended | 72 levels with the same trace as with the old engine |
| Group pause, photo mode, the port's menu, mute without focus | `taunter_contract`, `taunter_port_sounds`, `taunter_volumes`. By hand in a window: not tried anew after stage 8 |
| A movie's tail and languages | `taunter_movie`, `movie_clock`; a movie on a real device: open |
| The voice chat's privacy | `voice`, `taunter_chat`; a match with several players: open |
| `rac4` | it builds; its sound is not listened to |

## Measured on made-up sounds

`openrac_audio_bench`, old engine, Windows 11, Ryzen 7 9800X3D, Clang, RelWithDebInfo, five runs of
the program.

Quality: the tone against everything else in the mix. The goal is the plan's, for its Clean filter,
to be reached within 1 dB.

| Source and tone | Recordings today | Bank sounds today | Goal | Taunter, both | Taunter, Original filter |
|---|---|---|---|---|---|
| 44.1 kHz, 5 kHz tone | 33.9 dB | 46.5 dB | 92.7 dB | 91.9 dB | 56.3 dB |
| 44.1 kHz, 10 kHz tone | 20.4 dB | 26.4 dB | 82.2 dB | 91.8 dB | 35.9 dB |
| 44.1 kHz, 15 kHz tone | 11.1 dB | 13.8 dB | 71.2 dB | 91.5 dB | 19.8 dB |
| 22.05 kHz, 5 kHz tone | 20.4 dB | 26.4 dB | 82.2 dB | 91.8 dB | 35.9 dB |

Cost:

| What | Today | Taunter |
|---|---|---|
| 48 voices | 1.60 % of a core | 1.40 % |
| 48 voices with the reverb | 1.67 % of a core | 1.54 % |
| One mono recording | 0.07 % of a core | 0.07 %, its decoding included; 0.17 % while a scene stretches it |
| Memory at most while a mono track of 180 s starts | 20.4 MB | 1.0 MB |
| That track, from play to ready, its file in the system's cache | 17.2 ms | 3.0 ms |

Both are the middle of five runs in turn, on 26 December 2026, right before the old engine went. The 1.0 MB are the part of the
file its pack's key is made from; without a pack a stereo recording takes 0.35 MB. The same program on Linux
(GCC, -O2, WSL, five runs):

| What | Old engine | Taunter |
|---|---|---|
| 48 voices | 1.66 % of a core | 1.63 % |
| 48 voices with the reverb | 1.75 % of a core | 1.69 % |
| One mono recording | 0.07 % of a core | 0.05 % |
| Memory at most while the track starts | 20.4 MB | 1.0 MB |
| The track, from play to ready | 23.6 ms | 3.0 ms |
| The four tones of a recording | 33.9, 20.4, 11.1, 20.4 dB | 91.9, 91.8, 91.5, 91.8 dB |

The most private memory of the whole program in the first 30 s of `rac3-pal` level 5, five runs in turn:
1,231.3 MB with the old engine, 1,231.8 MB with the new one. Two runs of the old engine differ by up to
1.6 MB: the sound is too small a part of the whole for this to show it.

The bench also prints a hash of each mix. Hashes compare only on one platform and build, so none is
kept here: take them before and after a change on the same machine.

## Peaks (T0.3)

The most at once in the first minute of every level, in real time, unattended. Play with the hands on
the pad can go higher.

| Game | Levels | Voices | Sounds (scripts) | Recordings | Sound calls in a tick | Loudest, before the limiter |
|---|---|---|---|---|---|---|
| `rac1-ntsc` | 19 | 27 | 26 | 2 | 26 | +0.6 dBFS |
| `rac2-ntsc` | 20 | 14 | 13 | 2 | 15 | +1.8 dBFS |
| `rac3-pal` | 24 | 42 | 24 | 2 | 33 | +4.0 dBFS |

The plan's start values hold: 512 scripts are 19 times the peak (at least four are asked for), and
4,096 slots are over a hundred ticks of commands.
