// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

#include "assets/geometry/rac5_silhouette.h"

#include <algorithm>
#include <cmath>

namespace openrac::assets::rac5 {
namespace {

constexpr int kSide = Silhouette::kSide;
constexpr f32 kScale = static_cast<f32>(kSide) / static_cast<f32>(Silhouette::kGameSide);

// The part of the picture that each copy adds to it, in 128ths (seen in game code: the colour
// 0xFF6F6F6F, halved).
constexpr int kCopied = 0x6F >> 1;
// The alpha of what is there, the game's 1.0.
constexpr int kOpaque = 0x80;

// Where the pixel across `x` and down `y` is in a plane.
constexpr std::size_t at(int x, int y) {
    return static_cast<std::size_t>(y) * static_cast<std::size_t>(kSide)
           + static_cast<std::size_t>(x);
}

// Twice the area of the triangle a, b, (x, y), with its sign.
f32 side_of(const std::array<f32, 2>& a, const std::array<f32, 2>& b, f32 x, f32 y) {
    return (b[0] - a[0]) * (y - a[1]) - (x - a[0]) * (b[1] - a[1]);
}

// The pixels whose middles lie from `low` to `high`, first and last, in the picture.
std::array<int, 2> pixels_between(f32 low, f32 high) {
    constexpr f32 kMost = static_cast<f32>(kSide);

    return {
        static_cast<int>(std::ceil(std::clamp(low, 0.0f, kMost) - 0.5f)),
        std::min(static_cast<int>(std::floor(std::clamp(high, 0.0f, kMost) - 0.5f)), kSide - 1)
    };
}

// Adds the game's part of each of the `count` pixels `from` to those at `to`, and keeps the bits of
// `mask`. The two do not overlap.
void add_copied(u8* to, const u8* from, int count, int mask) {
    for (int n = 0; n < count; n++) {
        const int sum = to[n] + from[n] * kCopied / 128;

        to[n] = static_cast<u8>(std::min(sum, 0xFF) & mask);
    }
}

}  // namespace

void Silhouette::Box::take(const Box& other) {
    if (other.empty()) {
        return;
    }

    if (empty()) {
        *this = other;
        return;
    }

    left = std::min(left, other.left);
    top = std::min(top, other.top);
    right = std::max(right, other.right);
    bottom = std::max(bottom, other.bottom);
}

Silhouette::Box Silhouette::Box::moved(int across, int down) const {
    return {
        std::max(left + across, 0),
        std::max(top + down, 0),
        std::min(right + across, kSide),
        std::min(bottom + down, kSide)
    };
}

Silhouette::Silhouette(int bits) : m_cover(at(0, kSide)), m_mask(0xFF << (8 - bits) & 0xFF) {
    m_colour.fill(Plane(at(0, kSide)));
}

void Silhouette::clear() {
    for (int row = m_box.top; row < m_box.bottom; row++) {
        const auto clear_row = [&](Plane& plane) {
            std::fill_n(&plane[at(m_box.left, row)], m_box.right - m_box.left, u8{0});
        };

        clear_row(m_cover);
        std::ranges::for_each(m_colour, clear_row);
    }

    m_box = {};
    m_empty = true;
}

void Silhouette::fill(const std::array<std::array<f32, 2>, 3>& corners, const Colour& colour) {
    std::array<std::array<f32, 2>, 3> c = corners;

    for (auto& corner : c) {
        // A corner that is no place on the picture: the triangle has none either.
        if (!std::isfinite(corner[0]) || !std::isfinite(corner[1])) {
            return;
        }

        corner = {corner[0] * kScale, corner[1] * kScale};
    }

    // Both ways round are drawn: from here on the inside is where the sides are positive.
    if (side_of(c[0], c[1], c[2][0], c[2][1]) < 0.0f) {
        std::swap(c[1], c[2]);
    }

    const auto [left, right] = std::minmax({c[0][0], c[1][0], c[2][0]});
    const auto [top, bottom] = std::minmax({c[0][1], c[1][1], c[2][1]});
    const std::array<int, 2> columns = pixels_between(left, right);
    const std::array<int, 2> rows = pixels_between(top, bottom);

    m_box.take({columns[0], rows[0], columns[1] + 1, rows[1] + 1});

    for (int row = rows[0]; row <= rows[1]; row++) {
        const f32 y = static_cast<f32>(row) + 0.5f;

        for (int column = columns[0]; column <= columns[1]; column++) {
            const f32 x = static_cast<f32>(column) + 0.5f;

            // The pixel's middle is inside all three sides, or on one.
            if (side_of(c[0], c[1], x, y) >= 0.0f && side_of(c[1], c[2], x, y) >= 0.0f
                && side_of(c[2], c[0], x, y) >= 0.0f) {
                m_cover[at(column, row)] = 1;
                m_empty = false;

                for (std::size_t part = 0; part < colour.size(); part++) {
                    m_colour[part][at(column, row)] = static_cast<u8>(colour[part] & m_mask);
                }
            }
        }
    }
}

void Silhouette::spread(int pixels) {
    const int reach = pixels * kSide / kGameSide;
    const std::array<std::array<int, 2>, 4> moves{
        {{-reach, 0}, {reach, 0}, {0, -reach}, {0, reach}}
    };

    // Each copy is of the picture that the one before it left.
    for (const auto& [across, down] : moves) {
        const Box to = m_box.moved(across, down);

        if (to.empty()) {
            continue;
        }

        const int count = to.right - to.left;

        for (Plane& part : m_colour) {
            for (int n = 0; n < to.bottom - to.top; n++) {
                // Downwards the last row comes first: a row is copied before it changes.
                const int y = down > 0 ? to.bottom - 1 - n : to.top + n;
                std::array<u8, kSide> row{};

                std::copy_n(&part[at(to.left - across, y - down)], count, row.begin());
                add_copied(&part[at(to.left, y)], row.data(), count, m_mask);
            }
        }

        m_box.take(to);
    }
}

std::vector<u8> Silhouette::rgba() const {
    // Three pixels by three, each as much as the others.
    constexpr int kWindow = 9;
    std::vector<u8> out(at(0, kSide) * 4);

    if (m_box.empty()) {
        return out;
    }

    // One more on every side than what is there, but not the outermost pixels.
    const int left = std::max(m_box.left - 1, 1);
    const int right = std::min(m_box.right + 1, kSide - 1);
    const int top = std::max(m_box.top - 1, 1);
    const int bottom = std::min(m_box.bottom + 1, kSide - 1);

    // A row of the picture, `times` as strong and smoothed.
    using Row = std::array<u8, kSide>;
    const auto smooth = [&](const Plane& plane, int y, int times) {
        const u8* const above = &plane[at(0, y - 1)];
        const u8* const here = &plane[at(0, y)];
        const u8* const below = &plane[at(0, y + 1)];
        std::array<u16, kSide> sums{};
        Row row{};

        // Down first, then across.
        for (int x = left - 1; x <= right; x++) {
            sums[x] = static_cast<u16>(above[x] + here[x] + below[x]);
        }

        for (int x = left; x < right; x++) {
            const int sum = sums[x - 1] + sums[x] + sums[x + 1];

            row[x] = static_cast<u8>(static_cast<u16>(sum * times) / kWindow);
        }

        return row;
    };

    for (int y = top; y < bottom; y++) {
        const Row red = smooth(m_colour[0], y, 1);
        const Row green = smooth(m_colour[1], y, 1);
        const Row blue = smooth(m_colour[2], y, 1);
        const Row cover = smooth(m_cover, y, kOpaque);

        u8* const to = &out[at(0, y) * 4];

        for (int x = left; x < right; x++) {
            to[x * 4] = red[x];
            to[x * 4 + 1] = green[x];
            to[x * 4 + 2] = blue[x];
            to[x * 4 + 3] = cover[x];
        }
    }

    return out;
}

}  // namespace openrac::assets::rac5
