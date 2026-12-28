// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The order the mobys' colour passes draw in (LevelScene::draw_layer) and which of them write depth.
// The GS draws every moby face with TEST 0x5360b (renderer/world/gs_pass.h): a fragment whose alpha
// reaches 0x60 writes Z, the others colour only. The port draws the solid faces first, then the
// glow faces (MobyProc's glow list, mode bit 0x10) in two draws split at that reference, so that a
// near glow face hides the far ones behind it. The blended mobys are split the same way at their
// own reference (0x60, or 0x08 for one fading at its draw distance; an added one writes no
// depth). Every draw that writes depth comes first; then the rest of the glow, the translucent
// texels, the rest of the blended mobys and the metal packets, which write no depth. Drawn in one
// blended draw without depth, the parked ship's front thrusters' glow showed through its rear
// thrusters' light bars on Pokitaru.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace openrac::scene {

// mesh.vert can emit glow only in its live-lighting branch. Unknown values
// remain eligible so this optimization never culls uncertain shader inputs.
inline bool moby_instance_may_glow(float light_mode, float glow_word) {
    return !std::isfinite(light_mode) || !std::isfinite(glow_word)
           || (std::abs(light_mode)>0.5f && glow_word>0.5f);
}

// Whether a level image is a moby texture, whichever way the level was imported: the GLB export
// names them ".../textures/moby_NNNN.png", the Switch's import straight from the disc
// "native/1/N" (scene/disc_import.cpp: table 1 of decode_level_textures is the mobys', and a moby
// class's materials take their textures from group 1). LevelScene gives the cutout ones one level
// and bilinear filtering, as the GS samples them (the Gadgetron hologram's lettering); that test
// knew only the GLB name, so on the Switch every cutout moby texture kept its mipmap chain.
inline bool moby_texture_path(std::string_view path) {
    return path.find("/textures/moby_") != std::string_view::npos || path.starts_with("native/1/");
}

// The mobys' colour passes, by the number draw_layer and mesh.frag give them.
enum MobyPass : int {
    kMobySolid = 0,
    kMobyGlow = 1,
    kMobyTranslucent = 2,
    kMobyEffects = 3,
    kMobyMetal = 4
};

// One draw of the mobys' colour passes.
struct MobyPassStep {
    int pass = kMobySolid;  // the MobyPass drawn
    // mesh.frag's glow_split, for the glow and the blended mobys' passes: 1 the texels at or above
    // the reference, 2 the rest; 0 all.
    int glow_split = 0;
    bool depth_write = false;
    // 1 keeps only fully opaque fragments. -1 leaves those fragments to the opaque pass.
    int opacity_split = 0;
};

// The draws in order.
inline constexpr std::array<MobyPassStep, 7> kMobyPassSteps{{
    {kMobySolid, 0, true},
    {kMobyGlow, 1, true},
    {kMobyEffects, 1, true},
    {kMobyGlow, 2, false},
    {kMobyTranslucent, 0, false},
    {kMobyEffects, 2, false},
    {kMobyMetal, 0, false},
}};

inline constexpr std::array<MobyPassStep, 9> kMobyOpaqueSplitSteps{{
    {kMobySolid, 0, true},
    {kMobyGlow, 1, true, 1},
    {kMobyEffects, 1, true, 1},
    {kMobyGlow, 1, true, -1},
    {kMobyEffects, 1, true, -1},
    {kMobyGlow, 2, false},
    {kMobyTranslucent, 0, false},
    {kMobyEffects, 2, false},
    {kMobyMetal, 0, false},
}};

// Whether bilinear filtering of a one-level RGBA8 texture reads only texels of full alpha anywhere in the triangle
// with these texture coordinates: over its whole box, and a texel round it for the GPU's rounding.
inline bool triangle_reads_full_alpha(
    std::span<const std::uint8_t> pixels, int width, int height, bool clamp_s, bool clamp_t,
    const std::array<std::array<float, 2>, 3>& uv
) {
    if (width <= 0 || height <= 0 || pixels.size() < std::size_t(width) * std::size_t(height) * 4) {
        return false;
    }
    // The texels an axis reads, each once.
    const auto texels = [&uv](std::size_t axis, int size, bool clamp, int& first, int& count) {
        const auto [low, high] = std::minmax({uv[0][axis], uv[1][axis], uv[2][axis]});
        if (!(low > -1024.0f && high < 1024.0f)) {
            return false;  // far out, or no number
        }
        first = static_cast<int>(std::floor(low * static_cast<float>(size) - 0.5f)) - 1;
        const int last = static_cast<int>(std::floor(high * static_cast<float>(size) - 0.5f)) + 2;
        if (clamp) {
            first = std::clamp(first, 0, size - 1);
            count = std::clamp(last, 0, size - 1) - first + 1;
        } else {
            count = std::min(last - first + 1, size);
            first = ((first % size) + size) % size;
        }
        return true;
    };
    int s0 = 0, columns = 0, t0 = 0, rows = 0;
    if (!texels(0, width, clamp_s, s0, columns) || !texels(1, height, clamp_t, t0, rows)) {
        return false;
    }
    for (int t = 0; t < rows; ++t) {
        const std::size_t row = std::size_t((t0 + t) % height) * std::size_t(width);
        for (int s = 0; s < columns; ++s) {
            if (pixels[(row + std::size_t((s0 + s) % width)) * 4 + 3] != 255) {
                return false;
            }
        }
    }
    return true;
}

// Whether a blended moby (Instance::blend 1 to 3) can change the picture in one of its draws, when none of its
// texels' alphas is over `alpha`: mesh.frag discards the texels under the step's reference (glow_split,
// `reference`; an added moby has no such half) or not fully opaque (opacity_split), and a texel of alpha 0
// blends to what is there. A moby fading at its draw distance is all under them. An alpha that is no number
// draws.
inline bool moby_blend_draws(float alpha, int blend, const MobyPassStep& step, float reference) {
    alpha *= 1.0001f;  // the interpolation's rounding
    return !(alpha <= 0.0f || (step.opacity_split > 0 && alpha < 1.0f)
             || (step.glow_split == 1 && blend != 2 && alpha < reference));
}

}  // namespace openrac::scene
