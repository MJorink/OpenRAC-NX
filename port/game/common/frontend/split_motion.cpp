// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

#include "game/common/frontend/split_motion.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <tuple>

#include "game/common/frontend/geometry.h"

namespace openrac::frontend {
namespace {

CameraPose pose(const renderer::FrameViewCamera& c) {
    return {c.position, c.forward, c.left, c.up};
}

// Group by the view's rectangle even for a HUD page drawn after the world views have ended.
// Image indices and HUD placement numbers are local to a recording. Use image content instead.
using HudKey = std::tuple<std::uint32_t, std::array<float, 4>, std::uint32_t, std::uint64_t>;

auto hud_groups(const renderer::FrameRecording& r, const SplitMotion& motion) {
    std::map<HudKey, std::vector<std::size_t>> groups;

    for (const auto& c : r.commands) {
        if (c.op != renderer::FrameOp::UiItem || c.index >= r.ui_items.size()) {
            continue;
        }

        const auto player = c.view < r.views.size() ? r.views[c.view].view : renderer::kNoFrameView;
        if (player != renderer::kNoFrameView && !motion.follows(player + 1)) {
            continue;
        }

        const auto i = c.index;
        const auto& item = r.ui_items[i];
        const bool flat = (item.flags & renderer::kUiItemFlat) != 0;
        if (!(item.flags & renderer::kUiItemView) || (!flat && item.image >= r.images.size())) {
            continue;
        }

        const auto rect = std::to_array(item.view);
        if (std::ranges::all_of(rect, [](float edge) { return std::isfinite(edge); })) {
            groups[{player, rect, item.flags, flat ? 0 : r.images[item.image].hash}].push_back(i);
        }
    }

    return groups;
}

// A replacement, a new glyph, or a jump across the view has no motion source.
bool moved(const renderer::UiItem& a, const renderer::UiItem& b) {
    if (a.side != b.side || a.down != b.down || a.screen_width != b.screen_width
        || a.screen_height != b.screen_height) {
        return false;
    }

    bool changed = false;
    for (int i = 0; i < 4; ++i) {
        if (a.u[i] != b.u[i] || a.v[i] != b.v[i]
            || std::abs(a.x[i] - b.x[i]) > (b.view[2] - b.view[0]) * 0.25f
            || std::abs(a.y[i] - b.y[i]) > (b.view[3] - b.view[1]) * 0.25f) {
            return false;
        }

        changed |= a.x[i] != b.x[i] || a.y[i] != b.y[i] || a.clip[i] != b.clip[i];
    }

    return changed;
}

bool same_strip(
    SplitStrips from, const renderer::EffectStrip& a, SplitStrips to, const renderer::EffectStrip& b
) {
    if (a.count != b.count || a.state != b.state || a.surface != b.surface
        || a.second_layer != b.second_layer || a.frame_copy != b.frame_copy
        || a.untextured != b.untextured || a.previous_parent || b.previous_parent
        || a.first > from.vertices.size() || a.count > from.vertices.size() - a.first
        || b.first > to.vertices.size() || b.count > to.vertices.size() - b.first) {
        return false;
    }

    if (a.image == 0 || b.image == 0) {
        return a.image == b.image;
    }

    return a.image <= from.images.size() && b.image <= to.images.size()
           && from.images[a.image - 1].hash == to.images[b.image - 1].hash;
}

}  // namespace

bool SplitMotion::match_views(
    std::span<const renderer::FrameView> from, std::span<const renderer::FrameView> to
) {
    eyes = {};
    if (std::ranges::count(from, true, &renderer::FrameView::has_world)
        != std::ranges::count(to, true, &renderer::FrameView::has_world)) {
        return false;
    }

    for (const auto& v : to) {
        if (!v.has_world) {
            continue;
        }

        const auto old = std::ranges::find_if(from, [&](const auto& a) {
            return a.has_world && a.view == v.view && v.compatible_with(a);
        });

        if (old == from.end()) {
            eyes = {};
            return false;
        }

        if (old->has_camera && v.has_camera && usable_camera(pose(old->camera))
            && usable_camera(pose(v.camera)) && !camera_cut(pose(old->camera), pose(v.camera))) {
            eyes[v.view] = old->camera;
        }
    }

    // When every camera cut there is no world to move from, either.
    return std::ranges::any_of(eyes, [](const auto& eye) { return eye.has_value(); });
}

renderer::FrameViewCamera SplitMotion::camera(const renderer::FrameView& view, float alpha) const {
    auto c = view.camera;
    if (alpha >= 1.0f || view.view >= eyes.size() || !eyes[view.view]) {
        return c;
    }

    const auto& old = *eyes[view.view];
    const CameraPose p = blend_pose(pose(old), pose(c), alpha);
    c.position = p.position;
    c.forward = p.forward;
    c.left = p.left;
    c.up = p.up;
    if (old.tan_half_fov_y > 0 && c.tan_half_fov_y > 0) {
        c.tan_half_fov_x = std::lerp(old.tan_half_fov_x, c.tan_half_fov_x, alpha);
        c.tan_half_fov_y = std::lerp(old.tan_half_fov_y, c.tan_half_fov_y, alpha);
    }

    return c;
}

void SplitMotion::match_hud(
    const renderer::FrameRecording& from, const renderer::FrameRecording& to
) {
    hud.clear();
    const auto before = hud_groups(from, *this);
    for (const auto& [key, items] : hud_groups(to, *this)) {
        const auto old = before.find(key);
        // Without stable item ids an insertion or deletion makes the ordinal ambiguous.
        if (old == before.end() || old->second.size() != items.size()) {
            continue;
        }

        for (std::size_t i = 0; i < items.size(); ++i) {
            const auto& a = from.ui_items[old->second[i]];
            if (moved(a, to.ui_items[items[i]])) {
                hud.emplace_back(items[i], a);
            }
        }
    }
}

void SplitMotion::move_hud(std::span<renderer::UiItem> items, float alpha) const {
    for (const auto& [at, a] : hud) {
        auto& b = items[at];
        for (int i = 0; i < 4; ++i) {
            b.x[i] = std::lerp(a.x[i], b.x[i], alpha);
            b.y[i] = std::lerp(a.y[i], b.y[i], alpha);
            b.clip[i] = std::lerp(a.clip[i], b.clip[i], alpha);
        }
    }
}

void SplitMotion::match_strips(SplitStrips from, SplitStrips to) {
    points.clear();
    // Pair a callback's strips in drawing order within one view. The vertices are already
    // world-space, so delayed-parent rebasing (Going Commando) would move them twice.
    const auto groups = [this](SplitStrips picture) {
        using Key = std::pair<std::uint32_t, std::uint64_t>;
        std::map<Key, std::vector<const renderer::EffectStrip*>> result;

        for (const auto& s : picture.strips) {
            if (follows(s.view)) {
                result[{s.view, s.owner}].push_back(&s);
            }
        }
        return result;
    };

    const auto before = groups(from);
    for (const auto& [key, strips] : groups(to)) {
        const auto old = before.find(key);
        if (old == before.end() || old->second.size() != strips.size()) {
            continue;
        }

        for (std::size_t n = 0; n < strips.size(); ++n) {
            const auto& a = *old->second[n];
            const auto& b = *strips[n];
            if (!same_strip(from, a, to, b)) {
                continue;
            }

            const auto first = points.size();
            for (std::size_t i = 0; i < b.count; ++i) {
                const auto& p = from.vertices[a.first + i];
                const auto& q = to.vertices[b.first + i];
                const float x = q.x - p.x, y = q.y - p.y, z = q.z - p.z;
                const float step = x * x + y * y + z * z;
                // The same four-unit jump guard as effect quads. Never stretch part of a beam.
                if (!(step <= 16.0f)) {
                    points.resize(first);
                    break;
                }
                if (step > 0) {
                    points.emplace_back(b.first + i, renderer::Vec3{p.x, p.y, p.z});
                }
            }
        }
    }
}

void SplitMotion::move_strips(std::span<renderer::EffectVertex> vertices, float alpha) const {
    for (const auto& [at, p] : points) {
        auto& v = vertices[at];
        v.x = std::lerp(p[0], v.x, alpha);
        v.y = std::lerp(p[1], v.y, alpha);
        v.z = std::lerp(p[2], v.z, alpha);
    }
}

}  // namespace openrac::frontend
