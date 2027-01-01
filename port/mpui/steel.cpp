// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Draws the frames and panels of Deadlocked through the pen declared in steel.h.

#include "mpui/steel.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace {

using Pen = openrac_steel_pen;
using Box = openrac_steel_box;

constexpr float kScreenWide = 512.0f;
constexpr float kScreenHigh = 416.0f;

constexpr std::uint32_t kEdge = 0x80808080u;
constexpr std::uint32_t kEdgeShadow = 0x40000000u;
constexpr std::uint32_t kLight = 0x80C8C8C8u;
constexpr std::uint32_t kBolt = 0x3EC8C8C8u;
constexpr std::uint32_t kGroove = 0x25000000u;
constexpr std::uint32_t kPlate = 0x58060654u;
constexpr std::uint32_t kBehindPlate = 0x58000000u;
constexpr std::uint32_t kBehindPiece = 0x80000000u;

// Where a shape hangs from its corner of the frame, and its colour.
struct Hung {
    float x, y;
    std::uint32_t rgba;
};

constexpr std::array<Hung, OPENRAC_STEEL_SHAPES> kHung{{
    {1.0f, 0.0f, OPENRAC_STEEL_TRACE},
    {-4.0f, 0.0f, kBolt},
    {1.0f, -5.0f, kBolt},
    {1.0f, 0.0f, kGroove},
    {1.0f, 0.0f, kGroove},
    {1.0f, 0.0f, kGroove},
    {1.0f, 0.0f, kGroove},
    {29.0f, 29.0f, kPlate},
    {1.0f, 0.0f, OPENRAC_STEEL_TRACE},
    {0.0f, 1.0f, OPENRAC_STEEL_TRACE},
    {-1.0f, 5.0f, kBolt},
    {4.0f, 0.0f, kBolt},
    {-29.0f, -29.0f, kPlate},
    {0.0f, 1.0f, OPENRAC_STEEL_TRACE},
    {0.0f, 1.0f, kGroove},
    {0.0f, 1.0f, kGroove},
    {0.0f, 1.0f, kGroove},
    {0.0f, 1.0f, kGroove},
    {0.0f, 1.0f, kGroove},
}};

struct Point {
    float x, y;
};

std::uint32_t faded(std::uint32_t rgba, float share) {
    const float alpha = static_cast<float>(rgba >> 24) * std::clamp(share, 0.0f, 1.0f);

    return (rgba & 0xFFFFFFu) | static_cast<std::uint32_t>(alpha + 0.5f) << 24;
}

void fill(const Pen& pen, float l, float t, float r, float b, std::uint32_t rgba) {
    // A frame smaller than its corner pieces has no room for a straight trace.
    if (r <= l || b <= t || rgba >> 24 == 0) {
        return;
    }

    const float x[4] = {l, r, l, r};
    const float y[4] = {t, t, b, b};
    const std::uint32_t colours[4] = {rgba, rgba, rgba, rgba};
    pen.quad(pen.user, x, y, colours);
}

// Fills the convex outline `at`, each point in the colour `tone` gives it.
template <std::size_t N, typename Tone>
void polygon(const Pen& pen, const std::array<Point, N>& at, Tone&& tone) {
    for (std::size_t n = 1; n + 1 < N; n += 2) {
        const std::array<Point, 4> four{at[n], at[n + 1], at[0], n + 2 < N ? at[n + 2] : at[n + 1]};
        float x[4];
        float y[4];
        std::uint32_t colours[4];

        for (std::size_t k = 0; k < 4; ++k) {
            x[k] = four[k].x;
            y[k] = four[k].y;
            colours[k] = tone(four[k]);
        }

        pen.quad(pen.user, x, y, colours);
    }
}

// The outline of `box` with its corners cut: `x` across, `top` and `bottom` down, 0 for a whole one.
std::array<Point, 8> cut_corners(const Box& box, float x, float top, float bottom) {
    const float over = top > 0.0f ? x : 0.0f;
    const float under = bottom > 0.0f ? x : 0.0f;

    return {{
        {box.left, box.top + top},
        {box.left + over, box.top},
        {box.right - over, box.top},
        {box.right, box.top + top},
        {box.right, box.bottom - bottom},
        {box.right - under, box.bottom},
        {box.left + under, box.bottom},
        {box.left, box.bottom - bottom},
    }};
}

