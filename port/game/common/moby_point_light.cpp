// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The light MobyProc gives a moby from the moving and the fixed point lights (moby_point_light.h).

#include "game/common/moby_point_light.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>

namespace openrac::host {
namespace {

// The point lights' sum for one moby (moby_point_light): their colours, their weighted directions,
// the direction of the last light counted, and how many reach the moby.
struct PointLightSum {
    std::array<float, 3> colour{};     // The lights' colours, each times its weight.
    std::array<float, 3> direction{};  // The unit directions, each times its weight.
    std::array<float, 3> single{};     // The last light's unit direction.
    int count = 0;                     // The lights that reach the moby.
};

// Adds one point light, {colour, falloff, position, reach}, to `sum` when it reaches a moby whose
// sphere centre is `centre`, as moby_point_light describes, weighting its direction by `rules`.
void add_point_light(
    PointLightSum& sum,
    const std::array<float, 8>& light,
    const std::array<float, 4>& centre,
    scene::PointLightRules rules
) {
    const float reach = light[7] * 1024.0f;
    std::array<float, 3> away{};
    float squared = 0.0f;

    // The vector from the light to the moby, in the moby's units (x 1024).
    for (int c = 0; c < 3; ++c) {
        away[c] = centre[c] - light[4 + c] * 1024.0f;
        squared += away[c] * away[c];
    }

    // A light out of reach, or at the moby's centre, gives nothing.
    if (!(squared - reach * reach <= 0.0f) || squared <= 0.0f) {
        return;
    }

    const float distance = std::sqrt(squared);
    const float weight = 1.0f - distance * (1.0f / 1024.0f / light[7]);

    // Going Commando weights a direction by its colour's (r + g + b) x 0.332, Ratchet & Clank
    // by the light's 1 - distance / reach (boot 0x2122A8, vmaddaw by the weight in w).
    const float pull =
        rules == scene::PointLightRules::ByLuminance
            ? (light[0] * weight + light[1] * weight + light[2] * weight) * 0.33203125f
            : weight;

    // The colour and the pull toward each light, over the three components.
    for (int c = 0; c < 3; ++c) {
        sum.colour[c] += light[c] * weight;
        sum.single[c] = away[c] / distance;
        sum.direction[c] += sum.single[c] * pull;
    }

    ++sum.count;
}

// Adds the eight point lights at `points` (0x20 bytes each) that reach the moby at `centre`.
void add_moving_lights(
    PointLightSum& sum,
    const std::uint8_t* points,
    const std::array<float, 4>& centre,
    scene::PointLightRules rules
) {
    // Each of the eight point lights, 0x20 bytes each.
    for (std::uint32_t i = 0; i < 8; ++i) {
        std::array<float, 8> light{};

        std::memcpy(light.data(), points + static_cast<std::size_t>(i) * 0x20, sizeof(light));
        std::uint64_t xy = 0;

        std::memcpy(&xy, points + static_cast<std::size_t>(i) * 0x20 + 0x10, sizeof(xy));

        // A light whose x and y are both 0 is left out.
        if (xy != 0) {
            add_point_light(sum, light, centre, rules);
        }
    }
}

// Adds the level's fixed point lights (GameProfile::fixed_point_lights) at `table` that reach the
// moby at `centre`, as Going Commando's MobyProc does after the moving ones (0x2A64B8): a mask of
// lights for each 16 units of x, one for each 16 of y (0x10 bytes each, 64 of each), then the
// lights, eight u16 each: position and reach x 64, colour x 4096. The lights in both of the moby's
// masks are tried; only the masks' first word, 32 lights, since the shift to the next word goes the
// wrong way there (qfsrv, 0x2A661C).
void add_fixed_lights(
    PointLightSum& sum,
    std::span<const std::uint8_t> ram,
    std::uint32_t table,
    const std::array<float, 4>& centre,
    scene::PointLightRules rules
) {
    constexpr std::uint32_t kCells = 64;
    constexpr std::uint32_t kLights = 2 * kCells * 0x10;

    // The masks and 32 lights must be in memory.
    if (static_cast<std::size_t>(table) + kLights + 32 * 0x10 > ram.size()) {
        return;
    }

    const float x = centre[0] / (1024.0f * 16.0f);
    const float y = centre[1] / (1024.0f * 16.0f);

    // Outside the grid there are no masks.
    if (!(x >= 0.0f && x < static_cast<float>(kCells) && y >= 0.0f
          && y < static_cast<float>(kCells))) {
        return;
    }

    std::uint32_t in_x = 0;
    std::uint32_t in_y = 0;

    std::memcpy(&in_x, ram.data() + table + static_cast<std::uint32_t>(x) * 0x10, sizeof(in_x));
    std::memcpy(
        &in_y, ram.data() + table + (kCells + static_cast<std::uint32_t>(y)) * 0x10, sizeof(in_y)
    );

    // Each light in both masks.
    for (std::uint32_t mask = in_x & in_y; mask != 0; mask &= mask - 1) {
        const auto index = static_cast<std::uint32_t>(std::countr_zero(mask));
        std::array<std::uint16_t, 8> packed{};
        std::array<float, 8> light{};

        std::memcpy(packed.data(), ram.data() + table + kLights + index * 0x10, sizeof(packed));

        // The position and the reach come first, the colour and its spare word after.
        for (int c = 0; c < 4; ++c) {
            light[c] = static_cast<float>(packed[4 + c]) / 4096.0f;
            light[4 + c] = static_cast<float>(packed[c]) / 64.0f;
        }

        add_point_light(sum, light, centre, rules);
    }
}

}  // namespace

std::optional<std::array<float, 8>> moby_point_light(
    std::span<const std::uint8_t> ram,
    std::uint32_t bank,
    std::uint32_t fixed,
    std::uint32_t moby,
    scene::PointLightRules rules
) {
    constexpr std::uint32_t kPoints = 16 * 0x40;

    // The eight point lights after the 16 sets, and the moby's sphere, must be in memory.
    if (bank == 0 || bank + kPoints + 8 * 0x20 > ram.size() || moby + 0x100 > ram.size()) {
        return std::nullopt;
    }

    std::array<float, 4> centre{};

    std::memcpy(centre.data(), ram.data() + moby, sizeof(centre));
    PointLightSum sum;

    add_moving_lights(sum, ram.data() + bank + kPoints, centre, rules);

    // The moby takes the level's fixed lights too.
    if (fixed != 0 && (ram[moby + 0x7E] & 1) != 0) {
        add_fixed_lights(sum, ram, fixed, centre, rules);
    }

    const std::array<float, 3>& colour = sum.colour;
    std::array<float, 3> direction = sum.direction;
    const std::array<float, 3>& single = sum.single;
    const int count = sum.count;

    // No light reaches the moby.
    if (count == 0) {
        return std::nullopt;
    }

    // One light alone gives its own direction, unweighted.
    if (count == 1) {
        direction = single;
    }

    std::array<float, 8> out{};

    // The colour is never negative.
    for (int c = 0; c < 3; ++c) {
        out[c] = std::max(colour[c], 0.0f);
    }

    const float length = std::sqrt(
        direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2]
    );

    // Lights that cancel out leave no direction to light from.
    if (!(length > 0.0f) || !std::isfinite(length)) {
        return std::nullopt;
    }

    // The direction made unit, after the colour.
    for (int c = 0; c < 3; ++c) {
        out[4 + c] = direction[c] / length;
    }

    return out;
}

}  // namespace openrac::host
