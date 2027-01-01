// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// What the game's threads can tell the mixer thread (lanes.h carries it). Each command is plain data
// that sets something to a value, never one that adds to what is there: so of two that set the same
// thing, the later one alone is enough (waiting_commands.h).

#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <variant>

#include "taunter/api/types.h"

namespace openrac::taunter {

class LentObject;

// ---- What both sides count on ----

// The banks at once: the mixer has a place for each. A level's are a few (assumed); the 99 of
// Ratchet & Clank 3's whole disc would fit.
constexpr std::size_t kBankSlots = 128;
// The sounds at once, those included that are over in the mix and not yet for the game. The busiest
// level has 26 (docs/taunter/GATE.md, Peaks). Each has one event to come, for which the event queue
// keeps room (events.h), and a script in the mixer (sequencer/script.h).
constexpr std::size_t kMostSounds = 1024;
// The registers that all scripts share.
constexpr std::int32_t kGlobalRegisters = 32;
// libsd's reverb types, 0 for none to 9.
constexpr std::int32_t kReverbTypes = 10;

// ---- The commands ----

// Puts `bank`, or nothing for null, in the place `slot`. What was there goes back (LentObjects), its
// sounds cut first.
struct PutBank {
    std::uint32_t slot = 0;      // The place, below kBankSlots.
    LentObject* bank = nullptr;  // Owned by LentObjects; a LoadedBank.
};

// Starts a sound. The registry has checked that it is there and may start.
struct PlaySound {
    std::uint32_t handle = 0;  // The game's handle for it.
    std::uint32_t slot = 0;    // Its bank's place.
    std::uint32_t sound = 0;   // Its number in the bank.
    SoundParams params;        // As the game asked, the library's words for "keep" included.
    float distance = 0.0f;     // From the listener to it; 0 when nobody said.
    float walls = 0.0f;        // SoundSpot's, as the next.
    float blast = 0.0f;
};

// Changes a sound; one that is over is left alone.
struct SetSound {
    std::uint32_t handle = 0;  // The sound.
    std::int32_t mask = 0;     // What to change, as Sounds::set_params has it.
    SoundParams params;        // The values; one the mask does not name says nothing.
};

// Releases a sound; one that is over is left alone.
struct StopSound {
    std::uint32_t handle = 0;  // The sound.
    // Its limit does it, for a new copy: it starts nothing more, not even what is for a stop.
    bool quiet = false;
};

// Says where a sound is; one that is over is left alone.
struct PlaceSound {
    std::uint32_t handle = 0;  // The sound.
    Direction direction{};     // From the listener to it.
    float walls = 0.0f;        // SoundSpot's.
};

// Cuts every sound. Their Ended events do not come.
struct StopAll {};

// Sets a group's master volume.
struct SetGroupVolume {
    std::uint32_t group = 0;  // Below kVolumeGroups.
    std::int32_t volume = 0;  // 0x400 is full.
};

// Starts a stream with its first recording, or puts another after those it has. One that has ended
// just now, before the mixer heard of it, starts again with it.
struct PlayStream {
    LentObject* track = nullptr;  // Owned by LentObjects; a Track.
    std::uint32_t stream = 0;     // The stream's number, its first handle.
    std::uint32_t slot = 0;       // Its place, below kMostStreams.
    std::uint32_t before = 0;     // How many recordings it had before this one.
    // What it starts at; one that plays keeps what it has.
    std::int32_t volume = 0;    // 0x400 is the recording's own.
    std::uint8_t group = 0;     // Its volume group, below kVolumeGroups.
    bool paused = false;        // The game's own pause.
    bool group_paused = false;  // Its group's.
    bool loop = false;       // Plays the recording again and again, until another comes after it.
    bool one_voice = false;  // StreamRequest's.
};

// Cuts a stream; one that is over is left alone, as in the two after this.
struct StopStream {
    std::uint32_t stream = 0;  // The stream.
    std::uint32_t slot = 0;    // Its place.
};

// Sets a stream's volume.
struct SetStreamVolume {
    std::uint32_t stream = 0;  // The stream.
    std::uint32_t slot = 0;    // Its place.
    std::int32_t volume = 0;   // 0x400 is the recording's own.
    std::int32_t pan = 0;      // Degrees from the middle.
};

// Pauses a stream, or lets it go on: both of its pauses as they are to be.
struct PauseStream {
    std::uint32_t stream = 0;   // The stream.
    std::uint32_t slot = 0;     // Its place.
    bool paused = false;        // The game's own.
    bool group_paused = false;  // Its group's.
};

// Keeps the music's streams where they are, whatever is asked for them, or lets go of them.
struct HoldMusic {
    bool held = false;  // What it is to be.
};

// Sets one of the library's duckers.
struct SetDucker {
    std::uint32_t index = 0;  // Which, below kDuckers.
    DuckerSetting setting;    // What it does; without a source it is taken away.
};

// Pauses the sounds and streams there are of some groups, and lets those of others go on. A bit is a group; none
// is in both masks.
struct PauseGroups {
    std::uint32_t pause = 0;   // The groups to pause.
    std::uint32_t resume = 0;  // The groups to let go on.
    std::uint32_t stop = 0;    // Stop takes precedence. Recordings receive individual stops.
};

// Pauses a sound with those it has started, or lets it go on, whatever its group is; one that is over is left alone.
struct PauseSound {
    std::uint32_t handle = 0;  // The sound.
    bool paused = false;       // What it is to be.
};

// Sets a register that all scripts read.
struct SetRegister {
    std::uint32_t number = 0;  // Below kGlobalRegisters.
    std::int8_t value = 0;     // What it is to hold.
};

// Has what the game plays be alike on both sides, or not (Sounds::set_mono).
struct SetMono {
    bool mono = false;  // What it is to be.
};

// Sets the reverb. A new type, or a new length of its lines, is a new effect; the old one goes back
// (LentObjects), its tail cut.
struct SetReverb {
    LentObject* effect =
        nullptr;                // Owned by LentObjects; a Reverb. Null for no reverb, or to keep.
    bool keep = false;          // True to leave the effect that is there, and `effect` null.
    std::int32_t depth = 0;     // 0 to 0x7FFF.
    std::int32_t feedback = 0;  // 0 to 127.
};

// Moves the reverb's depth.
struct GlideReverb {
    std::int32_t depth = 0;  // Where to.
    std::int32_t delta = 0;  // Over so many of the library's ticks.
};

// Starts afresh, as a loaded save state asks: all that plays cut, every object given back, every setting
// as in the beginning.
struct Reset {
    std::uint32_t epoch = 0;  // The number events carry from now on (events.h).
};

// A tick of the game has run, and its picture is on its way.
struct SceneTick {
    std::int64_t index = 0;    // The tick's number: one more each time.
    std::int64_t time_ns = 0;  // When its picture's time began, by the timeline's clock.
    std::int32_t show_ns = 0;  // From then to its picture's being on the screen.
    float tick_rate = 60.0f;   // The ticks a second the game means to run.
    float video_rate = 60.0f;  // The ticks a second its recordings were made for.
};

// Locks a stream to the game's picture (control/scene_lock.h), until it ends or UnlockStreams.
struct LockStream {
    std::uint32_t stream = 0;  // The stream.
    std::uint32_t slot = 0;    // Its place.
};

// Lets every locked stream play at its own tempo again.
struct UnlockStreams {};

// The local listener's volume in online co-op. Negative restores the game's volume.
struct SetHeard {
    std::uint32_t handle = 0;
    std::int32_t volume = -1;
};

// What a command does.
using Action = std::variant<
    PutBank,
    PlaySound,
    SetSound,
    StopSound,
    StopAll,
    SetGroupVolume,
    PauseGroups,
    SetReverb,
    GlideReverb,
    PlayStream,
    StopStream,
    SetStreamVolume,
    PauseStream,
    HoldMusic,
    SceneTick,
    LockStream,
    UnlockStreams,
    PlaceSound,
    PauseSound,
    SetRegister,
    SetDucker,
    SetHeard,
    SetMono,
    Reset>;

// One command. Copied through the lane, so it is plain data and small.
struct Command {
    std::int64_t frame = 0;  // The output frame at which it acts.
    Action action;           // What it does.
};

static_assert(std::is_trivially_copyable_v<Command>);
static_assert(sizeof(Command) <= 64);

}  // namespace openrac::taunter
