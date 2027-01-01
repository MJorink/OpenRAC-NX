// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Draws and counts the areas of sky the game asked for (sky_meter.h).

#include "polaris/features/effects/sky_meter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "common/log.h"
#include "polaris/core/renderer.h"
#include "polaris/gpu/draw.h"
#include "polaris/gpu/sample_counts.h"
#include "polaris/gpu/target.h"
#include "renderer_shaders.h"

namespace openrac::renderer {
namespace {

// The shaders' constants.
struct Constants {
    float layer_depth = -1.0f;  // Where the empty depth is: the far end of the clip space.
    float opacity = 0.0f;       // No colour is written.
};

constexpr std::array kConstants{
    OPENRAC_GPU_CONSTANT(Constants, layer_depth),
    OPENRAC_GPU_CONSTANT(Constants, opacity),
};

// Returns a number no count has yet. Every level's renderer has a meter of its own, and the counts
// of the last one's can still come back.
std::uint32_t next_number() {
    static std::uint32_t last = 0;

    // 0 counts nothing.
    last = std::max(last + 1, 1u);

    return last;
}

}  // namespace

gpu::Rect sky_pixels(const SkyArea& area, const SkyArea& view, const RenderTarget& target) {
    // A view without a size shows nothing.
    if (view.width <= 0.0f || view.height <= 0.0f) {
        return {};
    }

    const auto width = static_cast<float>(target.width);
    const auto height = static_cast<float>(target.height);

    // The game's picture is in the middle of a wider target.
    const auto across = [&](float x) {
        const float part = (x - view.x) / view.width;
        const float place = (0.5f + (part - 0.5f) * target.picture_scale_x) * width;

        return std::clamp(static_cast<int>(std::lround(place)), 0, target.width);
    };
    const auto down = [&](float y) {
        const float place = (y - view.y) / view.height * height;

        return std::clamp(static_cast<int>(std::lround(place)), 0, target.height);
    };
    const int left = across(area.x);
    const int right = across(area.x + area.width);
    const int top = down(area.y);
    const int bottom = down(area.y + area.height);

    // Nothing of it is in the target.
    if (right <= left || bottom <= top) {
        return {};
    }

    return {left, target.height - bottom, right - left, bottom - top};
}

void SkyMeter::collect(SkyReads& reads) {
    // The counts come back in the order of the draws.
    for (const gpu::SampleCount& count : gpu::take_sample_counts()) {
        const auto found =
            std::find_if(m_pending.begin(), m_pending.end(), [&](const Pending& pending) {
                return pending.number == count.number;
            });

        // The last level's renderer asked it.
        if (found == m_pending.end()) {
            continue;
        }

        const Pending& asked = *found;
        double share = static_cast<double>(count.samples) / asked.samples;

        // Only whether any sky shows is known.
        if (!count.exact) {
            share = count.samples != 0 ? 1.0 : 0.0;
        }

        reads.answer(asked.area, static_cast<float>(std::min(share, 1.0)));
        // Those before it were lost.
        m_pending.erase(m_pending.begin(), found + 1);
    }
}

void SkyMeter::release() {
    m_program.release();
    m_pending.clear();
}

void SkyMeter::measure(const SkyQuestions& questions, const RenderTarget& target) {
    // Most games ask for nothing.
    if (questions.reads == nullptr || m_failed || (questions.areas.empty() && m_pending.empty())) {
        return;
    }

    collect(*questions.reads);

    // The counts of the last areas were all there was to do.
    if (questions.areas.empty()) {
        return;
    }

    std::string error;

    // The program is built once, for the first area.
    if (!m_program
        && !m_program.build(
            {"Sky meter", shaders::screen_effect_vert, shaders::shadow_frag, kConstants}, error
        )) {
        log::error("the sun's flare stays hidden: {}", error);
        m_failed = true;
        return;
    }

    const Constants constants;
    const auto samples = static_cast<double>(std::max(1, gpu::samples_of(target.framebuffer)));
    std::vector<gpu::Draw> draws;

    // Each area is a draw of its own, with its own count.
    for (const SkyArea& area : questions.areas) {
        const gpu::Rect pixels = sky_pixels(area, questions.view, target);

        // Another player's.
        if (pixels.width == 0) {
            continue;
        }

        const std::uint32_t number = next_number();

        m_pending.push_back(
            {.number = number,
             .area = area,
             .samples = static_cast<double>(pixels.width) * pixels.height * samples}
        );
        draws.push_back({
            .program = &m_program,
            .constants = gpu::constants_of(constants),
            .channels = 0,
            // Depth is reversed: only where nothing nearer was drawn does the far end pass.
            .depth = gpu::Compare::GreaterEqual,
            .scissor = pixels,
            .counted_as = number,
        });
    }

    // The target shows none of them.
    if (!draws.empty()) {
        gpu::draw_pass({.name = "sky meter", .target = target}, draws);
    }
}

}  // namespace openrac::renderer