void edge(const Pen& pen, float l, float t, float r, float b, float open) {
    const float x = 2.0f * pen.across;
    const float y = 2.0f * pen.down;
    fill(pen, l + x, t + y, r + x, b + y, faded(kEdgeShadow, open));
    fill(pen, l, t, r, b, faded(kEdge, open));
}

}  // namespace

void openrac_steel_frame(const Pen* pen, const Box* box, float open, unsigned bolts) {
    if (open <= 0.0f) {
        return;
    }

    const float px = pen->across;
    const float py = pen->down;
    const float l = box->left;
    const float t = box->top;
    const float r = box->right;
    const float b = box->bottom;

    // The plate, lighter at its top left, with 8 pixels cut off each corner.
    const auto grey = [&](Point at) {
        const float u = (at.x - l) / std::max(r - l, 1.0f);
        const float v = (at.y - t) / std::max(b - t, 1.0f);
        const float tone = (96.0f - 16.0f * u) * (1.0f - v) + (64.0f - 16.0f * u) * v;
        const auto c = static_cast<std::uint32_t>(tone + 0.5f);

        return faded(0x70000000u | c << 16 | c << 8 | c, open);
    };
    const auto plate = cut_corners(*box, 8.0f * px, 8.0f * py, 8.0f * py);

    if ((bolts & OPENRAC_STEEL_BACKED) != 0) {
        polygon(*pen, plate, [open](Point) { return faded(kBehindPlate, open); });
    }

    polygon(*pen, plate, grey);

    // The four edges come from one screen away.
    const float away_x = (1.0f - open) * kScreenWide * px;
    const float away_y = (1.0f - open) * kScreenHigh * py;
    const float hx = 1.3f * px;
    const float hy = 1.4f * py;
    const float ex = 7.7f * px;
    const float ey = 8.3f * py;
    edge(*pen, l - hx, t + ey + away_y, l + hx, b - ey + away_y, open);
    edge(*pen, r - hx, t + ey - away_y, r + hx, b - ey - away_y, open);
    edge(*pen, l + ex + away_x, t - hy, r - ex + away_x, t + hy, open);
    edge(*pen, l + ex - away_x, b - hy, r - ex - away_x, b + hy, open);

    // The corner pieces come in slantwise, their straight traces with them.
    const float slant_x = (1.0f - open) * 0.5f * kScreenWide * px;
    const float slant_y = (1.0f - open) * 0.5f * kScreenHigh * 1.33333f * py;
    const float lx = l - slant_x;
    const float ly = t - slant_y;
    const float rx = r + slant_x;
    const float ry = b + slant_y;
    const float w = r - l;
    const float h = b - t;
    const std::uint32_t trace = faded(OPENRAC_STEEL_TRACE, open);
    const std::uint32_t groove = faded(kGroove, open);

    if ((bolts & OPENRAC_STEEL_BOLTS_LEFT) != 0) {
        fill(*pen, lx + 82.0f * px, ly - 6.4f * py, lx + w - 38.0f * px, ly - 5.4f * py, trace);
        fill(*pen, lx - 6.0f * px, ly + 81.0f * py, lx - 5.0f * px, ly + h - 31.0f * py, trace);
    }
    if ((bolts & OPENRAC_STEEL_BOLTS_RIGHT) != 0) {
        fill(*pen, rx - w + 38.0f * px, ry + 5.4f * py, rx - 82.0f * px, ry + 6.4f * py, trace);
        fill(*pen, rx + 5.0f * px, ry - h + 31.0f * py, rx + 6.0f * px, ry - 81.0f * py, trace);
        fill(*pen, rx + 5.5f * px, ry - 6.5f * py, rx + 10.5f * px, ry - 5.5f * py, groove);
        fill(*pen, rx - 7.5f * px, ry + 5.5f * py, rx - 6.5f * px, ry + 10.5f * py, groove);
    }

    const auto shape = [&](int n, std::uint32_t rgba) {
        const bool right = n >= OPENRAC_STEEL_FIRST_RIGHT;
        const Hung& hung = kHung[static_cast<std::size_t>(n)];

        pen->shape(
            pen->user,
            n,
            (right ? rx : lx) + hung.x * px,
            (right ? ry : ly) + hung.y * py,
            faded(rgba, open)
        );
    };

    for (int n = 0; pen->shape != nullptr && n < OPENRAC_STEEL_SHAPES; ++n) {
        const unsigned side =
            n >= OPENRAC_STEEL_FIRST_RIGHT ? OPENRAC_STEEL_BOLTS_RIGHT : OPENRAC_STEEL_BOLTS_LEFT;
        const std::uint32_t rgba = kHung[static_cast<std::size_t>(n)].rgba;

        if ((bolts & side) == 0) {
            continue;
        }
        if ((bolts & OPENRAC_STEEL_BACKED) != 0 && rgba != kGroove) {
            shape(n, kBehindPiece);
        }

        shape(n, rgba);
    }
}

