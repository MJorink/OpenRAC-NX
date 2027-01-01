// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Ratchet & Clank's own menus under the mouse, apart from the game so they are tested alone: the
// map screen and the vendor's monitors. The parts every game shares are in
// game/common/keyboard_mouse/kbm.hpp.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "game/common/keyboard_mouse/kbm.hpp"

namespace kbm {

// ---- rac1's map screen ----
//
// The mouse drags the map and the wheel zooms it, as the sticks do (update_map_zoom_and_pan): the
// pan is 16.15 fixed point over 0..0x10000000, the zoom 0.65..4.

// The pan for one pixel of the game's screen at zoom 1, across and down (measured: the map
// follows the mouse).
inline constexpr float kMapPanPerPixelX = 522000.0f;
inline constexpr float kMapPanPerPixelY = 436000.0f;
// The game's bounds on the map's zoom, and the zoom one wheel notch multiplies it by.
inline constexpr float kMapZoomMin = 0.65f;
inline constexpr float kMapZoomMax = 4.0f;
inline constexpr float kMapZoomPerNotch = 1.15f;

// A map's pan dragged `pixels` along one axis at `zoom`, within the game's bounds for that axis
// (y keeps 1280 / zoom of its range at each end, x none).
inline std::int32_t map_pan(std::int32_t pan, float pixels, float zoom, bool y_axis) {
    const float z = std::clamp(zoom, kMapZoomMin, kMapZoomMax);

    const std::int64_t moved =
        static_cast<std::int64_t>(pan)
        - static_cast<std::int64_t>(pixels * (y_axis ? kMapPanPerPixelY : kMapPanPerPixelX) / z);
    const std::int64_t lo =
        static_cast<std::int64_t>(static_cast<int>((y_axis ? 1280.0f : 0.0f) / z)) << 15;
    const std::int64_t hi = 0x10000000 - lo;

    return static_cast<std::int32_t>(std::clamp(moved, lo, std::max(lo, hi)));
}

// A map's zoom after the wheel's `notches` (in for more), within the game's bounds.
inline float map_zoom(float zoom, float notches) {
    return std::clamp(zoom * std::pow(kMapZoomPerNotch, notches), kMapZoomMin, kMapZoomMax);
}

// ---- rac1's vendor ----
//
// The vendor draws its screens into textures and shows them on monitors in the scene
// (render_vendor_capture_pass_sequence); the camera there is the vendor's own, so the monitors are
// always at the same place in the picture. Places are fractions of the 4:3 picture (pointer_x/y),
// measured in a run (assumed the same on every vendor and disc).
// A rectangle of the picture, its corners as fractions of the 4:3 picture's width and height.
struct FracRect {
    float x0, y0, x1, y1;

