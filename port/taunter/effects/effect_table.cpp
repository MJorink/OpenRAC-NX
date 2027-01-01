// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The effects, a row each. They act in this order, and the menu has them in it. The number of a row is nowhere kept:
// settings go by the name, mods by mod_number.

#include <algorithm>
#include <array>
#include <string>

#include "taunter/effects/distant.h"
#include "taunter/effects/ducking.h"
#include "taunter/effects/effect.h"
#include "taunter/effects/occlusion.h"
#include "taunter/effects/room.h"
#include "taunter/effects/stun.h"
#include "taunter/effects/team_radio.h"
#include "taunter/effects/underwater.h"

namespace openrac::taunter {
namespace {

// The rows.
constexpr std::array kRows{
    kOcclusion,
    kTeamRadio,
    kDistant,
    kRoom,
    kUnderwater,
    kDucking,
    kStun,
};

static_assert(kRows.size() <= 32);  // An EffectSet has no more.

// Returns the rows whose `flag` is set.
EffectSet those_with(bool EffectInfo::* flag) noexcept {
    EffectSet set = 0;

    for (std::size_t n = 0; n < kRows.size(); ++n) {
        set |= EffectSet{effect_info(n).*flag} << n;
    }

    return set;
}

}  // namespace

std::span<const EffectRow> effect_rows() noexcept {
    return kRows;
}

std::size_t effect_count() noexcept {
    return kRows.size();
}

const EffectInfo& effect_info(std::size_t effect) noexcept {
    return effect_rows()[effect].info;
}

EffectSet usual_effects() noexcept {
    return those_with(&EffectInfo::on_in_campaign);
}

EffectSet fair_effects() noexcept {
    return those_with(&EffectInfo::affects_fairness);
}

EffectSet effects_named(std::string_view names) noexcept {
    EffectSet set = 0;

    // Name by name, with or without spaces between them.
    while (!names.empty()) {
        const std::size_t end = std::min(names.find_first_of(", "), names.size());
        const auto row =
            std::ranges::find(effect_rows(), names.substr(0, end), [](const EffectRow& one) {
                return one.info.name;
            });

        // One that there is.
        if (row != effect_rows().end()) {
            set |= EffectSet{1} << (row - effect_rows().begin());
        }

        names.remove_prefix(std::min(end + 1, names.size()));
    }

    return set;
}

std::string names_of(EffectSet effects) {
    std::string names;

    for (std::size_t n = 0; n < effect_count(); ++n) {
        if ((effects >> n & 1) != 0) {
            names.append(names.empty() ? "" : ",").append(effect_info(n).name);
        }
    }

    return names;
}

}  // namespace openrac::taunter
