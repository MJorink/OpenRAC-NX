// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The duckers (duckers.h), read in the library of each game's disc: in rac3's module its functions at 0x1BAD8, the step, and
// 0x1BD48, the setting; in rac2's at 0x19080 and 0x192F8. First read by Keros (OpenRAC #1527).

#include "taunter/sequencer/duckers.h"

#include <algorithm>
#include <cstdint>

namespace openrac::taunter {
namespace {

// The groups a ducker can turn down: the library's last one is none of them.
constexpr std::size_t kDuckedGroups = 15;

}  // namespace

std::int32_t Duckers::share(std::int32_t way, std::int32_t time) noexcept {
    // The library makes 30 steps of a time of 1, though it takes 60 a second: what is called half a second is a quarter.
    const std::int64_t steps = std::max<std::int64_t>((std::int64_t{time} * 30) >> 16, 1);
    const auto step = static_cast<std::int32_t>(way / steps);

    return step == 0 ? 1 : step;
}

void Duckers::set(std::size_t index, const DuckerSetting& setting) noexcept {
    Ducker& ducker = m_duckers[index];

    // None any more; the rest of it stays, and nobody looks at it.
    if (setting.source < 0) {
        ducker.source = -1;
        return;
    }

    ducker = {
        .source = setting.source,
        .targets = setting.targets,
        .level = setting.level,
        .down = share(kFull - setting.level, setting.down),
        .up = share(kFull - setting.level, setting.up),
        .now = kFull,
    };
}

std::uint32_t Duckers::step(std::uint32_t sounding) noexcept {
    std::array<std::int32_t, kVolumeGroups> levels{};

    levels.fill(kFull);

    for (Ducker& ducker : m_duckers) {
        // There is none.
        if (ducker.source < 0) {
            continue;
        }

        // On its way down, or back.
        if ((sounding >> (ducker.source & 31) & 1) != 0) {
            ducker.now = std::max(ducker.now - ducker.down, ducker.level);
        } else {
            ducker.now = std::min(ducker.now + ducker.up, kFull);
        }

        // The lowest counts.
        for (std::size_t group = 0; group < kDuckedGroups; ++group) {
            if ((ducker.targets >> group & 1) != 0) {
                levels[group] = std::min(levels[group], ducker.now);
            }
        }
    }

    std::uint32_t changed = 0;

    for (std::size_t group = 0; group < kVolumeGroups; ++group) {
        if (levels[group] != m_levels[group]) {
            const float level = static_cast<float>(levels[group]) / static_cast<float>(kFull);

            m_levels[group] = levels[group];
            m_gains[group] = level * level;
            changed |= 1u << group;
        }
    }

    return changed;
}

bool Duckers::resting() const noexcept {
    return std::ranges::all_of(m_duckers, [](const Ducker& ducker) { return ducker.source < 0; })
           && std::ranges::all_of(m_levels, [](std::int32_t level) { return level == kFull; });
}

void Duckers::reset() noexcept {
    m_duckers = {};
    m_levels.fill(kFull);
    m_gains.fill(1.0f);
}

}  // namespace openrac::taunter
