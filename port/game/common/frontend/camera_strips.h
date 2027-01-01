// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Strips laid round a free camera (openrac_frame_strips_follow), laid again for where a frame is
// drawn from: that camera moves between two ticks, and as long as photo mode holds the game.
#pragma once

#include <memory>
#include <span>
#include <vector>

#include "openrac/frame.h"
#include "polaris/core/renderer.h"

namespace openrac::frontend {

// Returns what lays the strips of `follow` again, or null when it names nothing that can. The data
// is copied.
std::shared_ptr<const renderer::CameraStrips> camera_strips(
    const openrac_frame_follow_desc& follow
);

// Lays the strips that follow the camera again in `vertices`, for a camera at `eye` that looks along
// `forward`. False, with `vertices` as they were, when none has to be.
bool lay_camera_strips(
    std::span<const renderer::EffectStrip> strips,
    std::vector<renderer::EffectVertex>& vertices,
    const renderer::Vec3& eye,
    const renderer::Vec3& forward
);

}  // namespace openrac::frontend
