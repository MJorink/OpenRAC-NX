// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The sound engine as the rest of the port sees it: the games' contract (openrac/sound_engine.h,
// whose functions say what each call means to the games) calls one Engine and nothing behind it.
// Behind it is the one that plays (control/playing_engine.h), or, for a copy of the game nobody hears, one that answers
// and no more (control/silent_engine.h).
//
// The game's thread makes every call but for render() and count_limited(), the output's, and
// stop_readers(), whoever ends the program. Handles are the
// engine's; 0 is none.

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

#include "taunter/api/types.h"

namespace openrac::taunter {

class ChatSound;
class SceneSync;
class Timeline;
struct HeardLink;

// The banks and their sounds: 989snd's calls.
class Sounds {
public:
    virtual ~Sounds() = default;

    // Loads the bank file at the start of `bytes`. Returns its handle, or 0 with a warning in the
    // log when it is not one.
    virtual std::uint32_t load_bank(std::span<const std::uint8_t> bytes) = 0;
    // Loads the bank file `offset` bytes past `sector` of the disc. Returns as load_bank does.
    virtual std::uint32_t load_bank_from_disc(std::uint32_t sector, std::uint32_t offset) = 0;
    // Cuts the bank's sounds and forgets it.
    virtual void unload_bank(std::uint32_t bank) = 0;

    // Plays sound number `sound` of `bank`. Returns its handle, or 0 when nothing plays.
    virtual std::uint32_t play(
        std::uint32_t bank, std::int32_t sound, const SoundParams& params
    ) = 0;
    // Changes what `mask` names: bit 0 the volume, bits 1 and 2 the pan, bit 3 the pitch modifier,
    // bit 4 the pitch bend; a stream takes the volume alone. Returns the handle while it plays,
    // else 0.
    virtual std::uint32_t set_params(
        std::uint32_t sound, std::int32_t mask, const SoundParams& params
    ) = 0;
    // Whether `sound` is still heard.
    virtual bool playing(std::uint32_t sound) = 0;
    // Releases `sound`.
    virtual void stop(std::uint32_t sound) = 0;
    // Cuts every sound; the streams play on.
    virtual void stop_all() = 0;
    // Stop these groups, including their recordings. Held music stays.
    virtual void stop_groups(std::uint32_t mask) = 0;
    // Local playback only. The volume used to compare copies is still the game's.
    virtual void set_heard(std::uint32_t sound, std::int32_t volume) = 0;

    // Sets the master volume of `group`, sounds and streams; 0x400 is full. `group` is below
    // kVolumeGroups.
    virtual void set_group_volume(std::int32_t group, std::int32_t volume) = 0;
    // Pauses, or continues, the sounds and the streams of the groups whose bits `mask` has.
    virtual void pause_groups(std::uint32_t mask) = 0;
    virtual void continue_groups(std::uint32_t mask) = 0;
    // Pauses one sound with those it has started, or one stream, or lets it go on: it has one pause, as in the
    // library, so one that goes on plays although its group was paused.
    virtual void pause(std::uint32_t sound, bool paused) = 0;

    // Sets a register that the scripts of all sounds read, `number` from 0 to 31; any other is ignored.
    virtual void set_register(std::int32_t number, std::int8_t value) = 0;
    // Has all that the game plays be alike on both sides, the library's playback mode 1, or be where its pans say.
    // A sound takes it up with its next tone, volume or pan.
    virtual void set_mono(bool mono) = 0;

    // Sets the reverb: libsd's effect `type` (0 off), its depth, delay and feedback.
    virtual void set_reverb(
        std::int32_t type, std::int32_t depth, std::int32_t delay, std::int32_t feedback
    ) = 0;
    // Moves the reverb's depth to `depth` over `delta` ticks.
    virtual void glide_reverb(std::int32_t depth, std::int32_t delta) = 0;
    // Sets ducker `index`, below kDuckers, of the console's library; a setting without a source takes it away. It stays
    // through a save state, which does not hold it: the game sets it as it starts its sound.
    virtual void set_ducker(std::size_t index, const DuckerSetting& setting) = 0;
};

// The recordings: music, speech and the scenes' sound.
class Streams {
public:
    virtual ~Streams() = default;

    // Plays, or queues, a recording. Returns its handle, or 0 for sector 0; held music answers for
    // new music.
    virtual std::uint32_t play(const StreamRequest& request) = 0;
    // Whether `stream` is still heard, or waits.
    virtual bool live(std::uint32_t stream) = 0;
    // Whether its first recording is ready to be heard.
    virtual bool buffered(std::uint32_t stream) = 0;
    // The milliseconds left in the recording playing; 0 once it has ended.
    virtual std::int32_t remaining_ms(std::uint32_t stream) = 0;
    // Returns the recordings a stream holds, the one playing and those after it; 0 once it has ended.
    virtual std::int32_t track_count(std::uint32_t stream) = 0;
    // Cuts `stream`; 0 is every stream.
    virtual void stop(std::uint32_t stream) = 0;
    // Pauses `stream`, or lets it go on.
    virtual void pause(std::uint32_t stream, bool paused) = 0;
    // Sets its volume; 0x400 is the recording's own.
    virtual void set_volume(std::uint32_t stream, std::int32_t volume) = 0;

