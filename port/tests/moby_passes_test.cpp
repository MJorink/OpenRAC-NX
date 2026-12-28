// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Tests scene::kMobyPassSteps (scene/moby_passes.h): the mobys' colour passes write depth as the
// GS's TEST 0x5360b does, so a near glow face hides the far ones (the parked ship's thrusters).

#include <cstddef>
#include <utility>
#include <cstdint>
#include <limits>
#include <vector>

#include "renderer/world/gs_pass.h"
#include "scene/moby_passes.h"
#include "tests/check.h"

namespace {

using namespace openrac::scene;

// The solid faces write depth; the glow faces and the blended mobys at or above their reference
// write it before the rest of them and every other blended pass, which write none.
void test_glow_writes_depth_before_the_blended_passes() {
    int glow_draws = 0;
    int effect_draws = 0;
    bool depth_written_after_blended = false;
    bool blended_seen = false;
    for (const MobyPassStep& step : kMobyPassSteps) {
        if (step.pass == kMobyGlow) {
            ++glow_draws;
            CHECK(step.depth_write == (step.glow_split == 1));
        } else if (step.pass == kMobyEffects) {
            ++effect_draws;
            CHECK(step.glow_split != 0);
            CHECK(step.depth_write == (step.glow_split == 1));
        } else if (step.pass == kMobySolid) {
            CHECK(step.depth_write);
            CHECK(step.glow_split == 0);
        } else {
            CHECK(!step.depth_write);
        }
        blended_seen |= !step.depth_write;
        depth_written_after_blended |= blended_seen && step.depth_write;
    }
    CHECK(glow_draws == 2);
    CHECK(effect_draws == 2);
    CHECK(!depth_written_after_blended);
    CHECK(kMobyPassSteps[0].pass == kMobySolid);
    CHECK(kMobyPassSteps[1].pass == kMobyGlow && kMobyPassSteps[1].glow_split == 1);
}

// The split is the mobys' TEST_1 reference: alpha GEQUAL 0x60 writes Z, the rest colour only; a
// moby fading at its draw distance has 0x08.
void test_the_reference_is_the_moby_test() {
    constexpr auto test =
        openrac::renderer::world::Test1::decode(openrac::renderer::world::test1::kWorld);
    CHECK(test.is_z_write_split());
    CHECK(test.aref == 0x60);
    constexpr auto fading =
        openrac::renderer::world::Test1::decode(openrac::renderer::world::test1::kMobyFading);
    CHECK(fading.is_z_write_split());
    CHECK(fading.aref == 0x08);
}

void test_opaque_fragments_precede_blended_fragments() {
    CHECK(kMobyOpaqueSplitSteps[0].pass == kMobySolid);
    for (const auto [opaque, blended] : {std::pair{1, 3}, std::pair{2, 4}}) {
        const auto& early = kMobyOpaqueSplitSteps[opaque];
        const auto& late = kMobyOpaqueSplitSteps[blended];
        CHECK(early.pass == late.pass);
        CHECK(early.depth_write && late.depth_write);
        CHECK(early.glow_split == late.glow_split);
        CHECK(early.opacity_split == 1 && late.opacity_split == -1);
    }
}

}  // namespace

// A moby texture is known by either importer's name: the GLB export's and the Switch's disc import
// (scene/disc_import.cpp: group 1). Other tables' textures, the metal maps (5) and the sky (6) are
// not mobys'.
void test_moby_texture_paths() {
    CHECK(moby_texture_path("levels/Novalis/textures/moby_0412.png"));
    CHECK(moby_texture_path("native/1/0"));
    CHECK(moby_texture_path("native/1/123"));
    CHECK(moby_texture_path("native/1/-1"));
    CHECK(!moby_texture_path("native/0/12"));   // terrain
    CHECK(!moby_texture_path("native/2/1"));    // ties
    CHECK(!moby_texture_path("native/5/-2"));   // the chrome map
    CHECK(!moby_texture_path("native/11/3"));
    CHECK(!moby_texture_path("levels/Novalis/textures/tie_0048.png"));
    CHECK(!moby_texture_path("moby_0412.png"));
    CHECK(!moby_texture_path(""));
}

