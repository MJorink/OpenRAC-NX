// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The sequencer's random numbers: the same sequence in every run, so that runs repeat. The sound
// library drew them from its processor's rand(); this is newlib's 15-bit one, from the same seed.

#pragma once

#include <cstdint>

namespace openrac::taunter {

// One sequence of numbers. A value type; the mixer thread's.
class Random {
public:
    // Returns the next number, 0 to 0x7FFF.
    std::int32_t next() noexcept {
        // The generator's own factor and step; its upper bits are the number.
        m_state = m_state * 0x41C6'4E6Du + 0x3039u;

        return static_cast<std::int32_t>((m_state >> 16) & 0x7FFF);
    }

    // Returns what all the numbers to come depend on.
    [[nodiscard]] std::uint32_t state() const noexcept { return m_state; }

private:
    std::uint32_t m_state = 1;  // The seed at first.
};

}  // namespace openrac::taunter
