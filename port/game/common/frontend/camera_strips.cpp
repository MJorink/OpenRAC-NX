// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The strips that follow a free camera (camera_strips.h).
#include "game/common/frontend/camera_strips.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>

#include "game/common/frontend/photo_hide.h"

namespace openrac::frontend {
namespace {

using Strips = std::span<const renderer::EffectStrip>;

// Returns how many vertices the strips laid by `follow` have, 0 when one lies outside the `held`.
std::size_t vertices_of(Strips strips, const renderer::CameraStrips* follow, std::size_t held) {
    std::size_t count = 0;

    // Those of the group alone.
    for (const renderer::EffectStrip& strip : strips) {
        // Another's strip.
        if (strip.follow.get() != follow) {
            continue;
        }

        // A malformed range names no vertices.
        if (strip.first > held || strip.count > held - strip.first) {
            return 0;
        }

        count += strip.count;
    }

    return count;
}

// Lays the strips of `follow` again in `vertices`; false when some of them are missing.
bool lay_group(
    Strips strips,
    const renderer::CameraStrips& follow,
    std::span<renderer::EffectVertex> vertices,
    const renderer::Vec3& eye,
    const renderer::Vec3& forward
) {
    // The vertices are told apart by their order alone, so a group that is not whole stays put.
    if (vertices_of(strips, &follow, vertices.size()) != follow.vertices) {
        return false;
    }

    std::vector<renderer::EffectVertex> laid(follow.vertices);
    const bool seen = follow.lay(eye, forward, laid);
    std::span<const renderer::EffectVertex> next = laid;

    // Each strip of the group takes its part, in order.
    for (const renderer::EffectStrip& strip : strips) {
        // Another's strip.
        if (strip.follow.get() != &follow) {
            continue;
        }

        const auto own = vertices.subspan(strip.first, strip.count);

        // From where none is seen, none is drawn.
        if (!seen) {
            collapse_strip(own);
            continue;
        }

        std::ranges::copy(next.first(strip.count), own.begin());
        next = next.subspan(strip.count);
    }

    return true;
}

}  // namespace

std::shared_ptr<const renderer::CameraStrips> camera_strips(
    const openrac_frame_follow_desc& follow
) {
    // Nothing to lay them with.
    if (follow.lay == nullptr || follow.data == nullptr || follow.size == 0
        || follow.vertices == 0) {
        return nullptr;
    }

    const auto* bytes = static_cast<const std::byte*>(follow.data);
    auto strips = std::make_shared<renderer::CameraStrips>();

    strips->vertices = follow.vertices;
    std::ranges::copy(follow.eye, strips->eye.begin());
    std::ranges::copy(follow.forward, strips->forward.begin());
    strips->lay = [lay = follow.lay, data = std::vector<std::byte>(bytes, bytes + follow.size)](
                      const renderer::Vec3& eye,
                      const renderer::Vec3& forward,
                      std::span<renderer::EffectVertex> vertices
                  ) {
        std::vector<openrac_frame_strip_vertex> laid(vertices.size());

        // None is seen from there.
        if (lay(data.data(), eye.data(), forward.data(), laid.data()) == 0) {
            return false;
        }

        std::ranges::transform(laid, vertices.begin(), [](const openrac_frame_strip_vertex& v) {
            return renderer::EffectVertex{
                v.position[0], v.position[1], v.position[2], v.st[0], v.st[1], v.rgba
            };
        });

        return true;
    };

    return strips;
}

bool lay_camera_strips(
    Strips strips,
    std::vector<renderer::EffectVertex>& vertices,
    const renderer::Vec3& eye,
    const renderer::Vec3& forward
) {
    const renderer::CameraStrips* done = nullptr;
    bool changed = false;

    // A group's strips come one after another, so its first one starts it.
    for (const renderer::EffectStrip& strip : strips) {
        const renderer::CameraStrips* follow = strip.follow.get();

        // A strip that stays where it is, or one of the group just laid.
        if (follow == nullptr || follow == done) {
            continue;
        }

        done = follow;

        // The camera still is where they were laid for.
        if (follow->eye == eye && follow->forward == forward) {
            continue;
        }

        changed |= lay_group(strips, *follow, vertices, eye, forward);
    }

    return changed;
}

}  // namespace openrac::frontend
