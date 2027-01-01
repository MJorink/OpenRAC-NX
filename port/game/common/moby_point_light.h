// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The light MobyProc gives a moby from the point lights, which Ratchet & Clank, Going Commando and Up
// Your Arsenal share but for the weights (scene::PointLightRules).

#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

#include "polaris/features/scene/point_light_rules.h"

namespace openrac::host {

// Returns the third light the moby program gives a moby from the point lights (Going Commando's
// MobyProc; Ratchet & Clank's at boot 0x211808 is the same but for the weights): the eight after
// the light bank's 16 sets, {colour, falloff, position, reach}, a light whose x and y are both 0
// left out (0x2A51C8). Each light within reach of the moby's sphere centre (+0x00, units of
// 1/1024) gives its colour times 1 - distance / reach, from it towards the moby (0x2A5810). One is
// the light as it is, its colour at least 0; several are summed, the directions weighted as
// `rules` says (add_point_light) and normalised (0x2A5960). A moby whose byte at +0x7E has bit 0
// takes the level's fixed lights at `fixed` as well (add_fixed_lights; 0 for none). Returns the
// colour (w 0) and world direction (w 0), or nothing when no light reaches the moby.
std::optional<std::array<float, 8>> moby_point_light(
    std::span<const std::uint8_t> ram,
    std::uint32_t bank,
    std::uint32_t fixed,
    std::uint32_t moby,
    scene::PointLightRules rules
);

}  // namespace openrac::host
