// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The buses: what the voices are summed on before it all comes together, one for each kind of sound, so
// that a volume or an effect can be for that kind alone.

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "taunter/api/types.h"

namespace openrac::taunter {

// The kinds of sound.
enum class Bus : std::uint8_t {
    Effects,  // The game's sounds.
    Music,    // Its music.
    Speech,   // Its speech, and the sound of its scenes.
    Movie,    // The sound of a movie file.
    Menu,     // The port's menu.
    Mods,     // The mods' own sounds.
    Chat,     // The other players' voices.
};

// The buses there are.
constexpr std::size_t kBuses = 7;

// The most frames mixed at once: from one script tick to the next (sequencer.h, kFramesPerTick).
constexpr std::size_t kMostFrames = 200;

// Which bus each of the library's volume groups plays on: 1 is music, 2 and 6 speech, the rest effects.
// The same in every version measured (docs/taunter/SYNC.md, Groups): bank sounds name 0, 3 and 4 alone, and
// recordings 1, 2 and, in rac2 and rac3, 6.
constexpr std::array<Bus, kVolumeGroups> kUsualBuses{
    Bus::Effects,
    Bus::Music,
    Bus::Speech,
    Bus::Effects,
    Bus::Effects,
    Bus::Effects,
    Bus::Speech,
    Bus::Effects,
    Bus::Effects,
    Bus::Effects,
    Bus::Effects,
    Bus::Effects,
    Bus::Effects,
    Bus::Effects,
    Bus::Effects,
    Bus::Effects,
};

// One bus, or anything else voices are summed on: a few frames of stereo. A value type; the mixer
// thread's.
class BusBuffer {
public:
    // Makes it silent for the next `frames` frames, kMostFrames at most.
    void clear(std::size_t frames) noexcept {
        m_frames = frames;
        m_used = false;
    }

    // Returns its frames to add to, and counts it as used from now on.
    [[nodiscard]] std::span<float> use() noexcept {
        // The silence is written only when something is to be added to it.
        if (!m_used) {
            std::ranges::fill(frames(), 0.0f);
            m_used = true;
        }

        return frames();
    }

    // Returns its frames, interleaved: what they hold says nothing unless it is used().
    [[nodiscard]] std::span<float> frames() noexcept {
        return std::span(m_samples).first(m_frames * 2);
    }

    // Returns whether anything was put on it since it was cleared. One that is not used is silent, and
    // needs no work.
    [[nodiscard]] bool used() const noexcept { return m_used; }

private:
    std::array<float, kMostFrames * 2> m_samples{};  // Interleaved stereo.
    std::size_t m_frames = 0;                        // How many of them are in use.
    bool m_used = false;                             // True once a voice was added.
};

}  // namespace openrac::taunter
