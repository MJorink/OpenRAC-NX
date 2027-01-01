// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Weather capture against blend_effect_quad for synthetic streaks. The C test rac4_snow checks
// which corners survive a drift wrap. These tests start at the handoff of the two fields.

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>

#include "game/common/frontend/effect_attachment.h"
#include "game/common/frontend/photo_hide.h"
#include "game/common/frontend/split_motion.h"
#include "game/common/frontend/view_mobys.h"
#include "game/common/frontend/weather.h"
#include "openrac/game_host.h"
#include "polaris/core/renderer.h"
#include "tests/check.h"

namespace {

namespace frontend = openrac::frontend;
using openrac::renderer::EffectQuad;

// A colour shared by the field and a separate alpha byte per streak.
constexpr std::uint32_t kTint = 0x123456u;
constexpr std::uint8_t kAlpha = 80;

// Makes a unit square. A camera turn shears its upper edge by `turn`.
openrac_weather_flake streak(float x, float turn = 0.0f) {
    return {
        {{x, 0, 0, 1}, {x + 1, 0, 0, 1}, {x + turn, 1, 0, 1}, {x + turn + 1, 1, 0, 1}},
        nullptr,
        kAlpha
    };
}

// Captures a field with a new flake between a turning streak and a sharp change of direction.
EffectQuad field(std::uint32_t view) {
    const auto last = streak(0);
    // A quarter-unit step, a new flake far away and a turn wider than the quad.
    std::array flakes{streak(0.25f, 0.125f), streak(10), streak(0, -2)};

    flakes.front().previous = last.corner;
    flakes.back().previous = last.corner;
    flakes.back().alpha = kAlpha + 1;
    EffectQuad draw{};

    draw.view = view;
    draw.rgba[0] = kTint;
    frontend::capture_weather(draw, flakes);

    return draw;
}

// Checks the four corners and alpha bytes of each streak at one presentation time.
void check_frame(const EffectQuad& draw, float alpha) {
    const auto last = streak(0);
    const auto previous = std::bit_cast<frontend::QuadHistory::Corners>(last.corner);
    // Use the same quarter step, distant flake and two-unit turn as the capture.
    const std::array current{streak(0.25f, 0.125f), streak(10), streak(0, -2)};

    // Compare in draw order, including the new middle slot.
    for (std::size_t n = 0; n < current.size(); ++n) {
        const auto shown = frontend::weather_quad(draw, n, alpha);
        EffectQuad expected{};

        std::memcpy(expected.corner, current[n].corner, sizeof expected.corner);

        // The middle slot appeared this tick and has no previous corners.
        if (n != 1 && alpha < 1) {
            frontend::blend_effect_quad(expected, previous, alpha);
        }

        // Compare the exact bytes, including the sign of zero.
        using Bytes = std::array<std::byte, sizeof expected.corner>;
        CHECK(std::bit_cast<Bytes>(shown.corner) == std::bit_cast<Bytes>(expected.corner));
        // The last flake has one extra level in the high byte.
        const std::uint32_t opacity = n + 1 == current.size() ? kAlpha + 1 : kAlpha;

        // All four corners carry the current alpha.
        CHECK(std::ranges::count(shown.rgba, kTint | (opacity << 24)) == 4);
    }
}

// Compares every corner and colour to the ordinary shaped quad at and between ticks.
void test_corners_follow_shaped_quads() {
    EffectQuad draw = field(0);

    draw.weather_follows = true;
    CHECK(draw.weather->matched == draw.weather->flakes.size() - 1);
    CHECK(draw.weather->max_alpha == kAlpha + 1);

    // Endpoints and quarter steps exercise both interpolation and snapping.
    for (const float alpha : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
        check_frame(draw, alpha);
    }
}

// Checks that a missing view, a per-player cut and a full discontinuity keep the endpoint.
void test_only_adjacent_views_move() {
    // Both players drew last tick. Only the first player's camera follows.
    std::array draws{field(1), field(2)};
    const std::array last{draws.back(), draws.front()};
    frontend::SplitMotion views;

    views.eyes.front().emplace();
    frontend::follow_weather(draws, last, &views);
    CHECK(draws.front().weather_follows);
    CHECK(!draws.back().weather_follows);
    CHECK(frontend::weather_quad(draws.front(), 0, 0).corner[0][0] == 0);
    CHECK(frontend::weather_quad(draws.back(), 0, 0).corner[0][0] == streak(0.25f).corner[0][0]);

    frontend::follow_weather(draws, {last.data(), 1}, nullptr);
    CHECK(!draws.front().weather_follows);
    CHECK(draws.back().weather_follows);
    frontend::follow_weather(draws, {}, nullptr);
    CHECK(!draws.front().weather_follows && !draws.back().weather_follows);
}

// Keeps the weather between its neighbours while filtering the other player's field.
void test_draw_order() {
    EffectQuad first{};

    first.id = 1;
    EffectQuad last{};

    last.id = first.id + 1;
    // Each player has one field with three flakes.
    const std::array draws{first, field(2), field(1), last};
    const auto own = frontend::effects_of_view<EffectQuad>(draws, 0);

    CHECK(own.size() == draws.size() - 1);
    CHECK(own.front().id == first.id);
    CHECK(own[1].weather == draws[2].weather);
    CHECK(own.back().id == last.id);
    // The two ordinary neighbours contribute one quad each.
    CHECK(frontend::effect_count(own) == own[1].weather->flakes.size() + 2);
}

// Hiding one flake leaves its neighbours and the kept picture untouched.
void test_photo_hides_individual_flakes() {
    const auto original = field(0);
    auto edited = original;
    // The centre of the middle square lies ten units away from the first one.
    const frontend::HiddenMobys hidden{{1}, {{10.5f, 0.5f, 0, 1}}, {1}};

    frontend::hide_weather(hidden, edited, 1);
    CHECK(original.weather != edited.weather);
    const auto& hidden_flake = edited.weather->flakes[1];

    CHECK(hidden_flake.front().current == hidden_flake.back().current);
    CHECK(hidden_flake.back().current != original.weather->flakes[1].back().current);
    CHECK(
        edited.weather->flakes.front().back().current
        == original.weather->flakes.front().back().current
    );
}

// A finished capture's memory serves the next one, which must still be another capture: the
// renderer would take it for the field it has uploaded.
void test_a_reused_capture_is_a_new_one() {
    EffectQuad draw = field(0);
    const std::weak_ptr<const openrac::renderer::WeatherBatch> finished = draw.weather;
    const std::size_t count = draw.weather->flakes.size();
    const auto* memory = draw.weather->flakes.data();

    draw.weather.reset();
    draw = field(0);
    CHECK(finished.expired());
    CHECK(draw.weather->flakes.data() == memory);
    CHECK(draw.weather->flakes.size() == count);
    draw.weather_follows = true;
    check_frame(draw, 0.5f);  // Halfway between the two pictures.
}

}  // namespace

// Runs the capture, view and photo checks without game data or a graphics device.
int main() {
    // An exception from a view copy counts as a failed check.
    try {
        test_corners_follow_shaped_quads();
        test_a_reused_capture_is_a_new_one();
        test_only_adjacent_views_move();
        test_draw_order();
        test_photo_hides_individual_flakes();
    } catch (...) {
        CHECK(false);
    }

    return openrac::test::result();
}
