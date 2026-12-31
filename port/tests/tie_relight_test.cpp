// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Going Commando's tie relighting (scene/tie_relight.h): the directional pass, the remap kinds,
// the point lights' pass and its first slot, which the game turns by vf17 to vf19 (zero with both
// back factors 0) instead of the unit columns.

#include <cmath>
#include <cstdio>
#include <random>

#include "scene/tie_relight.h"
#include "tests/check.h"

using namespace openrac::scene;

namespace {

// A class of two slots facing +z (normal code: elevation 64 = a quarter turn), at the origin and at
// (0, 0, 1024) (one unit at scale 1), each a vertex of its own, then their average.
TieRelightClass two_slots() {
    TieRelightClass c;
    c.normals = {0x4000, 0x4000};
    c.positions = {0, 0, 0, 0, 0, 1024};
    c.scale = 1.0f;
    c.vertices = {1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 2, 0, 1, 0, 0};
    return c;
}

constexpr std::uint32_t kGrey = 0x80404040u;  // 0.5 a channel, alpha 0x80

openrac::renderer::Mat4 identity() {
    return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
}

void directional() {
    // A white light A along -z (shining down on the +z normals), B dark: + 128 a channel.
    const float set[16] = {1, 1, 1, 0, 0, 0, -1, 0, 0, 0, 0, 0, 0, 0, 1, 0};
    std::vector<std::uint32_t> out;
    const std::uint32_t slots[2] = {kGrey, kGrey};
    relight_tie(two_slots(), slots, identity(), std::span<const float, 16>(set, 16), out);
    CHECK(out.size() == 3);
    CHECK(out[0] == 0x80C0C0C0u);
    CHECK(out[1] == 0x80C0C0C0u);
    CHECK(out[2] == 0x80C0C0C0u);
}

void point_light() {
    // No directional light; a red light 1 unit above slot 1 with reach 4, the sphere reaching it.
    const float set[16] = {};
    const std::uint32_t slots[2] = {kGrey, kGrey};
    TiePointLight p;
    p.colour = {1, 0, 0};
    p.position = {0, 0, 2};
    p.reach = 4;
    std::vector<std::uint32_t> out;
    relight_tie(
        two_slots(),
        slots,
        identity(),
        std::span<const float, 16>(set, 16),
        out,
        std::span<const TiePointLight>(&p, 1),
        {0, 0, 0.5f, 1}
    );
    // Slot 1: d = 1, fall 0.75, N . L 1: 128 x 0.75 x 1.75 = 168 added.
    CHECK((out[1] & 0xFF) == 0x40 + 168);
    CHECK(((out[1] >> 8) & 0xFF) == 0x40);
    // Slot 0 (its normal taken as 0): d = 2, fall 0.5: 128 x 0.5 x 0.5 = 32 added.
    CHECK((out[0] & 0xFF) == 0x40 + 32);
    // The average of the two, and a brighter light clamps at 255.
    CHECK((out[2] & 0xFF) == (0x60 + 0xE8) / 2);
    p.colour = {4, 0, 0};
    std::vector<std::uint32_t> bright;
    relight_tie(
        two_slots(),
        slots,
        identity(),
        std::span<const float, 16>(set, 16),
        bright,
        std::span<const TiePointLight>(&p, 1),
        {0, 0, 0.5f, 1}
    );
    CHECK((bright[1] & 0xFF) == 0xFF);
    p.colour = {1, 0, 0};
    // Out of the sphere's reach: nothing added.
    std::vector<std::uint32_t> far;
    relight_tie(
        two_slots(),
        slots,
        identity(),
        std::span<const float, 16>(set, 16),
        far,
        std::span<const TiePointLight>(&p, 1),
        {0, 0, 50, 1}
    );
    CHECK(far[1] == kGrey);
}

// Random classes, matrices, sets and lights: the four lanes against the reference, bit for bit.
void lanes() {
    std::mt19937 rng(12);
    const auto u = [&](int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); };
    const auto f = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng); };
    int differ = 0, lit = 0;
    for (int n = 0; n < 20000; ++n) {
        TieRelightClass c;
        const int slots = n % 50 == 0 ? 512 : u(1, 90);
        for (int i = 0; i < slots; ++i) {
            // Half of them along the axes, where the table's 6e-17 stands for 0.
            c.normals.push_back(static_cast<std::uint16_t>(
                u(0, 1) ? u(0, 65535) : u(0, 3) * 64 | (u(0, 3) * 64) << 8
            ));
            for (int k = 0; k < 3; ++k) {
                c.positions.push_back(static_cast<std::int16_t>(u(0, 3) ? u(-32768, 32767) : 0));
            }
        }
        if (u(0, 3) == 0) {
            c.positions.resize(c.positions.size() / 2);
        }
        if (u(0, 1)) {
            c.flat = static_cast<std::uint32_t>(rng());
        }
        c.scale = f(0.1f, 4.0f);
        for (int v = u(1, 150); v > 0; --v) {
            c.vertices.push_back(static_cast<std::uint16_t>(u(0, 6)));
            for (int k = 0; k < 4; ++k) {
                c.vertices.push_back(static_cast<std::uint16_t>(u(0, 9) ? u(0, slots - 1) : 511));
            }
        }
        std::vector<std::uint32_t> before;
        for (int i = 0; i < slots; ++i) {
            before.push_back(static_cast<std::uint32_t>(rng()));
        }
        openrac::renderer::Mat4 m = identity();
        if (u(0, 3)) {
            const float a = u(0, 1) ? f(-4, 4) : static_cast<float>(u(-2, 2)) * 1.57079633f;
            const float s = f(0.2f, 3.0f);
            m = {s * std::cos(a), s * std::sin(a), 0, 0, -s * std::sin(a), s * std::cos(a), 0, 0,
                 0, 0, s, 0, f(-500, 500), f(-500, 500), f(-100, 100), 1};
        }
        float set[16];
        for (int i = 0; i < 16; ++i) {
            set[i] = u(0, 3) ? f(i % 8 < 3 ? -0.1f : -1.0f, 1.0f) : 0.0f;
        }
        TiePointLight points[4];
        const std::array<float, 4> sphere{m[12], m[13], m[14], f(1, 60)};
        const int lights = u(0, 4);
        for (TiePointLight& p : points) {
            for (int k = 0; k < 3; ++k) {
                p.colour[k] = f(u(0, 9) ? 0.0f : -1.0f, 2.0f);
                p.position[k] = u(0, 5) ? sphere[k] + f(-40, 40) : sphere[k];
            }
            p.reach = f(0.5f, 60);
        }
        std::vector<std::uint32_t> want, got;
        const std::span<const TiePointLight> given(points, static_cast<std::size_t>(lights));
        relight_tie_reference(c, before, m, std::span<const float, 16>(set), want, given, sphere);
        relight_tie(c, before, m, std::span<const float, 16>(set), got, given, sphere);
        differ += want == got ? 0 : 1;
        // Kept from a time with other lights, then with these, then somewhere else and back.
        TieRelightKept kept;
        openrac::renderer::Mat4 away = m;
        away[12] += 3.0f;
        for (const auto& [where, count] : {std::pair{&m, 1}, {&m, lights}, {&away, 2}, {&m, lights}, {&m, lights}}) {
            const std::span<const TiePointLight> some(points, static_cast<std::size_t>(count));
            std::vector<std::uint32_t> now;
            relight_tie_reference(c, before, *where, std::span<const float, 16>(set), want, some, sphere);
            relight_tie(c, before, *where, std::span<const float, 16>(set), now, some, sphere, &kept);
            differ += want == now ? 0 : 1;
        }
        relight_tie(c, before, m, std::span<const float, 16>(set), got);
        lit += want == got ? 0 : 1;
    }
    std::printf("lanes: 20000 ties, %d with a point light's colours, %d differ\n", lit, differ);
    CHECK(differ == 0 && lit > 5000);
}

}  // namespace

int main() {
    lanes();
    directional();
    point_light();
    return openrac::test::result();
}