    // Keeps the music at its sample while `held`.
    virtual void hold_music(bool held) = 0;
    // The port's own gain on the streams of `group`, 0 to 1, over the game's volumes, eased over a
    // tenth of a second. `group` is below kVolumeGroups.
    virtual void set_group_gain(std::int32_t group, float gain) = 0;

    // Writes the first streams there are to `states`. Returns how many it wrote.
    virtual std::size_t states(std::span<StreamState> states) = 0;

    // While `at_once`, play() returns only when the recording is read, for runs that repeat.
    virtual void read_at_once(bool at_once) = 0;
    // Returns whether it is so. Any thread.
    [[nodiscard]] virtual bool reads_at_once() const = 0;
    // Stops what reads recordings and waits for it: called once, before the program exits.
    virtual void stop_readers() = 0;
};

// How a mod's sound is played.
struct SoundParts {
    float volume = 1.0f;  // 1 being its own, as the pitch.
    float pitch = 1.0f;
    bool loop = false;  // Again and again.
};

// The mods' own sounds.
class ModSounds {
public:
    virtual ~ModSounds() = default;

    // Keeps a sound: interleaved samples in 1 or 2 channels, at `rate` hertz. Returns its number.
    virtual int add(std::span<const std::int16_t> samples, int channels, std::uint32_t rate) = 0;
    // Plays sound number `sound` at `volume` and `pitch`, 1 being its own. Returns its voice, or 0
    // when there is no such sound or no voice is free.
    virtual std::uint32_t play(int sound, float volume, float pitch, bool loop) = 0;
    // The same, from `spot`, `gain` loud for its distance, 0 to 1. It begins with the game's next tick, so that what is
    // set until then counts from its first frame on. Returns its voice, or 0.
    virtual std::uint32_t play_at(
        int sound, const SoundParts& parts, const SoundSpot& spot, float gain
    ) = 0;
    // Has the voice be at `spot` by now, `gain` loud for its distance. Returns false when it is over, or when the
    // engine knows no places for them.
    virtual bool place(std::uint32_t voice, const SoundSpot& spot, float gain) = 0;
    // Has the voice have so much, 0 to 1, of the effect a mod calls `effect` (EffectInfo::mod_number), in place of the
    // one it had. Returns false when it is over, or there is no such effect.
    virtual bool set_effect(std::uint32_t voice, int effect, float amount) = 0;
    // Changes a voice; a volume below 0 changes nothing. Returns whether it plays.
    virtual bool set(std::uint32_t voice, float volume, float pitch) = 0;
    // Cuts a voice.
    virtual void stop(std::uint32_t voice) = 0;
};

// The sound of a movie, which its player pushes as it reads it, and which its picture follows: the port's player
// (program/movie.cpp), or a game's own (openrac/sound_engine.h). The game's thread's.
class MovieSound {
public:
    virtual ~MovieSound() = default;

    // Begins a movie: what is left of the one before is not heard any more.
    virtual void begin() = 0;
    // Adds the movie's next `frames`, interleaved stereo at 48 kHz. Returns how many frames there was room
    // for: a third of a second when all of it is free.
    virtual std::size_t push(std::span<const std::int16_t> frames) = 0;
    // Returns the frames pushed and not mixed yet. A movie that lets them run out has a gap.
    [[nodiscard]] virtual std::size_t queued() const = 0;
    // Returns which second of the movie is heard `ahead_ns` from now, when a picture chosen now is on the
    // screen: what leaves the speaker, or without a device what would leave the output. It never goes back,
    // and a device's delay that changes moves it by a tenth of its pace at most. In a run that repeats there
    // is neither: it is what the ticks have mixed, whatever `ahead_ns`.
    virtual double heard(std::int64_t ahead_ns) = 0;
    // Ends it: what was pushed fades out at once.
    virtual void stop() = 0;
};

// The whole engine: what plays, and its mix, interleaved stereo at 48 kHz.
class Engine {
public:
    virtual ~Engine() = default;

    virtual Sounds& sounds() = 0;
    virtual Streams& streams() = 0;
    virtual ModSounds& mods() = 0;
    // Returns the movies' sound; null when nobody hears it.
    [[nodiscard]] virtual MovieSound* movie() = 0;

