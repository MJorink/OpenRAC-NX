// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Per-player sources for motion between two complete split-screen pictures. The game can
// draw the players in a different order every time. Nothing here changes a recording.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "polaris/core/renderer.h"

namespace openrac::frontend {

struct SplitStrips {
    std::span<const renderer::EffectStrip> strips;
    std::span<const renderer::EffectVertex> vertices;
    std::span<const renderer::UiImage> images;
};

struct SplitMotion {
    // Match by player and layout. A different layout interrupts the whole picture, a camera
    // cut only that player's view. Keep the old sources only until the next capture.
    bool match_views(
        std::span<const renderer::FrameView> from, std::span<const renderer::FrameView> to
    );
    void match_hud(const renderer::FrameRecording& from, const renderer::FrameRecording& to);
    void match_strips(SplitStrips from, SplitStrips to);

    // Effect strips and quads use the player number plus one, zero for the whole screen.
    [[nodiscard]] bool follows(std::uint32_t view) const {
        return view > 0 && view <= eyes.size() && eyes[view - 1].has_value();
    }

    [[nodiscard]] renderer::FrameViewCamera camera(
        const renderer::FrameView& view, float alpha
    ) const;
    void move_hud(std::span<renderer::UiItem> items, float alpha) const;
    void move_strips(std::span<renderer::EffectVertex> vertices, float alpha) const;

    std::array<std::optional<renderer::FrameViewCamera>, renderer::kFrameViews> eyes{};
    // Only moving parts need their previous position. The indices belong to the new picture.
    std::vector<std::pair<std::size_t, renderer::UiItem>> hud;
    std::vector<std::pair<std::size_t, renderer::Vec3>> points;
};

}  // namespace openrac::frontend
