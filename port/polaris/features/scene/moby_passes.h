// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The order the mobys' colour passes draw in (LevelScene::draw_layer) and which of them write
// depth. The GS draws every moby face with TEST 0x5360b (polaris/features/world/gs_pass.h): a fragment
// whose alpha reaches 0x60 writes Z, the others colour only. The port draws the solid faces first,
// then the glow faces (MobyProc's glow list, mode bit 0x10) in two draws split at that reference,
// so that a near glow face hides the far ones behind it. The blended mobys are split the same way
// at their own reference (0x60, or 0x08 for one fading at its draw distance; an added one writes no
// depth). Every draw that writes depth comes first; then the rest of the glow, the translucent
// texels, the rest of the blended mobys and the metal packets, which write no depth. Drawn in one
// blended draw without depth, the parked ship's front thrusters' glow showed through its rear
// thrusters' light bars on Pokitaru.

#pragma once

#include <array>

namespace openrac::scene {

// The mobys' colour passes, by the number draw_layer and mesh.frag give them.
enum MobyPass : int {
    kMobySolid = 0,
    kMobyGlow = 1,
    kMobyTranslucent = 2,
    kMobyEffects = 3,
    kMobyMetal = 4
};

// Instance::blend of a blended moby that lays its own depth first (Going Commando's mode bit
// 0x2000): MobyProc draws it whole with TEST 0x52001 (depth only, every texel), then whole again
// with 0x51001 (colour only), so only its nearest faces blend over what is behind it.
inline constexpr int kBlendDepthFirst = 7;

// Instance::blend of a moby whose own later faces cover its texels below the alpha reference: the
// GS writes those without depth, so an opaque face drawn after them paints them over. The port
// draws them last, so they are left out.
inline constexpr int kBlendCovered = 8;

// One draw of the mobys' colour passes.
struct MobyPassStep {
    int pass = kMobySolid;  // the MobyPass drawn
    // mesh.frag's glow_split, for the glow, translucent and blended mobys' passes: 1 the texels at
    // or above the reference, 2 the rest; 0 all.
    int glow_split = 0;
    // True when the draw writes depth.
    bool depth_write = false;
    // 1 keeps only fully opaque fragments. -1 leaves those fragments to the opaque pass.
    int opacity_split = 0;
};

// The static layers' passes: 0 the materials without a cutout, 1 the opaque texels of the cutout
// ones, 2 their translucent texels, split as the mobys': the GS writes Z for those at or above the
// layer's alpha reference, so what is drawn later behind a pane of glass stays hidden.
inline constexpr int kStaticTranslucent = 2;
inline constexpr std::array<MobyPassStep, 4> kStaticPassSteps{{
    {0, 0, true},
    {1, 0, true},
    {kStaticTranslucent, 1, true},
    {kStaticTranslucent, 2, false},
}};

// Whether `step` draws the mobys that lay their own depth first (kBlendDepthFirst): the one effects
// step that writes depth and holds the part-transparent texels.
constexpr bool draws_depth_first(const MobyPassStep& step) {
    return step.pass == kMobyEffects && step.depth_write && step.opacity_split <= 0;
}

// The alpha from which mesh.frag takes a fragment as fully opaque: above the largest 8-bit alpha
// below full (254/255), and under 1 because interpolating an alpha of 1 can round just below it.
inline constexpr float kOpaqueAlpha = 0.998f;

// Conservative coverage of the fragment shader's two alpha comparisons. Keep ambiguous
// threshold boundaries, where interpolation and multiplication may round differently.
constexpr bool effect_alpha_split_possible(
    MobyPassStep step, float minimum, float maximum, float reference
) {
    constexpr float margin = 1e-4f;

    return !(
        (step.glow_split == 1 && maximum < reference - margin)
        || (step.glow_split == 2 && minimum > reference + margin)
        || (step.opacity_split > 0 && maximum < kOpaqueAlpha - margin)
        || (step.opacity_split < 0 && minimum > kOpaqueAlpha + margin)
    );
}

// The draws in order.
inline constexpr std::array<MobyPassStep, 8> kMobyPassSteps{{
    {kMobySolid, 0, true},
    {kMobyGlow, 1, true},
    {kMobyEffects, 1, true},
    {kMobyTranslucent, 1, true},
    {kMobyGlow, 2, false},
    {kMobyTranslucent, 2, false},
    {kMobyEffects, 2, false},
    {kMobyMetal, 0, false},
}};

// The draws in order when the effects are drawn opaque: the glow and the blended mobys' depth draws
// each split in two, the fully opaque fragments first, then the rest.
inline constexpr std::array<MobyPassStep, 10> kMobyOpaqueSplitSteps{{
    {kMobySolid, 0, true},
    {kMobyGlow, 1, true, 1},
    {kMobyEffects, 1, true, 1},
    {kMobyGlow, 1, true, -1},
    {kMobyEffects, 1, true, -1},
    {kMobyTranslucent, 1, true},
    {kMobyGlow, 2, false},
    {kMobyTranslucent, 2, false},
    {kMobyEffects, 2, false},
    {kMobyMetal, 0, false},
}};

}  // namespace openrac::scene
