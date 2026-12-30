// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The third light of a moby (game/common/moby_point_light.h): one from a moving light, one from the
// level's fixed lights, both together, and the mobys and lights MobyProc leaves out. The expected
// values are worked out from the lights by hand.

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

#include "game/common/moby_point_light.h"
#include "tests/check.h"

namespace {
using namespace openrac;

constexpr std::uint32_t kMoby = 0x100;
constexpr std::uint32_t kBank = 0x1000;
constexpr std::uint32_t kFixed = 0x2000;
constexpr std::uint32_t kFixedLights = kFixed + 0x800;
constexpr auto kRules = scene::PointLightRules::ByLuminance;

// Memory with a moby at (100, 200, 50) that takes the fixed lights, and no light.
std::vector<std::uint8_t> memory() {
    std::vector<std::uint8_t> ram(0x4000);
    const std::array<float, 4> sphere{100.0f * 1024.0f, 200.0f * 1024.0f, 50.0f * 1024.0f, 1024.0f};

    std::memcpy(ram.data() + kMoby, sphere.data(), sizeof(sphere));
    ram[kMoby + 0x7E] = 1;

    return ram;
}

// Writes the fixed light `index`: its place and reach in units, its colour, and its bit in the
// masks of the moby's cell.
void put_fixed(
    std::vector<std::uint8_t>& ram,
    std::uint32_t index,
    std::array<float, 4> place,
    std::array<float, 3> colour
) {
    std::array<std::uint16_t, 8> packed{};

    for (int c = 0; c < 4; ++c) {
        packed[c] = static_cast<std::uint16_t>(place[c] * 64.0f);
    }

    for (int c = 0; c < 3; ++c) {
        packed[4 + c] = static_cast<std::uint16_t>(colour[c] * 4096.0f);
    }

    std::memcpy(ram.data() + kFixedLights + index * 0x10, packed.data(), sizeof(packed));

    // The masks: x 96 to 112 and y 192 to 208.
    ram[kFixed + 6 * 0x10 + index / 8] |= static_cast<std::uint8_t>(1U << index % 8);
    ram[kFixed + 0x400 + 12 * 0x10 + index / 8] |= static_cast<std::uint8_t>(1U << index % 8);
}

// Whether `light` has the colour and the direction.
bool is_light(
    const std::optional<std::array<float, 8>>& light,
    std::array<float, 3> colour,
    std::array<float, 3> direction
) {
    if (!light) {
        return false;
    }

    for (int c = 0; c < 3; ++c) {
        if (std::abs((*light)[c] - colour[c]) > 1e-4f
            || std::abs((*light)[4 + c] - direction[c]) > 1e-4f) {
            return false;
        }
    }

    return true;
}

// A fixed light 10 units away that reaches 40 gives 3/4 of its colour, from it to the moby.
void test_fixed_light() {
    std::vector<std::uint8_t> ram = memory();

    CHECK(!host::moby_point_light(ram, kBank, kFixed, kMoby, kRules));

    put_fixed(ram, 3, {90.0f, 200.0f, 50.0f, 40.0f}, {0.0f, 1.0f, 0.5f});
    CHECK(is_light(
        host::moby_point_light(ram, kBank, kFixed, kMoby, kRules),
        {0.0f, 0.75f, 0.375f},
        {1.0f, 0.0f, 0.0f}
    ));

    // A level with none, and a moby that takes none.
    CHECK(!host::moby_point_light(ram, kBank, 0, kMoby, kRules));
    ram[kMoby + 0x7E] = 2;
    CHECK(!host::moby_point_light(ram, kBank, kFixed, kMoby, kRules));
}

// A light in only one of the moby's masks, one out of reach and one past the 32nd are left out.
void test_lights_left_out() {
    std::vector<std::uint8_t> ram = memory();

    put_fixed(ram, 0, {90.0f, 200.0f, 50.0f, 40.0f}, {1.0f, 1.0f, 1.0f});
    ram[kFixed + 6 * 0x10] = 0;
    CHECK(!host::moby_point_light(ram, kBank, kFixed, kMoby, kRules));

    ram = memory();
    put_fixed(ram, 1, {90.0f, 200.0f, 50.0f, 9.0f}, {1.0f, 1.0f, 1.0f});
    CHECK(!host::moby_point_light(ram, kBank, kFixed, kMoby, kRules));

    ram = memory();
    put_fixed(ram, 32, {90.0f, 200.0f, 50.0f, 40.0f}, {1.0f, 1.0f, 1.0f});
    CHECK(!host::moby_point_light(ram, kBank, kFixed, kMoby, kRules));

    // A moby outside the grid.
    const float outside = -1024.0f;

    ram = memory();
    std::memcpy(ram.data() + kMoby, &outside, sizeof(outside));
    CHECK(!host::moby_point_light(ram, kBank, kFixed, kMoby, kRules));
}

// A moving light and a fixed one add their colours, and their directions by their brightness.
void test_moving_and_fixed() {
    std::vector<std::uint8_t> ram = memory();
    const std::array<float, 8> moving{0.5f, 0.0f, 0.0f, 0.0f, 100.0f, 190.0f, 50.0f, 20.0f};

    std::memcpy(ram.data() + kBank + 0x400, moving.data(), sizeof(moving));
    CHECK(is_light(
        host::moby_point_light(ram, kBank, kFixed, kMoby, kRules),
        {0.25f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}
    ));

    // Both have the brightness 0.25: halfway between the two directions.
    put_fixed(ram, 5, {90.0f, 200.0f, 50.0f, 20.0f}, {0.0f, 0.5f, 0.0f});
    CHECK(is_light(
        host::moby_point_light(ram, kBank, kFixed, kMoby, kRules),
        {0.25f, 0.25f, 0.0f},
        {std::sqrt(0.5f), std::sqrt(0.5f), 0.0f}
    ));
}

}  // namespace

int main() {
    test_fixed_light();
    test_lights_left_out();
    test_moving_and_fixed();

    return openrac::test::result();
}
