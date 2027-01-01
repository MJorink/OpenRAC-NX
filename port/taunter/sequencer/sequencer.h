// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The mixer's side of the bank sounds: takes the registry's commands about them, runs their scripts
// at the library's 240 ticks a second, tells the voices what to play, and the game thread what has
// ended.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "taunter/control/commands.h"
#include "taunter/control/events.h"
#include "taunter/control/lent_objects.h"
#include "taunter/sequencer/duckers.h"
#include "taunter/sequencer/library.h"
#include "taunter/sequencer/library_rules.h"
#include "taunter/sequencer/script.h"
#include "taunter/sequencer/voices.h"

namespace openrac::taunter {

// The output frames from one script tick to the next: 48,000 a second, 240 ticks.
constexpr std::size_t kFramesPerTick = 200;

// The scripts and what they need. The mixer thread's alone, from its commands to its ticks: nothing
// here locks, waits, allocates or frees.
//
// Neither copyable nor movable; large, so on the heap. The voices and the events outlive it.
class Sequencer final : private Family {
public:
    // Plays on `voices` and tells `events`. `rules` are the library's version's.
    Sequencer(Voices& voices, EventQueue& events, const LibraryRules& rules = {}) noexcept;
    Sequencer(const Sequencer&) = delete;
    Sequencer& operator=(const Sequencer&) = delete;

    // Does what `action` says, at `frame`. Returns false for one that is not about bank sounds. After
    // a Reset, whoever makes the sound has a part of its own to do.
    bool act(const Action& action, std::int64_t frame) noexcept;

    // Runs the script tick when one is due now, and returns how many of the next `frames` output
    // frames there are before the following one: the voices are to be mixed for so many, and then this
    // called again. `end` is the frame the quantum ends at, which sounds that end tell.
    std::size_t advance(std::size_t frames, std::int64_t end) noexcept;

    // Returns the groups whose sounds play now, as a ducker hears them: bit n is group n. One that is paused, or was
    // stopped and only fades, is not among them.
    [[nodiscard]] std::uint32_t groups_sounding() noexcept;
    // Gives the sounds of `groups` what `duckers` leave of them.
    void duck(std::uint32_t groups, const Duckers& duckers) noexcept;

    // Returns how many sounds there are, those that release and those that others started included.
    [[nodiscard]] std::size_t sounds() const noexcept { return m_scripts.size(); }

    // Adds to `sum` all that the ticks to come depend on. Two of them with the same sum that get the same commands
    // end each sound at the same tick.
    void add_to(Checksum& sum) const noexcept;

    // Returns what the scripts share.
    [[nodiscard]] const Library& library() const noexcept { return m_library; }

private:
    // Gives a bank its place; the sounds of the one before it are cut.
    void put_bank(const PutBank& put, std::int64_t frame) noexcept;
    // Starts a sound; the grains due at once run now.
    void play(const PlaySound& play, std::int64_t frame) noexcept;
    // Changes a sound.
    void set(const SetSound& set) noexcept;
    void place(const PlaceSound& place) noexcept;
    // Tells the voices of `script` where it is.
    void tell_place(const Script& script) noexcept;
    // ---- Family ----

    void start_child(Script& parent, const assets::ChildSoundParams& params) noexcept override;
    void stop_children(const Script& parent, std::int32_t sound) noexcept override;
    void become(Script& script, std::int32_t sound) noexcept override;

    void stop(Script& script) noexcept override { stop(script, {}); }

    void bend(Script& script, std::int32_t bend) noexcept override;

    // How to stop.
    struct Stop {
        bool force = false;  // At once: what is for a stop does not run.
        bool quiet = false;  // StopSound's.
    };

    // Stops `script` and its children.
    void stop(Script& script, const Stop& how) noexcept;
    // Returns whether another copy of `sound` may play at the volume `volume`; may stop one for it.
    bool make_room(const assets::SfxSound& sound, std::int32_t volume) noexcept;
    // Stops every sound that plays `sound`, for a new copy.
    void stop_copies(const assets::SfxSound& sound) noexcept;
    // Pauses `script` and its children, or lets them go on.
    void pause(Script& script, bool paused) noexcept;
    // Gives `script` the volume and the pan the game asks for, and its children what comes of them.
    void ask_place(Script& script, std::int32_t volume, std::int32_t pan) noexcept;
    // Has the script of `n` go, and its parent know.
    void remove(std::size_t n) noexcept;

    // Calls `body` with each child of `parent`.
    template <typename Body>
    void for_each_child(const Script& parent, const Body& body) noexcept {
        // As nearly always.
        if (parent.children == 0) {
            return;
        }

        // Anywhere among them; `body` may add more.
        for (std::size_t n = 0; n < m_scripts.size(); ++n) {
            if (m_scripts[n].parent == parent.handle) {
                body(m_scripts[n]);
            }
        }
    }

    // Pauses the sounds of some groups, lets those of others go on.
    void pause(const PauseGroups& pause) noexcept;
    // Sets a group's volume, for its sounds too.
    void set_group_volume(const SetGroupVolume& set) noexcept;
    // Tells the sounds of `group` that its volume is another, but for paused ones, which get it when they go on.
    void apply_group_volume(std::size_t group) noexcept;
    // Starts afresh.
    void reset(const Reset& reset, std::int64_t frame) noexcept;

    // Moves the script on one tick. Returns true when it is over and its voices are silent.
    bool tick(Script& script) noexcept;
    // Moves the script's waves on one tick, and gives its voices what comes of it.
    void tick_waves(Script& script) noexcept;
    // Tells the game thread that the sound of `handle` is over in the mix at `frame`.
    void send_ended(std::uint32_t handle, std::int64_t frame) noexcept;

    EventQueue& m_events;                        // The engine's; it outlives this.
    Library m_library;                           // What the scripts share.
    ScriptPool m_scripts;                        // The sounds there are.
    std::array<ObjectSlot, kBankSlots> m_banks;  // The banks, each a LoadedBank.
    std::size_t m_since_tick = 0;                // Frames since the last tick; 0 when one is due.
    std::uint32_t m_epoch = 0;                   // The last Reset's number.
    std::uint32_t m_next_child = 0;              // The next child's number.
    std::size_t m_children = 0;                  // How many children there are.
};

}  // namespace openrac::taunter
