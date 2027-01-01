// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Deadlocked's pages of pictures (weapons, mods, skins) under the mouse. Up Your Arsenal's are known
// one by one, with the way the pad moves in each (game/rac3/keyboard_mouse/grids.hpp). Here one
// selection frame goes round the item chosen on every page, so no page needs a table: the items are
// the pictures of about the frame's size, and the way to one is found by steps toward it, up or down
// first, each checked by where the frame went. A step that brings it no nearer ends the way.

#pragma once

#include <cmath>
#include <cstdint>

#include "game/common/keyboard_mouse/kbm.hpp"
#include "game/common/keyboard_mouse/menus.hpp"

namespace kbm4 {

using kbm::lists::Box;

// An item's picture against the frame round it: at least and at most this part of its size.
inline constexpr float kItemLeast = 0.5f;
inline constexpr float kItemMost = 1.2f;

// The item under the pointer at (`px`, `py`): the picture nearest the size of the frame `bar`. Null
// when there is none.
inline const Box* item_at(const kbm::lists::MenuFrame& f, const Box& bar, float px, float py) {
    const Box* item = nullptr;
    float best = 0.0f;

    // Each picture drawn.
    for (const Box& b : f.boxes) {
        const float across = b.width() / bar.width();
        const float down = b.height() / bar.height();

        // Not under the pointer, or no item's size.
        if (!b.contains(px, py) || across < kItemLeast || across > kItemMost || down < kItemLeast
            || down > kItemMost) {
            continue;
        }

        const float off = std::abs(across - 1.0f) + std::abs(down - 1.0f);

        if (item == nullptr || off < best) {
            item = &b;
            best = off;
        }
    }

    return item;
}

// The frame on its way to an item.
class FrameSeek {
public:
    // Goes to `item`; `confirm` presses Cross there.
    void start(const Box& item, bool confirm) {
        m_goal = item;
        m_confirm = confirm;
        m_active = true;
        m_stepped = false;
        m_wait = 0;
        m_steps = kMaxSteps;
    }

    // Stops where the frame is.
    void stop() { m_active = false; }

    // Whether it is on its way to the item with its middle in `item`.
    [[nodiscard]] bool to(const Box& item) const {
        return m_active && item.contains(m_goal.cx(), m_goal.cy());
    }

    // Presses Cross at the end of a way that was only a hover's.
    void confirm() { m_confirm = true; }

    // The button to press this tick, 0 for none: `bar` the frame now (null when none shows), `idle`
    // whether the last press is over.
    std::uint16_t update(const Box* bar, bool idle) {
        // Not on its way, or the page is gone.
        if (!m_active || bar == nullptr || ++m_wait > kAnswerTicks) {
            m_active = false;
            return 0;
        }

        // The last press runs.
        if (!idle) {
            return 0;
        }

        const float dx = m_goal.cx() - bar->cx();
        const float dy = m_goal.cy() - bar->cy();
        const float away = std::abs(dx) + std::abs(dy);

        // No answer to the step yet.
        if (m_stepped && away == m_away) {
            return 0;
        }

        // There: Cross for a click.
        if (bar->contains(m_goal.cx(), m_goal.cy())) {
            m_active = false;
            return m_confirm ? kbm::kCross : std::uint16_t{0};
        }

        // No nearer: past an end that wraps, or a page that moves another way.
        if ((m_stepped && away > m_away) || m_steps-- <= 0) {
            m_active = false;
            return 0;
        }

        m_away = away;
        m_stepped = true;
        m_wait = 0;

        // Another row first, then along it.
        if (std::abs(dy) > 0.5f * bar->height()) {
            return dy < 0.0f ? kbm::kUp : kbm::kDown;
        }

        return dx < 0.0f ? kbm::kLeft : kbm::kRight;
    }

private:
    // The ticks the frame gets to answer a step, and the most steps of one way.
    static constexpr int kAnswerTicks = 20;
    static constexpr int kMaxSteps = 32;

    Box m_goal;
    bool m_active = false;
    bool m_confirm = false;
    bool m_stepped = false;  // a step was pressed on this way
    float m_away = 0.0f;     // how far the frame was at the last step
    int m_wait = 0;          // ticks since the last step
    int m_steps = 0;         // steps left
};

}  // namespace kbm4
