// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The duckers of the console's sound library, which rac2's, rac3's and rac4's have and rac1's has not. The games set them:
// rac2 and rac3 one, which has the messages during play (group 6) turn the music and the effects down.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "taunter/api/types.h"

namespace openrac::taunter {

// The frames of the mix from one step of the duckers to the next: the library takes one at every fourth of its 240 ticks a
// second.
constexpr std::size_t kDuckerStep = 800;

// The duckers, and how far down each group is. A value type; the mixer thread's.
class Duckers {
public:
    // No ducker, and every group at its own volume.
    Duckers() noexcept { reset(); }

    // Sets ducker `index`, below kDuckers. It starts from the top, whatever was there. One without a source is none: its
    // groups come back at the next step, at once.
    void set(std::size_t index, const DuckerSetting& setting) noexcept;

    // Takes a step, with the groups that sound: bit n is group n. Returns the groups whose gain is another now.
    std::uint32_t step(std::uint32_t sounding) noexcept;

    // Returns the gain on `group`, 0 to 1, below kVolumeGroups: the library squares what its duckers leave.
    [[nodiscard]] float gain(std::size_t group) const noexcept { return m_gains[group]; }

    // Returns whether a step would change nothing, whatever sounds.
    [[nodiscard]] bool resting() const noexcept;

    // Starts afresh.
    void reset() noexcept;

private:
    // The library's 1.
    static constexpr std::int32_t kFull = 0x1'0000;

    // One of them.
    struct Ducker {
        std::int32_t source = -1;  // DuckerSetting's, as the next two.
        std::uint32_t targets = 0;
        std::int32_t level = kFull;
        std::int32_t down = 1;  // What a step takes off, and what one gives back.
        std::int32_t up = 1;
        std::int32_t now = kFull;  // Where it is.
    };

    // Returns a step's share of `way` when all of it takes `time`.
    static std::int32_t share(std::int32_t way, std::int32_t time) noexcept;

    std::array<Ducker, kDuckers> m_duckers{};
    std::array<std::int32_t, kVolumeGroups>
        m_levels{};                              // By group, where the lowest of its duckers is.
    std::array<float, kVolumeGroups> m_gains{};  // The same, squared.
};

}  // namespace openrac::taunter
