// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The mouse on the lists of a game's menus (Up Your Arsenal's and Deadlocked's): what they drew
// last, the row the selection is on its way to and the slider the mouse holds. It only presses the
// pad's buttons (menus.hpp finds the rows, common/lib/menu_texts.h records them).

#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "game/common/keyboard_mouse/core.hpp"
#include "game/common/keyboard_mouse/menus.hpp"
#include "game/common/lib/menu_texts.h"

namespace kbm::lists {

// The ticks the menus' last picture stands while no frame draws any.
inline constexpr int kMenuKeptTicks = 3;
// How far from a slider's track a click takes it.
inline constexpr float kSliderGrip = 8.0f;

// The lists under the mouse.
class ListMouse {
public:
    // What the menus drew last.
    [[nodiscard]] const MenuFrame& frame() const { return m_frame; }

    // Where the game says its selected row is, none when it does not.
    void set_bar(const std::optional<Box>& bar) { m_frame.bar = bar; }

    // The sliders a game that keeps them shows now.
    void set_sliders(std::vector<Slider> sliders) { m_frame.sliders = std::move(sliders); }

    // Takes what the menus drew since the last tick.
    void take() {
        std::array<openrac_menu_text, OPENRAC_MENU_TEXTS_MAX> texts{};
        std::array<openrac_menu_icon, OPENRAC_MENU_ICONS_MAX> icons{};
        std::array<openrac_menu_box, OPENRAC_MENU_BOXES_MAX> boxes{};
        const auto n_texts = static_cast<std::size_t>(openrac_take_menu_texts(texts.data()));
        const auto n_icons = static_cast<std::size_t>(openrac_take_menu_icons(icons.data()));
        const auto n_boxes = static_cast<std::size_t>(openrac_take_menu_boxes(boxes.data()));

        // No frame drew any: the last ones stand a little longer.
        if (n_texts + n_boxes == 0 && ++m_age <= kMenuKeptTicks) {
            return;
        }

        m_age = 0;
        m_frame = {};

        // Each text.
        for (std::size_t i = 0; i < n_texts; ++i) {
            const openrac_menu_text& t = texts[i];

            m_frame.texts.push_back({{t.x0, t.y0, t.x1, t.y1}, t.has_icon != 0});
        }

        // Each button icon.
        for (std::size_t i = 0; i < n_icons; ++i) {
            const openrac_menu_icon& t = icons[i];

            m_frame.icons.push_back({button_of_code(t.code), {t.x0, t.y0, t.x1, t.y1}});
        }

        // Each box.
        for (std::size_t i = 0; i < n_boxes; ++i) {
            m_frame.boxes.push_back({boxes[i].x0, boxes[i].y0, boxes[i].x1, boxes[i].y1});
        }
    }

    // Ends the way to a row.
    void stop_seek() { m_seek.stop(); }

    // Lets go of a slider.
    void let_go() { m_sliding = false; }

    // Forgets what the mouse was doing.
    void stop() {
        m_seek.stop();
        m_sliding = false;
        m_way = 0;
    }

    // Whether the mouse holds a slider.
    [[nodiscard]] bool sliding() const { return m_sliding; }

    // A step toward the row clicked or pointed at, or its Cross, into `pulses`; a slider clicked
    // there is held. Without `lists` (another kind of page is up) the way ends.
    template <class Pulses>
    void step(bool lists, Pulses& pulses) {
        const Box* bar = lists ? selected_bar(m_frame) : nullptr;
        const std::uint16_t press = m_seek.update(bar, pulses.idle());

        // Cross is only pressed on a bar.
        if (press == kCross && slider_on(m_frame, *bar).there) {
            m_sliding = true;
            m_way = 0;
        } else if (press != 0) {
            pulses.push(press);
        }
    }

    // The slider the mouse holds, with the pointer at `px`: left or right held into `v` until the
    // knob is under the pointer. A slider moves in steps, so it stops where it would turn back.
    void slide(const RowHit& row, float px, Virtual& v) {
        const Slider s = row.list ? slider_on(m_frame, row.bar) : Slider{};

        // The slider is gone.
        if (!s.there) {
            m_sliding = false;
            return;
        }

        const float goal = clamp(px, s.track.x0, s.track.x1);
        const std::uint16_t way = goal < s.knob ? kLeft : kRight;

        // The first press of a hold picks the way; the pointer moved on picks again.
        if (s.coarse && std::abs(goal - s.knob) <= s.reach) {
            m_way = 0;
        } else if (m_way == 0 && std::abs(goal - s.knob) > s.reach) {
            m_way = way;
        } else if (m_way != way) {
            m_way = 0;
        }

        v.held = static_cast<std::uint16_t>(v.held | m_way);
    }

    // A `click` or a move of the pointer onto (`px`, `py`) of a list's `row`. Returns whether it
    // took the click.
    template <class Pulses>
    bool point(const RowHit& row, bool click, bool moved, float px, float py, Pulses& pulses) {
        // On no row.
        if (!row.hit) {
            return false;
        }

        // Already there: a click confirms, or takes the slider's knob.
        if (row.selected) {
            // The way ends here; a click's is about to confirm by itself.
            if (!click) {
                return false;
            }

            const Slider s = slider_on(m_frame, row.bar);

            m_seek.stop();

            // A slider follows the mouse while the button is down.
            if (s.there && s.track.contains(px, py, kSliderGrip)) {
                m_sliding = true;
                m_way = 0;
            } else {
                pulses.push(kCross);
            }

            return true;
        }

        // Another row: a click goes there and confirms, a move only goes there.
        if (click && m_seek.to(row.y)) {
            m_seek.confirm();
        } else if (click || (moved && !m_seek.to(row.y))) {
            m_seek.start(row.y, click);
        }

        return click;
    }

private:
    MenuFrame m_frame;        // what the menus drew last
    int m_age = 0;            // the ticks since they did
    ListSeek m_seek;          // the row the selection is on its way to
    bool m_sliding = false;   // the mouse holds a slider
    std::uint16_t m_way = 0;  // the way the slider goes, 0 when it is there
};

}  // namespace kbm::lists
