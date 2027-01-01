// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Tests which particles write their depth and how they are sorted then (game/common/frontend/
// particle_depth.h). The expected values are PartProc's and the chip's own sums: the depth in
// 1/4096 units >> 10, the modulated alpha (Av * At) >> 7, and TEST_1 0x5380B.

#include <array>
#include <cstdint>

#include "game/common/frontend/particle_depth.h"
#include "tests/check.h"

namespace {

namespace particle_depth = openrac::frontend::particle_depth;
namespace renderer = openrac::renderer;

// A step is a quarter of a unit.
void test_a_step_is_a_quarter_unit() {
    CHECK(particle_depth::step(8 * 4096) == 32);
    CHECK(particle_depth::step(8 * 4096 + 1023) == 32);
    CHECK(particle_depth::step(8 * 4096 + 1024) == 33);
}

// A pixel writes its depth from a modulated alpha of 0x80.
void test_an_opaque_pixel_writes() {
    CHECK(particle_depth::writes(0x80, 0x80));
    CHECK(particle_depth::writes(0xFF, 0x41));
    CHECK(!particle_depth::writes(0xFF, 0x40));
    CHECK(!particle_depth::writes(0x7F, 0x80));
}

// Only the colours the texels use count, and a texel past the palette has none.
void test_the_highest_alpha_is_of_the_colours_used() {
    const std::array<std::uint32_t, 3> palette{0x10FFFFFFu, 0x60000000u, 0x80FFFFFFu};
    const std::array<std::uint8_t, 4> texels{0, 1, 1, 200};

    CHECK(particle_depth::highest_alpha(texels, palette) == 0x60);
}

// The test is the console's: at least 0x80 writes all, anything else colour only.
void test_the_test_is_the_consoles() {
    renderer::EffectState state;

    particle_depth::set_test(state);
    CHECK(state.depth_write);
    CHECK(
        (state.alpha_test
         == renderer::AlphaTest{renderer::Compare::GreaterEqual, 0x80, renderer::FailWrites::Rgb})
    );
}

}  // namespace

// Runs the tests in order.
int main() {
    test_a_step_is_a_quarter_unit();
    test_an_opaque_pixel_writes();
    test_the_highest_alpha_is_of_the_colours_used();
    test_the_test_is_the_consoles();

    return openrac::test::result();
}
