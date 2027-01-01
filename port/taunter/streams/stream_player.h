// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The mixer's side of the recordings: takes the commands about them, plays them onto their buses, and
// tells the game's thread how far each is and what has ended.

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

#include "taunter/control/commands.h"
#include "taunter/control/events.h"
#include "taunter/dsp/ramp.h"
#include "taunter/mix/mixer.h"
#include "taunter/sequencer/duckers.h"
#include "taunter/sequencer/library_rules.h"
#include "taunter/streams/positions.h"
#include "taunter/streams/scene_sync.h"
#include "taunter/streams/stream_voice.h"

namespace openrac::taunter {

// The streams there are. The mixer thread's alone, but for set_gain(): nothing here locks, waits,
// allocates or frees.
//
// Neither copyable nor movable; large, so on the heap. The mixer and the events outlive it.
class StreamPlayer {
public:
    // Plays onto the buses of `mixer`, as loud as `rules` has it, and tells `events`.
    StreamPlayer(Mixer& mixer, EventQueue& events, const LibraryRules& rules = {});
    StreamPlayer(const StreamPlayer&) = delete;
    StreamPlayer& operator=(const StreamPlayer&) = delete;

    // Does the part of `action` that is about streams, at `frame`: some commands are for sounds too.
    void act(const Action& action, std::int64_t frame) noexcept;

    // Begins a block of `frames` frames, over which the port's gains move on. Before the buses are mixed,
    // since what is paused leaves its rest there.
    void begin(std::size_t frames) noexcept;

    // Has begin() go by the time `now_ns`, so that the recordings of a scene can be kept with its picture.
    void tell_time(std::int64_t now_ns) noexcept { m_now_ns = now_ns; }

    // Has everything stand still for `frames` frames, the game's ticks too.
    void stand_still(std::int64_t frames) noexcept { m_sync.hold(frames); }

    // Ends a block in which it all stood still, in place of end().
    void end_held(std::int64_t frame) noexcept;

    // Mixes the block's next `frames` frames onto the buses, kMostFrames at most.
    void mix(std::size_t frames) noexcept;
    // Has everything that plays fade out from here, and in again when it goes on (Mixer::hold).
    void hold() noexcept;
    // Ends the block at `frame`: says how far each stream is, and what has ended.
    void end(std::int64_t frame) noexcept;

    // Sets the port's own gain on the streams of `group`, 0 to 1. It gets there within a tenth of a
    // second. Any thread.
    void set_gain(std::size_t group, float gain) noexcept {
        // A number by itself.
        m_gain_targets[group].store(gain, std::memory_order_relaxed);
    }

    // Returns what keeps a scene's recordings with its picture.
    [[nodiscard]] SceneSync& sync() noexcept { return m_sync; }

    // Returns where whoever has the output says what is heard. Any thread.
    [[nodiscard]] HeardLink& heard() noexcept { return m_heard; }

    // Returns the master volume of `group`, for what is mixed elsewhere.
    [[nodiscard]] std::int32_t group_volume(std::size_t group) const noexcept {
        return m_group_volumes[group];
    }

    // Returns the groups whose streams are heard now, as a ducker hears them: bit n is group n.
    [[nodiscard]] std::uint32_t groups_sounding() const noexcept;
    // Has the streams of `groups` go to what `duckers` leave of them, in a line to the duckers' next step.
    void duck(std::uint32_t groups, const Duckers& duckers) noexcept;

    // Returns what the duckers leave of `group` now, 0 to 1.
    [[nodiscard]] float ducked(std::size_t group) const noexcept { return m_ducks[group].now(); }

    // Returns how many streams there are.
    [[nodiscard]] std::size_t streams() const noexcept { return m_count; }

private:
    // One stream.
    struct Stream {
        StreamVoice voice;          // What it plays.
        std::int32_t volume = 0;    // 0x400 is the recording's own.
        int pan = 0;                // Degrees from the middle.
        bool one_voice = false;     // Mono, on a single voice.
        double level = 1.0;         // What the library's rules leave of it.
        std::size_t group = 0;      // Its volume group.
        bool paused = false;        // By the game.
        bool group_paused = false;  // With its group.
        bool rested = false;        // True when the game had it stand still in the last block.
        bool waited = false;        // True when it stands still in this block.
        std::int64_t tick = 0;      // The tick that last asked for it to play or to stand.
    };

    // Each command's part.
    void play(const PlayStream& play) noexcept;
    void stop(std::size_t slot, std::int64_t frame) noexcept;
    void pause_groups(const PauseGroups& pause) noexcept;
    void reset(std::int64_t frame) noexcept;
    void act_on_scene(const Action& action) noexcept;

    // Returns the stream in place `slot` when it is `stream`, else null.
    [[nodiscard]] Stream* find(std::uint32_t stream, std::size_t slot) noexcept;
    // Returns whether `stream` stands still.
    [[nodiscard]] bool waits(const Stream& stream) const noexcept;
    // Leaves the next `frames` frames of `stream` on its bus, in a line down to silence. It does not move.
    void leave(std::size_t slot, std::int32_t frames) noexcept;
    // Has every stream that starts, stops or goes on now be the doing of the tick under way.
    void note_tick() noexcept;
    // Finds which streams stand still in this block, by the game's word or for their picture.
    void settle(std::size_t frames) noexcept;
    // Has the stream in `slot` leave out what its picture has passed. Returns whether it is not through
    // with it, and is to be silent meanwhile.
    bool seeks(std::size_t slot) noexcept;
    // Returns how loud `stream` is from here on, for `frames` frames.
    [[nodiscard]] StreamLoudness loudness(const Stream& stream, std::size_t frames) const noexcept;
    // Gives back the recordings the stream in place `slot` is done with.
    void give_back(std::size_t slot, std::int64_t frame) noexcept;
    // Forgets the stream in place `slot`.
    void forget(std::size_t slot) noexcept;

    Mixer& m_mixer;                              // The engine's.
    const LibraryRules m_rules;                  // The game's library's.
    HeardLink m_heard;                           // What is heard, for m_sync.
    SceneSync m_sync;                            // The locked ones' tempo.
    std::int64_t m_now_ns = 0;                   // tell_time()'s; 0 for none.
    EventQueue& m_events;                        // The engine's.
    std::array<Stream, kMostStreams> m_streams;  // By the place the game's thread gives them.
    // The places in use, in the order their streams started: the sum's last bit depends on it.
    std::array<std::size_t, kMostStreams> m_order{};
    std::size_t m_count = 0;                                    // How many of them.
    std::array<std::int32_t, kVolumeGroups> m_group_volumes{};  // By group.
    std::array<Ramp, kVolumeGroups> m_ducks;                    // What the duckers leave, by group.
    bool m_music_held = false;                                  // HoldMusic's.
    bool m_mono = false;                                        // SetMono's.

    std::array<std::atomic<float>, kVolumeGroups>
        m_gain_targets;                                // Where the port's gains go. Atomic.
    std::array<double, kVolumeGroups> m_gains{};       // Where they are at the block's end.
    std::array<double, kVolumeGroups> m_gains_from{};  // And at its beginning.
    std::size_t m_block = 0;                           // The block's frames.
    std::size_t m_done = 0;                            // Those that are mixed.
};

}  // namespace openrac::taunter
