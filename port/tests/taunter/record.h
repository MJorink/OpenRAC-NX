// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// A long made-up run in a few numbers, for a test to hold on to: everything the game was told, to the last bit, and
// how loud each part of the mix was, to a thousandth, for compilers and processors round a float in their own ways.
//
// The numbers were taken right after the last comparison with the engine of before Taunter, which had given the game the
// same answers in the same runs (docs/taunter/PROGRESS.md, "The last comparison"). One that no longer holds prints what
// it is now.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <span>
#include <vector>

namespace openrac::test {

// The run so far. A value type; one thread's.
class Record {
public:
    // Adds an answer to the game.
    void said(std::int64_t answer) {
        // FNV-1a, byte by byte.
        for (int n = 0; n < 8; ++n) {
            m_said =
                (m_said ^ (static_cast<std::uint64_t>(answer) >> (n * 8) & 0xFF)) * 0x100'0000'01B3;
        }
    }

    // Adds the next frames of the mix to the part under way.
    void heard(std::span<const float> mix) {
        for (const float sample : mix) {
            m_power += double{sample} * sample;
        }

        m_samples += mix.size();
    }

    // Ends a part of the run.
    void part() {
        m_loud.push_back(m_samples > 0 ? std::sqrt(m_power / static_cast<double>(m_samples)) : 0.0);
        m_power = 0.0;
        m_samples = 0;
    }

    // Returns whether the answers are `said`, and the parts as loud as `loud` has it. Says what they are when not.
    [[nodiscard]] bool is(std::uint64_t said, std::initializer_list<double> loud) const {
        const bool same =
            m_said == said && std::ranges::equal(m_loud, loud, [](double now, double then) {
                return std::abs(now - then) <= 1e-3 * then + 1e-9;
            });

        // For whoever changes it on purpose.
        if (!same) {
            std::fprintf(
                stderr, "the run is now: 0x%016llX, {", static_cast<unsigned long long>(m_said)
            );

            for (const double part : m_loud) {
                std::fprintf(stderr, "%.6f, ", part);
            }

            std::fprintf(stderr, "}\n");
        }

        return same;
    }

private:
    std::uint64_t m_said = 0xCBF2'9CE4'8422'2325;  // Of the answers.
    std::vector<double> m_loud;                    // Each part's root of the mean square.
    double m_power = 0.0;                          // Of the part under way.
    std::size_t m_samples = 0;                     // And how long it is.
};

}  // namespace openrac::test
