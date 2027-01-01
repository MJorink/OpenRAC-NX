// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The plain types of the sound engine's interface (engine.h).

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace openrac::taunter {

// The library's volume groups: 0, 3, 4 and 5 carry effects, 1 music, 2 speech.
constexpr std::size_t kVolumeGroups = 16;

// A ducker of the console's sound library: while anything of one volume group sounds, others are turned down. Numbers are
// 16.16, 0x10000 being 1.
struct DuckerSetting {
    std::int32_t source = -1;   // The group that turns the others down; -1 for no ducker.
    std::uint32_t targets = 0;  // Those it turns down: bit n is group n. The sixteenth never is.
    std::int32_t level = 0x1'0000;  // Down to what, squared as a group's volume is.
    // How long the way there takes, and the way back: a time of 1 is 30 steps of 1/60 of a second.
    std::int32_t down = 0;
    std::int32_t up = 0;
};

// The duckers there are.
constexpr std::size_t kDuckers = 4;

// The rate of the mix, and of everything given to it, in hertz.
constexpr int kOutputRate = 48'000;

// In a stream's handle and in no sound's, so that one number names either.
constexpr std::uint32_t kStreamTag = 0x40000000;

// The size of every snapshot of the sound (Engine::save_snapshot), in bytes.
constexpr std::size_t kSnapshotBytes = std::size_t{8} * 1024 * 1024;

// The versions of the console's sound library, 989snd, the games came with. They play the same calls differently loud
// (sequencer/library_rules.h).
enum class LibraryVersion : std::uint8_t {
    Unknown,  // Nothing is known of it: recordings as loud as on the disc.
    First,    // rac1's and rac2's.
    Second,   // rac3's.
    Third,    // rac4's.
};

// What sets a game's sound apart from another's.
struct GameSound {
    LibraryVersion library = LibraryVersion::Unknown;  // The library it came with.
    // The volume of the group its movies are in, 0x400 being full, with the game's own options as they come: ours do
    // not follow those, or a player who turns the effects off there would have silent movies.
    std::int32_t movie_volume = 0x400;
    // Whether the library plays its movies' sound. One that has another driver for them is as loud as on the disc.
    bool library_movies = true;
    // Whether its third library squares every volume of a bank's sound, that the game asks for and its waves' too, as
    // it does with a switch that its start sets.
    bool squares_every_volume = false;
};

// How a bank's sound is played: 989snd's four numbers. Sounds::set_params takes some of them.
struct SoundParams {
    std::int32_t volume = 0;      // 0x400 is the sound's own; or the library's word for keeping it.
    std::int32_t pan = 0;         // In degrees; or one of the library's words.
    std::int32_t pitch_mod = 0;   // In 1/128 of a semitone.
    std::int32_t pitch_bend = 0;  // -0x8000 to 0x7FFF, over the tone's bend range.
};

// A recording to play: a VAG file on the disc, or two of one length for stereo.
struct StreamRequest {
    std::uint32_t sector = 0;       // The file's, or the right channel's.
    std::uint32_t left_sector = 0;  // The left channel's; 0 for a mono recording.
    std::int32_t volume = 0;        // 0x400 is the recording's own.
    std::int32_t group = 0;         // The volume group.
    std::uint32_t queue_on = 0;     // A live stream's handle to play after; 0 for none.
    bool paused = false;            // Starts paused.
    bool loop = false;              // Plays again from its start at its end.
    bool one_voice =
        false;  // Mono, and the console plays it on one voice in the middle, not on two.
};

// One stream as it is now, for logs and measurements: nothing the game does may depend on it.
struct StreamState {
    std::uint32_t handle = 0;  // The stream's first handle, the same for its life.
    std::uint32_t newest = 0;  // Its newest: another once a recording is queued on it.
    std::int32_t group = 0;    // Its volume group.
    std::uint32_t rate = 0;    // The newest recording's rate in hertz.
    bool paused = false;       // True while it, its group or held music waits.
    std::uint64_t heard = 0;   // How much of it was heard, in frames of 48 kHz at its own tempo.
};

// Where a sound is for the listener, in the game's units: to the right, up and to the front.
using Direction = std::array<float, 3>;

// The place of a sound of the port.
struct SoundSpot {
    bool placed = false;    // False: in the middle, at its own level, as a radio is.
    bool centred = false;   // Its distance counts and its direction does not.
    Direction direction{};  // From the listener to it; its length is the distance.
    // The rest is for the effects (api/effects.h).
    float walls = 0.0f;  // How much of it stands behind walls, 0 to 1.
    float blast = 0.0f;  // How big a blast it is, 1 being an ordinary one; 0 for any other sound.
    // Of a voice: how much of it comes over the team's radio, 0 to 1. So much of it is in the middle, as it is.
    float radio = 0.0f;
};

// Where a sound of the game is, which its handle names.
struct SoundPlace {
    std::uint32_t handle = 0;  // Sounds::play()'s.
    Direction direction{};     // From the listener to it.
    float walls = 0.0f;        // SoundSpot's.
    float blast = 0.0f;        // The same, which counts when the sound begins alone.
};

// Asks the program where the sound number `sound` of its bank is, which the game starts now: `place`, without a
// handle. Returns false when nobody knows.
using PlaceOfStart = bool (*)(std::int32_t sound, SoundPlace& place);

// What the world is like around the listener, for the effects.
struct SoundWorld {
    bool underwater = false;  // The listener is under water.
    float stun = 0.0f;        // How much a blast near by still stuns him, 0 to 1.
    float closed = 0.0f;      // How much there is around and above him, 0 for open land to 1.
    float size = 0.0f;        // How far away that is, in the game's units.
};

// What the mix is made for.
enum class Layout : std::uint8_t {
    Stereo,      // Two loudspeakers, or headphones as if they were.
    Headphones,  // By a head's filters (spatial/hrtf.h).
    Surround51,  // Six loudspeakers.
    Surround71,  // Eight.
};

// How the player wants it, beside the volume of everything, which is the output's: each kind of sound's
// volume, 0 to 1, over the game's own.
struct PlayerSettings {
    float effects = 1.0f;          // The game's sounds, and the mods'.
    float music = 1.0f;            // Its music.
    float speech = 1.0f;           // Its speech, and the recordings of its scenes.
    float movies = 1.0f;           // The movies on the disc.
    float menu = 1.0f;             // The port's menu.
    float chat = 1.0f;             // The other players' voices.
    bool original_filter = false;  // Recordings too are read as the console does it, darker.
    std::uint32_t effects_on = 0;  // The effects that are on (api/effects.h, EffectSet).
};

// What the game was doing on a tick, for the engine to keep a scene's recording with its picture.
struct TickInfo {
    std::int64_t index = 0;    // The tick's number: one more each time.
    std::int64_t late_ns = 0;  // How long ago it was to run: its picture moves on from then.
    std::int64_t show_delay_ns =
        0;                     // From then to the tick's picture's being on the screen, about.
    double tick_rate = 60.0;   // The ticks a second the game means to run.
    double video_rate = 60.0;  // The ticks a second its recordings were made for: 59.94, 60 or 50.
    bool scene = false;        // Whether it is in a scene.
};

// What the engine asks of the program around it. Plain functions, so that a copy is always good;
// all of them may be called from any thread, and none is null. And what the game is.
struct Host {
    // Whether there is a disc to read.
    bool (*disc_available)() = nullptr;
    // Reads `size` bytes at byte `at` of the disc. Returns false when they are not all there.
    bool (*read_disc)(std::uint64_t at, void* dst, std::size_t size) = nullptr;
    // As read_disc, but stops at the disc's end. Returns the bytes read.
    std::size_t (*read_disc_some)(std::uint64_t at, void* dst, std::size_t size) = nullptr;
    // The mods folder whose sounds replace the game's; null for none.
    const char* (*mods_dir)() = nullptr;
    // A number that changes with the mods folder.
    unsigned (*mods_generation)() = nullptr;
    // The game.
    GameSound game = {};
    // True for a program nobody hears: a copy of the game that plays a bot.
    bool silent = false;
};

// Asks the output (`user`) how many of the frames rendered the device has not taken yet.
using UnheardFrames = std::size_t (*)(void* user);

}  // namespace openrac::taunter
