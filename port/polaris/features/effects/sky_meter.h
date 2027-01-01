// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Measures how much of the areas the game asked for (sky_reads.h) shows the sky: a triangle as far
// away as the empty depth is drawn over each, writing nothing, and the graphics card counts the
// samples it passes. The counts come back a frame or two later, so nothing waits for them.

#pragma once

#include <cstdint>
#include <deque>

#include "polaris/features/effects/sky_reads.h"
#include "polaris/gpu/program.h"
#include "polaris/gpu/rect.h"

namespace openrac::renderer {

struct RenderTarget;

// Returns the pixels of `target` that `area` covers, from its bottom left and cut at its sides.
// `view` is the part of the screen the target shows. Empty where they do not meet.
[[nodiscard]] gpu::Rect sky_pixels(
    const SkyArea& area, const SkyArea& view, const RenderTarget& target
);

// The passes and the counts still waited for. Used on the thread that holds the graphics context.
class SkyMeter {
public:
    // Gives the counts that came back to `questions.reads`, and measures its areas in `target`'s
    // depth, which must hold the finished world.
    void measure(const SkyQuestions& questions, const RenderTarget& target);

    // Frees the GPU objects; the areas still waited for get no answer.
    void release();

private:
    // An area whose count is not back yet.
    struct Pending {
        std::uint32_t number = 0;  // The draw's gpu::Draw::counted_as.
        SkyArea area;
        double samples = 0.0;  // All the area has.
    };

    // Hands the counts that came back to `reads`.
    void collect(SkyReads& reads);

    gpu::Program m_program;
    bool m_failed = false;          // The program did not build: nothing is measured.
    std::deque<Pending> m_pending;  // The oldest first.
};

}  // namespace openrac::renderer