    // Returns where the other players' voices go; null as above.
    [[nodiscard]] virtual ChatSound* chat() = 0;
    // Adds the next frames of those voices to `out`, at `volume` over the player's for the chat. The rendering
    // thread's, after render(): apart, so that what is recorded in between has none of them.
    virtual void add_chat(std::span<float> out, float volume, Layout layout) = 0;

    // Fills `out` with the next frames of everything but the voice chat, 1 being full scale, not limited. One thread
    // renders at a time: the output's.
    virtual void render(std::span<float> out) = 0;
    // The same for `layout`, as many samples a frame as it has (channels_of).
    virtual void render(std::span<float> out, Layout layout) = 0;
    // Returns whether it wants to know where the sounds are: not in stereo, where the game's pan is all it needs.
    [[nodiscard]] virtual bool wants_places() const = 0;
    // Returns what the effects that are on want to know, as EffectNeeds (api/effects.h): none as long as all are off.
    [[nodiscard]] virtual std::uint8_t effects_need() const = 0;
    // Says what the world is like around the listener, for them. Once a tick while they want to know.
    virtual void set_world(const SoundWorld& world) = 0;
    // Has it ask `place_of` where each sound is that the game starts, for the effects that need it from the first
    // frame on; null: nobody knows. Asked on the game's thread, in Sounds::play().
    virtual void ask_places(PlaceOfStart place_of) = 0;
    // Says where sounds are, by now. One that was named stays there until it is named again.
    virtual void place_sounds(std::span<const SoundPlace> places) = 0;
    // The first render() through the engine's own limiter, in 16 bits, for a run without a device.
    virtual void render_limited(std::span<std::int16_t> out) = 0;
    // Counts, for the log, what the output's own limiter did.
    virtual void count_limited(std::size_t limited, float lowest) = 0;
    // The output mixes ahead of its device: what the game is told follows what is heard. Null:
    // every frame is heard as it is rendered.
    virtual void set_unheard(UnheardFrames unheard, void* user) = 0;

    // Has it sound as `settings` say, from now on.
    virtual void apply(const PlayerSettings& settings) = 0;

    // Returns the line from the time of day to the frames of the mix, which an output that has a clock
    // draws; null as above.
    [[nodiscard]] virtual Timeline* timeline() = 0;
    // The game ran a tick, as `tick` says: the recordings of a scene are kept with its picture from the first
    // tick on which they are heard in it. Nothing without a clock.
    virtual void scene_tick(const TickInfo& tick) = 0;
    // Returns where the output is to say what is heard, and what keeps the scenes; null as above. The
    // one is for any thread, of the other what is the game's.
    [[nodiscard]] virtual HeardLink* heard_link() = 0;
    [[nodiscard]] virtual SceneSync* scenes() = 0;
    // Returns the frame that is mixed next. The rendering thread's, or before there is one.
    [[nodiscard]] virtual std::int64_t next_frame() const = 0;

    // The port's menu holds the game: everything stops where it is, and the mix is silence.
    virtual void hold(bool held) = 0;
    // The game ran a tick; without one for stall_ns, everything is held as hold() does.
    virtual void ticked() = 0;
    // How long the mix plays on after the game's last tick, in nanoseconds.
    virtual std::int64_t stall_ns() = 0;
    // The silence mixed because the game stood, in nanoseconds, since the last call.
    virtual std::int64_t take_held_ns() = 0;

    // Has the game be played in step with another computer (openrac/in_step.h), or alone again. In step the game's
    // thread calls render(), so many frames a tick, and nothing it asks here is answered by the time: two programs
    // that ask the same at the same ticks get the same answers. Nor does hold(), or a late tick, stop anything.
    // Called while there is no output, and its timeline has stopped. Before the first bank is loaded, all of it begins
    // anew, the same in both programs.
    virtual void go_in_step(bool on) = 0;
    // Writes to `output` what the game's sounds are known by in this program (control/handles.h), and in step a
    // checksum of what plays. Returns the bytes written, or 0 when there is no room for them.
    virtual std::size_t save_handles(std::span<std::uint8_t> output) = 0;
    // Has the banks here and what comes next be known by what save_handles wrote, in this program or in another
    // that has the same banks. Every sound and recording is cut. Returns false, with everything as it was, when
    // `input` is damaged or a bank is not loaded here.
    virtual bool load_handles(std::span<const std::uint8_t> input) = 0;

    // Writes the loaded banks and the volumes to `output`, kSnapshotBytes long. Returns false when
    // it has another size or they do not fit.
    virtual bool save_snapshot(std::span<std::uint8_t> output) = 0;
    // Puts back what save_snapshot wrote. Returns false, with the sound as it was, when `input` is
    // no such snapshot.
    virtual bool load_snapshot(std::span<const std::uint8_t> input) = 0;
};

// Makes the engine for the program `host` describes. Call it once.
std::unique_ptr<Engine> make_engine(const Host& host);

}  // namespace openrac::taunter