    // Whether the point (x, y), in the same fractions, is inside or on the edge.
    [[nodiscard]] bool contains(float x, float y) const {
        return x >= x0 && x <= x1 && y >= y0 && y <= y1;
    }
};

// The left monitor (Buy) and the right one (Exit).
inline constexpr FracRect kVendorBuy{47.0f / 640, 270.0f / 480, 183.0f / 640, 352.0f / 480};
inline constexpr FracRect kVendorExit{457.0f / 640, 268.0f / 480, 597.0f / 640, 350.0f / 480};
// The icon strip's monitor: its height, and its width, which the vendor narrows for fewer than 7
// rows (open_vendor_menu moves its corners in by 7 - rows steps). Its texture shows one texel a
// pixel of the game's 512 wide picture from its left edge: an icon each 56 texels from 8, the
// monitor 16 texels wider than seven of them, about the middle of the picture (measured: with 2
// rows its left edge at 192.8, and from 8 rows the selected slot in the middle).
inline constexpr float kVendorStripY0 = 372.0f / 480;
inline constexpr float kVendorStripY1 = 458.0f / 480;
inline constexpr float kVendorStripStep = 56.0f;
inline constexpr int kVendorStripMostShown = 7;
// From 8 rows the strip scrolls: eleven icons from -100 texels, the selected one the sixth.
inline constexpr int kVendorScrollRows = 8;

// The strip monitor's width in texels, for `count` rows.
inline float vendor_strip_width(int count) {
    return 16.0f + kVendorStripStep * static_cast<float>(std::min(count, kVendorStripMostShown));
}

// What the pointer is on, on the vendor's screen.
enum class VendorSpot {
    None,  // nothing the mouse can use
    Buy,   // the left monitor: Cross
    Exit,  // the right monitor: Triangle
    Item,  // an icon of the strip
};

// What vendor_hit() finds under the pointer.
struct VendorHit {
    VendorSpot spot = VendorSpot::None;  // None when nothing usable is there
    int steps = 0;                       // for an icon: the d-pad's steps to it, right for more
};

// What is under the pointer (x, y, fractions of the picture) on the vendor's screen, with `count`
// rows, `cursor` the selected one and `scroll` the strip's slide.
inline VendorHit vendor_hit(float x, float y, int count, int cursor, int scroll) {
    VendorHit h;

    // The two monitors with the buttons.
    if (kVendorBuy.contains(x, y)) {
        h.spot = VendorSpot::Buy;
        return h;
    }

    // The exit monitor, on the other side.
    if (kVendorExit.contains(x, y)) {
        h.spot = VendorSpot::Exit;
        return h;
    }

    // No rows, or off the strip's monitor: nothing.
    if (count <= 0 || cursor < 0 || cursor >= count || y < kVendorStripY0 || y > kVendorStripY1) {
        return h;
    }

    const float width = vendor_strip_width(count);
    const float tx = x * kScreenWidth - (kScreenWidth - width) * 0.5f;

    // Left or right of the monitor.
    if (tx < 0.0f || tx > width) {
        return h;
    }

    // Few rows: one icon each from 8 texels, the strip still.
    if (count < kVendorScrollRows) {
        const float at = (tx - 8.0f) / kVendorStripStep;
        const int i = static_cast<int>(std::floor(at));

        // Only on an icon there is.
        if (at >= 0.0f && i < count) {
            h.spot = VendorSpot::Item;
            h.steps = i - cursor;
        }

        return h;
    }

    // Many rows: the slot under the pointer, the selected one at slot 5.
    const float at = (tx - static_cast<float>(scroll) + 100.0f - 4.0f) / kVendorStripStep;
    const int k = static_cast<int>(std::floor(at));

    // Only on one of the eleven slots.
    if (at >= 0.0f && k <= 10) {
        h.spot = VendorSpot::Item;
        h.steps = k - 5;
    }

    return h;
}

// The d-pad's step from row `cursor` toward row `target` of `count`: kLeft, kRight, or 0 there.
// From 8 rows the strip wraps round, so the shorter way.
inline std::uint16_t vendor_step(int cursor, int target, int count) {
    // There already, or rows that make no sense.
    if (cursor == target || count <= 0) {
        return 0;
    }

    // Few rows: no wrapping.
    if (count < kVendorScrollRows) {
        return target > cursor ? kRight : kLeft;
    }

    // The steps to the right, wrapped into 0..count - 1; the shorter way wins, right on a tie.
    const int right = ((target - cursor) % count + count) % count;

    return right <= count - right ? kRight : kLeft;
}

// ---- rac1's lists under the mouse ----

// The most rows of a list the mouse reads: Help's history holds up to 150.
inline constexpr int kRac1MaxRows = 160;

// The middles of a list's rows in the widget, from its top, as the game drew them.
struct RowCentres {
    std::array<float, kRac1MaxRows> at{};
    int count = 0;
};

// Adds the next row's middle.
inline void add_centre(RowCentres& c, float y) {
    // No room past the most.
    if (c.count < kRac1MaxRows) {
        c.at[static_cast<std::size_t>(c.count++)] = y;
    }
}

// The row nearest the point among the rows' middles, -1 off the widget or with no rows. Past the
// first or the last row the point counts for that one.
inline int nearest_row(const Rect& r, const RowCentres& c, float py) {
    // Off the widget, or nothing drawn.
    if (c.count <= 0 || r.h <= 0 || !std::isfinite(py) || py < static_cast<float>(r.y)
        || py >= static_cast<float>(r.y) + static_cast<float>(r.h)) {
        return -1;
    }

    const float y = py - static_cast<float>(r.y);
    int best = 0;

    // The rows go down the widget: the next one is nearer once past the middle between two.
    while (best + 1 < c.count
           && y >= (c.at[static_cast<std::size_t>(best)] + c.at[static_cast<std::size_t>(best + 1)])
                       * 0.5f) {
        ++best;
    }

    return best;
}

// The font's height of a text list as the game picks it: 14 with flag 4, 10 with flag 8, which
// wins, else 12.
inline int rac1_font_size(std::uint32_t flags) {
    // The small font is asked last, so it wins.
    if ((flags & 8u) != 0) {
        return 10;
    }

    return (flags & 4u) != 0 ? 14 : 12;
}

// Rows spread over the widget (draw_menu_choice_list, draw_cheats_menu, draw_sound_menu,
// render_localized_ui_entry_list): the game divides the height in whole pixels, so the steps are
// that many apart; row i's middle is (i + 1) steps down.
inline RowCentres spread_rows(const Rect& r, int count, const std::uint8_t* subtexts = nullptr) {
    RowCentres c;
    const int n = std::clamp(count, 0, kRac1MaxRows);

    // Nothing to spread.
    if (n == 0 || r.h <= 0) {
        return c;
    }

    const int step = r.h / (n + 1);
    int line = 1;

    // A second line under a row takes a step of its own.
    for (int i = 0; i < n; ++i) {
        add_centre(c, static_cast<float>(step * line));
        ++line;

        if (subtexts != nullptr && subtexts[i] != 0) {
            ++line;
        }
    }

    return c;
}

// The pointer's row, held against small moves back and forth over the edge between two rows: it
// changes only once the pointer is clearly inside another row, `margin` pixels past the edge.
// `hit` is the row at a height. A click takes the row it is on at once.
template <class Hit>
int stable_row(int previous, float py, float margin, bool click, Hit hit) {
    const int raw = hit(py);

    // A click, a first row, off the list, or the same row: that row.
    if (click || previous < 0 || raw < 0 || raw == previous || margin <= 0.0f) {
        return raw;
    }

    // Still within the margin of the row before: stay on it.
    if (hit(py - margin) == previous || hit(py + margin) == previous) {
        return previous;
    }

    return raw;
}

// How far past the edge between two rows the pointer goes before the other row is taken: three
// pixels of the game's screen, a quarter of a row at most.
inline float row_margin(const RowCentres& c, int row) {
    // One row or none: no edge between rows.
    if (c.count < 2 || row < 0 || row >= c.count) {
        return 3.0f;
    }

    const int other = row + 1 < c.count ? row + 1 : row - 1;
    const float gap =
        std::fabs(c.at[static_cast<std::size_t>(other)] - c.at[static_cast<std::size_t>(row)]);

    return std::min(3.0f, gap * 0.25f);
}

// The slot of the pause Quick Select's ring under the point (draw_pause_ring): eight slots round
// the middle, the first at the top, clockwise; -1 off every slot. `previous`, when a slot, is
// kept while the pointer is within a little more of it.
inline int ring_slot(const Rect& r, float px, float py, int previous = -1) {
    const float radius = static_cast<float>(std::min(r.w, r.h)) * 0.5f - 40.0f;
    int best = -1;
    float best_d = 1.0e30f;

    // A ring too small to have slots round a middle.
    if (radius <= 0.0f) {
        return -1;
    }

    // Each slot is 36 pixels square; the nearest one's.
    for (int i = 0; i < 8; ++i) {
        const float a = static_cast<float>(i) * 0.7853982f - 1.5707964f;
        const float x =
            static_cast<float>(r.x) + static_cast<float>(r.w) * 0.5f + std::cos(a) * radius;
        const float y =
            static_cast<float>(r.y) + static_cast<float>(r.h) * 0.5f + std::sin(a) * radius;
        const float dx = std::fabs(px - x);
        const float dy = std::fabs(py - y);
        const float d = std::max(dx, dy);

        // The slot it was on holds a little past its edge.
        if (i == previous && d <= 22.0f) {
            return i;
        }

        if (d <= 19.0f && d < best_d) {
            best = i;
            best_d = d;
        }
    }

    return best;
}

}  // namespace kbm
