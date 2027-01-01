// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Matches the game's depth reads with the areas the frames measured (sky_reads.h).

#include "polaris/features/effects/sky_reads.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace openrac::renderer {
namespace {

// The games ask for one area a player and tick; more than this is not measured.
constexpr std::size_t kMostAsked = 32;
// How far the sun may have moved on the screen since it was measured, in parts of the screen.
constexpr float kReach = 0.25f;
// The ticks after which an answer is too old to use.
constexpr std::uint32_t kOldest = 60;

// Returns whether both are the same part of the screen.
bool same_place(const SkyArea& a, const SkyArea& b) {
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

// Returns how far apart the areas' corners are, along the longer side.
float distance(const SkyArea& a, const SkyArea& b) {
    return std::max(std::abs(a.x - b.x), std::abs(a.y - b.y));
}

}  // namespace

float SkyReads::ask(SkyArea area) {
    const std::scoped_lock lock(m_mutex);

    area.tick = m_tick;

    // An area asked for twice is measured once.
    if (m_asked.size() < kMostAsked
        && std::none_of(m_asked.begin(), m_asked.end(), [&](const SkyArea& asked) {
               return same_place(asked, area);
           })) {
        m_asked.push_back(area);
    }

    const Answer* best = nullptr;

    // The newest answer near it, and of one tick's the nearest.
    for (const Answer& answer : m_answers) {
        // Another player's sun, or one from before a cut.
        if (distance(answer.area, area) > kReach) {
            continue;
        }

        if (best == nullptr || answer.area.tick > best->area.tick
            || (answer.area.tick == best->area.tick
                && distance(answer.area, area) < distance(best->area, area))) {
            best = &answer;
        }
    }

    return best != nullptr ? best->share : 0.0f;
}

std::vector<SkyArea> SkyReads::take_asked() {
    const std::scoped_lock lock(m_mutex);
    std::vector<SkyArea> asked;

    asked.swap(m_asked);
    ++m_tick;
    std::erase_if(m_answers, [&](const Answer& answer) {
        return m_tick - answer.area.tick > kOldest;
    });

    return asked;
}

void SkyReads::answer(const SkyArea& area, float share) {
    const std::scoped_lock lock(m_mutex);

    // Several frames can be drawn of one tick: the last one's answer counts.
    for (Answer& known : m_answers) {
        if (known.area.tick == area.tick && same_place(known.area, area)) {
            known.share = share;
            return;
        }
    }

    m_answers.push_back({.area = area, .share = share});
}

}  // namespace openrac::renderer
