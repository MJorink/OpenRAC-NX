// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Weather capture (weather.h). The game has joined the two fields in grid order. Each surviving
// pair gets the ordinary shaped quad's motion checks once, before any frame uses it.

#include "game/common/frontend/weather.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "game/common/frontend/effect_attachment.h"
#include "game/common/frontend/split_motion.h"
#include "openrac/game_host.h"

namespace openrac::frontend {

namespace {

using Flakes = decltype(renderer::WeatherBatch::flakes);

// Vertex lists of captures nothing draws any more. A field is over a megabyte, and new memory of
// that size every tick costs more than the copy into it. The last owner of a capture may be the
// game thread or the render thread.
class SpareFlakes {
public:
    // Makes the room give needs, so that it cannot fail at the end of a capture.
    SpareFlakes() { m_lists.reserve(renderer::kFrameViews); }

    // Returns an empty list, with the memory of a finished capture when there is one.
    Flakes take() {
        const std::scoped_lock lock(m_mutex);

        // The first captures have none to reuse.
        if (m_lists.empty()) {
            return {};
        }

        Flakes list = std::move(m_lists.back());

        m_lists.pop_back();
        list.clear();

        return list;
    }

    // Keeps the memory of a finished capture for a later one.
    void give(Flakes list) {
        const std::scoped_lock lock(m_mutex);

        // One for each player's view is all the next tick can use.
        if (m_lists.size() < renderer::kFrameViews) {
            m_lists.push_back(std::move(list));
        }
    }

private:
    std::mutex m_mutex;           // Held only to move a list in or out.
    std::vector<Flakes> m_lists;  // No more than kFrameViews.
};

// A capture that hands its memory back at its end.
struct ReusedBatch {
    explicit ReusedBatch(std::shared_ptr<SpareFlakes> from) : spare(std::move(from)) {
        batch.flakes = spare->take();
    }

    ~ReusedBatch() { spare->give(std::move(batch.flakes)); }

    ReusedBatch(const ReusedBatch&) = delete;
    ReusedBatch& operator=(const ReusedBatch&) = delete;

    renderer::WeatherBatch batch;
    std::shared_ptr<SpareFlakes> spare;  // Shared: the last capture may outlive the statics.
};

// Returns an empty capture. Only its memory is a finished one's: the renderer knows a field it has
// uploaded by its owner, so each capture has its own.
std::shared_ptr<renderer::WeatherBatch> make_batch() {
    static const auto spare = std::make_shared<SpareFlakes>();
    const auto owner = std::make_shared<ReusedBatch>(spare);

    return {owner, &owner->batch};
}

}  // namespace

void capture_weather(renderer::EffectQuad& draw, std::span<const openrac_weather_flake> flakes) {
    const auto batch = make_batch();

    batch->flakes.reserve(flakes.size());

    // The field must keep the order of overlapping streaks.
    for (const openrac_weather_flake& flake : flakes) {
        QuadHistory::Corners previous;
        bool moves = false;

        // A new flake keeps its present corners throughout the tick.
        if (flake.previous) {
            ++batch->matched;
            std::memcpy(&previous, flake.previous, sizeof previous);
            moves = moves_weather_quad(flake.corner, previous);
        }

        batch->max_alpha = std::max(batch->max_alpha, flake.alpha);
        // Only the high byte of the shared colour varies.
        const std::uint32_t rgba =
            (draw.rgba[0] & 0xFFFFFFu) | (static_cast<std::uint32_t>(flake.alpha) << 24);
        std::array<renderer::WeatherVertex, 4> vertices;

        // Both triangles share the middle two corners of the strip.
        for (std::size_t n = 0; n < vertices.size(); ++n) {
            const auto& corner = flake.corner[n];
            const renderer::Vec3 current{corner[0], corner[1], corner[2]};

            // An excessive step or a change of shape snaps all four corners together.
            const renderer::Vec3 from =
                moves ? renderer::Vec3{previous[n][0], previous[n][1], previous[n][2]} : current;
            vertices[n] = {current, from, rgba};
        }

        batch->flakes.push_back(vertices);
    }

    // The tick log describes the first quad even when the first draw is a batch.
    std::memcpy(draw.corner, flakes.front().corner, sizeof draw.corner);
    std::ranges::fill(draw.rgba, batch->flakes.front().front().rgba);
    draw.weather = batch;
}

void follow_weather(
    std::span<renderer::EffectQuad> draws,
    std::span<const renderer::EffectQuad> previous,
    const SplitMotion* views
) {
    // View zero belongs to the whole picture. Split views start at one.
    std::array<bool, renderer::kFrameViews + 1> present{};

    // The order of the players can change between pictures.
    for (const auto& draw : previous) {
        // A player absent last picture has no starting place, even if its host field survives.
        if (draw.weather && draw.view < present.size()) {
            present[draw.view] = !views || draw.view == 0 || views->follows(draw.view);
        }
    }

    // Ordinary quads keep their own motion keys.
    for (auto& draw : draws) {
        // Each view follows only its own camera.
        if (draw.weather) {
            draw.weather_follows = draw.view < present.size() && present[draw.view];
        }
    }
}

}  // namespace openrac::frontend
