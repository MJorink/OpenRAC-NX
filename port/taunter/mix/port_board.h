// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The port's own sounds on their way to the mixer: the mods' and the menu's. Each sound has a place on the
// board, on which its owner writes what it is to be and the mixer whether it is over. So there is no queue that
// could be full while no mixer runs, and what is asked twice counts once. It acts at the next block, a few
// milliseconds later at most, which no picture depends on.

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "taunter/api/types.h"
#include "taunter/dsp/sample.h"
#include "taunter/mix/bus.h"
#include "taunter/mix/mixer.h"

namespace openrac::taunter {

// Whose sounds they are.
enum class PortUser : std::uint8_t {
    Mods,  // On the mods' bus, at the volume the game has for its effects.
    Menu,  // On the menu's bus; heard while the menu holds the game.
};

// How one is asked for.
struct PortAsk {
    float speed = 1.0f;   // Its frames for one of the output's.
    float volume = 1.0f;  // 1 its own.
    bool placed = false;  // As in PortSettings, with the next four.
    Direction direction{};
    float reach = 1.0f;
    int effect = -1;
    float amount = 0.0f;
};

// A sound that was asked for: its place, and which one there.
struct PortSound {
    std::uint32_t place = 0;  // Below PortBoard::kPlaces.
    std::uint32_t use = 0;    // Counted from 1.
};

// The board. Each user has one thread that asks; act() is the mixer's. Nothing in it locks, waits, allocates or
// frees.
//
// Neither copyable nor movable. A sample belongs to who asks, until playing() says that it is over.
class PortBoard {
public:
    // The places of each user: several times the voices its bus has, for a sound that is stopped keeps its
    // place until the mixer has seen it.
    static constexpr std::size_t kPlacesEach = 64;
    static constexpr std::size_t kPlaces = kPlacesEach * 2;

    // ---- The user's thread ----

    // Starts `sample` as `ask` says. Returns it, or nothing when no place is free.
    std::optional<PortSound> play(PortUser user, const Sample& sample, const PortAsk& ask) noexcept;
    // Changes one; nothing when it is over.
    void set(const PortSound& sound, const PortAsk& ask) noexcept;
    // Ends one, with a short fade.
    void stop(const PortSound& sound) noexcept;
    // Returns whether the mixer has not ended it: it plays, or is to.
    [[nodiscard]] bool playing(const PortSound& sound) const noexcept;

    // ---- The mixer's thread ----

    // Does on `mixer` what is written, before a block. The mods' sounds are as loud as `effects` says; while the
    // game is `held` they stay as they are.
    void act(Mixer& mixer, float effects, bool held) noexcept;

private:
    // One place.
    struct Place {
        // Written by the user, the count last. Atomic, all of them.
        std::atomic<const Sample*> sample{nullptr};
        std::atomic<float> speed{1.0f};
        std::atomic<float> volume{1.0f};
        std::atomic<bool> placed{false};
        std::array<std::atomic<float>, 3> direction{};
        std::atomic<float> reach{1.0f};
        std::atomic<int> effect{-1};
        std::atomic<float> amount{0.0f};
        std::atomic<std::uint32_t> asked{0};    // How many sounds were asked for here.
        std::atomic<std::uint32_t> stopped{0};  // The last one that is to end.
        std::atomic<std::uint32_t> over{0};     // The mixer's: the last one that has.

        // The mixer's own.
        std::uint32_t seen = 0;  // The last one it started.
        PortVoice voice;         // Its voice.
        PortSettings settings;   // What that was told last.
    };

    // Writes `ask` to `place`: number by number, since each is eased by itself.
    static void write(Place& place, const PortAsk& ask) noexcept;
    // Returns what is written there, at `gain`.
    static PortSettings read(const Place& place, float gain) noexcept;
    // Does the user's part `user` of act().
    void act_for(PortUser user, Mixer& mixer, float gain) noexcept;

    std::array<Place, kPlaces> m_places;  // The mods', then the menu's.
};

}  // namespace openrac::taunter
