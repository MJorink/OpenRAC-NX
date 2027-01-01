// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Two captures with reversed view order. Each player moves at a different screen position,
// even when their effects have the same owner and their HUD icons use the same texture.

#include <algorithm>
#include <array>
#include <cstdint>

#include "game/common/frontend/split_motion.h"
#include "tests/check.h"

namespace {

using namespace openrac::renderer;
using openrac::frontend::SplitMotion;

FrameRecording picture(unsigned count, float step) {
    FrameRecording r;
    const unsigned image = step == 0 ? 0 : 1;
    r.images.resize(2);
    r.images[image].hash = 123;

    for (unsigned i = 0; i < count; ++i) {
        const unsigned player = step == 0 ? i : count - 1 - i;
        const float left = 256.f * static_cast<float>(player % 2),
                    top = 224.f * static_cast<float>(player / 2);
        FrameView v;
        v.view = player;
        v.rect = {left, top, left + 256, top + 224};
        v.has_world = v.has_camera = true;
        v.camera.position[0] = static_cast<float>(player) * 10.f + step;
        v.camera.tan_half_fov_y = 0.5f + step / 8;
        r.views.push_back(v);

        UiItem icon;
        icon.image = image;
        icon.flags = kUiItemView;
        std::ranges::copy(v.rect, icon.view);
        icon.x[0] = left + step;
        icon.y[0] = top + step;
        r.ui_items.push_back(icon);
        r.commands.push_back({.op = FrameOp::UiItem, .index = i, .view = i});
    }

    return r;
}

void test_views(unsigned players) {
    const auto old = picture(players, 0);
    auto now = picture(players, 2);
    SplitMotion motion;
    CHECK(motion.match_views(old.views, now.views));
    motion.match_hud(old, now);

    auto drawn = now.ui_items;
    motion.move_hud(drawn, 0.75f);
    for (unsigned i = 0; i < players; ++i) {
        const auto& v = now.views[i];
        const auto eye = motion.camera(v, 0.75f);
        CHECK(eye.position[0] == static_cast<float>(v.view) * 10.f + 1.5f);
        CHECK(eye.tan_half_fov_y == 0.6875f);
        CHECK(motion.camera(v, 1) == v.camera);
        CHECK(drawn[i].x[0] == v.rect[0] + 1.5f);
        CHECK(drawn[i].y[0] == v.rect[1] + 1.5f);
        CHECK(now.ui_items[i].x[0] == v.rect[0] + 2);
    }

    // Only one player teleports. Another's icon is replaced, and that camera still moves.
    now.views[0].camera.position[0] += 100;
    now.ui_items[1].image = 0;
    CHECK(motion.match_views(old.views, now.views));
    CHECK(motion.camera(now.views[0], 0) == now.views[0].camera);
    CHECK(
        motion.camera(now.views[1], 0.5f).position[0]
        == static_cast<float>(now.views[1].view) * 10.f + 1
    );
    motion.match_hud(old, now);
    drawn = now.ui_items;
    motion.move_hud(drawn, 0.5f);
    CHECK(drawn[0].x[0] == now.ui_items[0].x[0]);
    CHECK(drawn[1].x[0] == now.ui_items[1].x[0]);

    now.views[0].rect[2] -= 10;
    CHECK(!motion.match_views(old.views, now.views));
    now = picture(players, 2);
    for (auto& view : now.views) {
        view.camera.forward = {0, 1, 0};
    }
    CHECK(!motion.match_views(old.views, now.views));
}

// A view without a camera stays as it is, and so do all of them when a player is new.
void test_views_without_a_source() {
    const auto old = picture(2, 0), alone = picture(1, 0);
    auto now = picture(2, 2);
    SplitMotion motion;

    now.views[0].has_camera = false;
    CHECK(motion.match_views(old.views, now.views));
    CHECK(!motion.follows(now.views[0].view + 1) && motion.follows(now.views[1].view + 1));
    CHECK(motion.camera(now.views[0], 0.5f) == now.views[0].camera);
    // Zero is the whole screen, no player's view.
    CHECK(!motion.follows(0));
    CHECK(!motion.match_views(alone.views, now.views));
    CHECK(motion.camera(now.views[1], 0.5f) == now.views[1].camera);
}

void test_strips() {
    const auto old = picture(2, 0), now = picture(2, 2);
    SplitMotion motion;
    CHECK(motion.match_views(old.views, now.views));

    std::array<EffectStrip, 2> a{}, b{};
    std::array<EffectVertex, 6> start{}, end{};
    for (unsigned i = 0; i < 2; ++i) {
        a[i].view = i + 1;
        a[i].owner = 42;
        a[i].first = 3 * i;
        a[i].count = 3;
        b[i] = a[i];
        b[i].view = 2 - i;
        for (unsigned n = 0; n < 3; ++n) {
            start[i * 3 + n].x = 10.f * static_cast<float>(i);
            end[i * 3 + n].x = 10.f * static_cast<float>(1 - i) + 2;
        }
    }

    motion.match_strips({a, start, {}}, {b, end, {}});
    auto vertices = end;
    motion.move_strips(vertices, 0.75f);
    CHECK(vertices[0].x == 11.5f && vertices[5].x == 1.5f);
    // One changed owner, one jumped endpoint. Neither strip should stretch.
    b[0].owner++;
    end[5].x = 20;
    motion.match_strips({a, start, {}}, {b, end, {}});
    CHECK(motion.points.empty());
}

}  // namespace

int main() {
    test_views(2);
    test_views(3);
    test_views(4);
    test_views_without_a_source();
    test_strips();
    return openrac::test::result();
}