// A blended moby is drawn only where a texel can pass the step's test and show.
void test_blended_moby_draws() {
    constexpr float kWorld = 96.0f / 128.0f, kFading = 8.0f / 128.0f;
    const MobyPassStep opaque{kMobyEffects, 1, true, 1}, above{kMobyEffects, 1, true, -1};
    const MobyPassStep rest{kMobyEffects, 2, false};
    for (const int blend : {1, 2, 3}) {
        for (const MobyPassStep& step : {opaque, above, rest}) {
            CHECK(moby_blend_draws(1.0f, blend, step, kWorld));
            CHECK(!moby_blend_draws(0.0f, blend, step, kWorld));
            CHECK(moby_blend_draws(std::numeric_limits<float>::quiet_NaN(), blend, step, kWorld));
            CHECK(moby_blend_draws(std::numeric_limits<float>::infinity(), blend, step, kWorld));
        }
    }
    CHECK(!moby_blend_draws(0.9f, 1, opaque, kWorld) && moby_blend_draws(0.9f, 1, above, kWorld));
    CHECK(!moby_blend_draws(0.5f, 1, above, kWorld) && moby_blend_draws(0.5f, 1, rest, kWorld));
    CHECK(moby_blend_draws(0.75f, 1, above, kWorld));  // at the reference: kept
    CHECK(moby_blend_draws(0.5f, 3, above, kFading) && !moby_blend_draws(0.05f, 3, above, kFading));
    CHECK(moby_blend_draws(0.5f, 2, above, kWorld));  // an added moby has no half above a reference
}

// An 8 x 8 texture with one texel of part alpha, at (5, 2).
void test_triangles_reading_full_alpha() {
    std::vector<std::uint8_t> pixels(8 * 8 * 4, 255);
    pixels[(2 * 8 + 5) * 4 + 3] = 254;
    const auto full = [&](float s0, float t0, float s1, float t1, bool clamp = false) {
        return triangle_reads_full_alpha(
            pixels, 8, 8, clamp, clamp,
            {{{s0 / 8.0f, t0 / 8.0f}, {s1 / 8.0f, t0 / 8.0f}, {s0 / 8.0f, t1 / 8.0f}}}
        );
    };
    CHECK(!full(5.4f, 2.4f, 5.6f, 2.6f));                              // on it
    CHECK(!full(4.6f, 2.5f, 4.7f, 2.6f) && !full(6.3f, 2.5f, 6.4f, 2.6f));  // blended in from beside it
    CHECK(full(0.5f, 4.6f, 7.5f, 6.4f) && full(1.0f, 0.0f, 3.4f, 8.0f, true));  // clear of it
    CHECK(!full(0.0f, 0.0f, 8.0f, 8.0f) && !full(-3.0f, 2.5f, -2.8f, 2.6f));  // all of it; it, repeated
    CHECK(!full(-3.0f + 8000.0f, 2.5f, -2.8f + 8000.0f, 2.6f));
    CHECK(full(-3.0f, 2.5f, -2.8f, 2.6f, true));                       // clamped: the first column
    CHECK(!full(std::numeric_limits<float>::quiet_NaN(), 5.0f, 1.0f, 6.0f));
    CHECK(!triangle_reads_full_alpha({}, 8, 8, false, false, {}));
}

int main() {
    test_triangles_reading_full_alpha();
    test_blended_moby_draws();
    CHECK(!moby_instance_may_glow(1.0f,0.0f));
    CHECK(!moby_instance_may_glow(0.0f,123.0f));
    CHECK(!moby_instance_may_glow(0.5f,123.0f));
    CHECK(!moby_instance_may_glow(1.0f,0.5f));
    CHECK(moby_instance_may_glow(1.0f,1.0f));
    CHECK(moby_instance_may_glow(-1.0f,1.0f));
    CHECK(moby_instance_may_glow(2.0f,1.0f));
    CHECK(moby_instance_may_glow(std::numeric_limits<float>::quiet_NaN(),0.0f));
    test_glow_writes_depth_before_the_blended_passes();
    test_the_reference_is_the_moby_test();
    test_opaque_fragments_precede_blended_fragments();
    test_moby_texture_paths();
    return openrac::test::result();
}
