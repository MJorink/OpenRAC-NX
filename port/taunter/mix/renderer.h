// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The mixer thread's work, quantum by quantum: takes the commands, lets each act at its frame, runs
// the scripts, and mixes the sounds and the recordings in between. Its thread, and the ring it fills, are the output's (stage 4).

#pragma once

#include <array>
#include <cstdint>
#include <span>

#include "taunter/control/events.h"
#include "taunter/control/lanes.h"
#include "taunter/control/lent_objects.h"
#include "taunter/mix/mixer.h"
#include "taunter/mix/port_board.h"
#include "taunter/mix/tail_buffer.h"
#include "taunter/sequencer/duckers.h"
#include "taunter/sequencer/sequencer.h"
#include "taunter/streams/movie_player.h"
#include "taunter/streams/stream_player.h"

namespace openrac::taunter {

class Reverb;

// The mixer thread's side of the engine: takes the commands of the lanes, plays, and sends
// events. One thread's at a time.
//
// Neither copyable nor movable; large, so on the heap. The lanes and the events outlive it.
class Renderer {
public:
    // Reads `lanes` and tells `events`. `buses` is where each volume group goes, `filter` how samples are
    // read.
    // `game` is the game, whose library's rules say how loud it all is.
    Renderer(
        CommandLanes& lanes,
        EventQueue& events,
        const std::array<Bus, kVolumeGroups>& buses = kUsualBuses,
        Filter filter = Filter::Clean,
        const GameSound& game = {}
    );

    // Mixes the next frames, one quantum of any length, into the interleaved stereo `out`. A
    // command acts at its own frame, in the middle of the quantum too; a late one at the quantum's
    // start.
    //
    // While `held` the mix is silence, after a short fade: the scripts, the voices and the reverb stand
    // still, and go
    // on afterwards where they were. The frames go on, and so do the commands: one that starts a
    // sound then has it begin when the hold ends.
    //
    // Neither locks, waits, allocates, frees nor throws.
    void render(std::span<float> out, bool held = false) noexcept;
    // The same for `layout`. `around` gets what is for its loudspeakers after the first two, a sample for each in every
    // frame; in the other layouts it is empty.
    void render(std::span<float> out, bool held, Layout layout, std::span<float> around) noexcept;

    // Returns the sequencer.
    [[nodiscard]] const Sequencer& sequencer() const { return m_sequencer; }

    // Returns the recordings' streams.
    [[nodiscard]] StreamPlayer& streams() { return m_streams; }

    // Returns where the port's own sounds are asked for.
    [[nodiscard]] PortBoard& board() { return m_board; }

    // Returns the movies' sound.
    [[nodiscard]] MoviePlayer& movie() { return m_movie; }

    // Returns the voices and the buses.
    [[nodiscard]] Mixer& mixer() { return m_mixer; }

private:
    // Returns the next `frames` frames of m_around, silent, and goes past them.
    std::span<float> next_around(std::size_t frames) noexcept;
    // Has it all stand still from here, or go on, when `held` is not what it was.
    void hold(bool held) noexcept;
    // Has `reverb`, when there is one, be heard for `frames` frames more, down to silence.
    void leave_reverb(Reverb* reverb, std::int32_t frames) noexcept;
    // Has the reverb that is there fade while `next`, or none, takes over, at `frame`.
    void exchange_reverb(LentObject* next, std::int64_t frame) noexcept;
    // Adds what is left of the one before to `out`.
    void add_old_reverb(std::span<float> out) noexcept;
    // Returns the reverb in `slot`, or null.
    [[nodiscard]] static Reverb* reverb_in(const ObjectSlot& slot) noexcept;
    // Mixes `out` while everything stands still.
    void mix_held(std::span<float> out) noexcept;
    // Adds the reverb's next frames to `out`.
    void add_reverb(std::span<float> out) noexcept;
    // Does what `action` says, at `frame`.
    void act(const Action& action, std::int64_t frame) noexcept;
    // Does the part of `action` that is the reverb's.
    void act_on_reverb(const Action& action, std::int64_t frame) noexcept;
    // Runs the scripts and mixes `out`; `end` is the frame the quantum ends at.
    void play(std::span<float> out, std::int64_t end) noexcept;
    // Has the duckers take their step when it is due with the next `frames` frames.
    void step_duckers(std::size_t frames) noexcept;
    // Mixes `out`, as many frames as there are up to the next script tick at most.
    void mix(std::span<float> out) noexcept;

    CommandLanes& m_lanes;            // The engine's.
    EventQueue& m_events;             // The engine's.
    Mixer m_mixer;                    // The voices and the buses.
    Sequencer m_sequencer;            // The scripts.
    StreamPlayer m_streams;           // The recordings.
    Duckers m_duckers;                // The library's, for both.
    std::size_t m_until_duckers = 0;  // The frames until their next step.
    MoviePlayer m_movie;              // A movie's sound.
    PortBoard m_board;                // The mods' and the menu's.
    ObjectSlot m_reverb;              // The game's reverb, a Reverb; none while it is off.
    Ramp m_reverb_fade;               // Up from 0 after a hold.
    ObjectSlot m_old_reverb;          // The one before it, as long as it fades.
    Ramp m_old_fade{0.0f};            // Its way to silence.
    TailBuffer m_reverb_tail;         // What is left of a reverb that went, or of one that is held.
    bool m_held = false;              // What render() was last told.
    std::span<float> m_around;        // What is left of render()'s.
    std::int64_t m_mixed = 0;         // The frames mixed.
};

}  // namespace openrac::taunter