void openrac_steel_recess(const Pen* pen, const Box* box, std::uint32_t rgba, float open) {
    const float px = pen->across;
    const float py = pen->down;
    const float r = box->right + px;
    const float b = box->bottom + py;
    const std::uint32_t shadow = faded(0x80000000u, open);
    fill(*pen, box->left, box->top, box->right, box->bottom, faded(rgba, open));
    fill(*pen, box->left + px, b, r + px, b + py, shadow);
    fill(*pen, r, box->top + py, r + px, b + py, shadow);
}

void openrac_steel_band(const Pen* pen, const Box* box, int cut, float open) {
    const std::uint32_t rgba = faded(OPENRAC_STEEL_BAND, open);
    const float down = 5.0f * pen->down;
    const auto outline =
        cut_corners(*box, 5.5f * pen->across, cut == 2 ? down : 0.0f, cut == 1 ? down : 0.0f);
    polygon(*pen, outline, [rgba](Point) { return rgba; });
}

void openrac_steel_selected(const Pen* pen, const Box* box, float strength) {
    const float px = pen->across;
    const float py = pen->down;
    const float l = box->left;
    const float t = box->top;
    const float r = box->right;
    const float b = box->bottom;
    const float x[4] = {l, r, l, r};
    const float y[4] = {t, t, b, b};
    const std::uint32_t red[4] = {
        faded(0x600A0936u, strength),
        faded(0x6015136Du, strength),
        faded(0x6015136Du, strength),
        faded(0x601F1CA3u, strength),
    };
    pen->quad(pen->user, x, y, red);

    const std::uint32_t white = faded(OPENRAC_STEEL_EDGE, strength);
    const float ex = 2.6f * px;
    const float ey = 2.0f * py;
    fill(*pen, l - ex, t, l, b, white);
    fill(*pen, r, t, r + ex, b, white);
    fill(*pen, l - ex, t - ey, r + ex, t, white);
    fill(*pen, l - ex, b, r + ex, b + ey, white);

    // The light corners, on a row with room for them.
    if (r - l < 24.0f * px || b - t < 10.0f * py) {
        return;
    }

    const std::uint32_t light[4] = {white, white, white, white};
    const float w = 5.0f * px;
    const float h = 5.0f * py;
    const Point first{l + 2.0f * px, t + 3.0f * py};
    const Point last{r - 2.0f * px, b - 3.0f * py};
    const float ax[4] = {first.x, first.x + w, first.x, first.x};
    const float ay[4] = {first.y, first.y, first.y + h, first.y + h};
    const float bx[4] = {last.x, last.x - w, last.x, last.x};
    const float by[4] = {last.y, last.y, last.y - h, last.y - h};
    pen->quad(pen->user, ax, ay, light);
    pen->quad(pen->user, bx, by, light);
}

void openrac_steel_message(const Pen* pen, const Box* box, float head, float foot, float open) {
    const float px = pen->across;
    const float py = pen->down;
    const std::uint32_t light = faded(kLight, open);
    polygon(*pen, cut_corners(*box, 7.0f * px, 6.0f * py, 6.0f * py), [light](Point) {
        return light;
    });
    const float l = box->left + 3.0f * px;
    const float r = box->right - 3.0f * px;
    const float t = box->top + 2.5f * py;
    const float b = box->bottom - 3.5f * py;
    const Box upper{l, t, r, t + head};
    const Box lower{l, b - foot, r, b};
    openrac_steel_band(pen, &upper, 2, open);
    openrac_steel_band(pen, &lower, 1, open);
    fill(*pen, l, upper.bottom, r, lower.top, faded(0x80606060u, open));
}
