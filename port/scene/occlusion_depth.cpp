// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
#include "scene/occlusion_depth.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef __aarch64__
#include <arm_neon.h>
#endif

namespace openrac::scene {
namespace {

// Closer than this to the camera's plane a point has no use on the screen.
constexpr float kNearest = 0.25f;

// A box must be behind the terrain by this part of its distance.
constexpr float kMargin = 1.001f;

// Four floats at once (GCC's and Clang's vectors: NEON on the Switch, SSE on a PC).
using Lanes = float __attribute__((vector_size(16)));

Lanes load(const float* from) {
    Lanes v;
    std::memcpy(&v, from, sizeof v);
    return v;
}

void store(float* to, Lanes v) { std::memcpy(to, &v, sizeof v); }

Lanes lesser(Lanes a, Lanes b) { return a < b ? a : b; }
Lanes greater(Lanes a, Lanes b) { return a > b ? a : b; }

// The greatest and the least of four numbers.
float greatest(Lanes v) {
#ifdef __aarch64__
    return vmaxvq_f32((float32x4_t)v);
#else
    return std::max(std::max(v[0], v[1]), std::max(v[2], v[3]));
#endif
}

float smallest(Lanes v) {
#ifdef __aarch64__
    return vminvq_f32((float32x4_t)v);
#else
    return std::min(std::min(v[0], v[1]), std::min(v[2], v[3]));
#endif
}

// The first cell whose centre is at or past a place on the screen's axis (not negative).
int cell_from(float at) { return static_cast<int>(at + 0.5f); }

}  // namespace

void OcclusionDepth::begin(const renderer::Mat4& view_projection) {
    for (std::size_t c = 0; c < 4; ++c) {
        const float x = view_projection[c * 4], y = view_projection[c * 4 + 1];
        const float w = view_projection[c * 4 + 3];
        m_cells[c * 4] = (x + w) * (0.5f * kWidth);
        m_cells[c * 4 + 1] = (y + w) * (0.5f * kHeight);
        m_cells[c * 4 + 2] = c == 3 ? 1.0f : 0.0f;
        m_cells[c * 4 + 3] = w;
    }
    std::fill(m_near.begin(), m_near.end(), 0.0f);
    m_ready = false;
}

void OcclusionDepth::add(
    std::span<const Point> positions,
    std::span<const std::uint32_t> indices,
    const renderer::Mat4& matrix
) {
    const renderer::Mat4 m = renderer::multiply(m_cells, matrix);
    const Lanes m0 = load(&m[0]), m1 = load(&m[4]), m2 = load(&m[8]), m3 = load(&m[12]);
    if (m_screen.size() < positions.size()) {
        m_screen.resize(positions.size());
    }
    for (std::size_t i = 0; i < positions.size(); ++i) {
        const Point& p = positions[i];
        const Lanes at = m0 * p[0] + m1 * p[1] + m2 * p[2] + m3;
        // Left out with every triangle of it, by its 1 / w of 0.
        store(m_screen[i].data(), at[3] > kNearest ? at * (1.0f / at[3]) : Lanes{});
    }
    const Lanes zero{};
    const Lanes edge{float(kWidth), float(kHeight), 0.0f, 0.0f};
    for (std::size_t t = 0; t + 2 < indices.size(); t += 3) {
        const Point& a = m_screen[indices[t]];
        const Point* b = &m_screen[indices[t + 1]];
        const Point* c = &m_screen[indices[t + 2]];
        const Lanes va = load(a.data()), vb = load(b->data()), vc = load(c->data());
        const Lanes least = lesser(lesser(va, vb), vc), most = greater(greater(va, vb), vc);
        const Lanes low = greater(least, zero), high = lesser(most, edge);
        // The cells whose centres lie in the bounds.
        const float left = low[0], bottom = low[1], right = high[0], top = high[1];
        if (!(least[2] > 0.0f) || !(left < right) || !(bottom < top)) {
            continue;
        }
        const int x0 = cell_from(left), x1 = cell_from(right);
        const int y0 = cell_from(bottom), y1 = cell_from(top);
        if (x0 >= x1 || y0 >= y1) {
            continue;
        }
        float area = (vb[0] - va[0]) * (vc[1] - va[1]) - (vb[1] - va[1]) * (vc[0] - va[0]);
        if (area < 0.0f) {
            std::swap(b, c);
            area = -area;
        }
        if (!(area > 1.0e-4f)) {
            continue;
        }
        // 1 / w over the screen, less what it changes from a cell's centre to its corners; never
        // more than at the triangle's nearest corner.
        const float over = 1.0f / area;
        const float bx = (*b)[0] - a[0], by = (*b)[1] - a[1], bz = (*b)[2] - a[2];
        const float cx = (*c)[0] - a[0], cy = (*c)[1] - a[1], cz = (*c)[2] - a[2];
        const float dx = (bz * cy - cz * by) * over;
        const float dy = (cz * bx - bz * cx) * over;
        const float slack = 0.5f * (std::abs(dx) + std::abs(dy));
        const float nearest = most[2];
        // Where a row's centres cross each edge: x = at + slope * row; the triangle is left of the
        // rising edges and right of the falling ones. One with both ends alike bounds no row.
        Lanes left_at = Lanes{} + left, left_slope{}, right_at = Lanes{} + right, right_slope{};
        const std::array<const Point*, 4> corner{&a, b, c, &a};
        for (std::size_t e = 0; e < 3; ++e) {
            const Point* p = corner[e];
            const Point* q = corner[e + 1];
            if ((*q)[1] == (*p)[1]) {
                continue;
            }
            const bool rising = (*q)[1] > (*p)[1];
            // From its lower end, so that the triangle past the edge finds the same crossings.
            if (!rising) {
                std::swap(p, q);
            }
            const float slope = ((*q)[0] - (*p)[0]) / ((*q)[1] - (*p)[1]);
            const float at = (*p)[0] + slope * (0.5f - (*p)[1]);
            // (Not (rising ? right_at : left_at)[e]: GCC writes that to a copy.)
            if (rising) {
                right_at[e] = at;
                right_slope[e] = slope;
            } else {
                left_at[e] = at;
                left_slope[e] = slope;
            }
        }
        const Lanes steps{0.0f, 1.0f, 2.0f, 3.0f};
        const Lanes limit = Lanes{} + nearest;
        for (int y = y0; y < y1; ++y) {
            // The stretch of the row's centres inside the edges.
            const auto fy = static_cast<float>(y);
            const Lanes begins = left_at + left_slope * fy, ends = right_at + right_slope * fy;
            const float from = greatest(begins), to = smallest(ends);
            if (!(from < to)) {
                continue;
            }
            const int first = cell_from(from), end = cell_from(to);
            if (first >= end) {
                continue;
            }
            float* row = &m_near[static_cast<std::size_t>(y) * kWidth];
            const float base = a[2] + dy * (fy + 0.5f - a[1]) + dx * (0.5f - a[0]) - slack;
            // Whole lanes. Only the first and the last can hold cells outside the stretch: those get 0,
            // which no cell is less than, and so stay as they are.
            const auto depth_at = [&](Lanes at) { return lesser(base + dx * at, limit); };
            const auto keep = [row](int x, Lanes z) { store(row + x, greater(z, load(row + x))); };
            const Lanes in_from = Lanes{} + static_cast<float>(first);
            const Lanes in_to = Lanes{} + static_cast<float>(end);
            const Lanes four = Lanes{} + 4.0f;
            int x = first & ~3;
            const int last = (end - 1) & ~3;
            Lanes at = static_cast<float>(x) + steps;
            if (x == last) {
                keep(x, ((at >= in_from) & (at < in_to)) ? depth_at(at) : zero);
                continue;
            }
            keep(x, at >= in_from ? depth_at(at) : zero);
            for (x += 4, at += four; x < last; x += 4, at += four) {
                keep(x, depth_at(at));
            }
            keep(last, at < in_to ? depth_at(at) : zero);
        }
    }
}

void OcclusionDepth::merge(const OcclusionDepth& other) {
    for (std::size_t i = 0; i < m_near.size(); i += 4) {
        store(&m_near[i], greater(load(&m_near[i]), load(&other.m_near[i])));
    }
}

void OcclusionDepth::finish() {
    // Along the rows, then the columns. Past the screen's edge there is nothing to see.
    for (int y = 0; y < kHeight; ++y) {
        const float* in = &m_near[static_cast<std::size_t>(y) * kWidth];
        float* out = &m_across[static_cast<std::size_t>(y) * kWidth];
        out[0] = std::min(in[0], in[1]);
        int x = 1;
        for (; x + 4 < kWidth; x += 4) {
            store(out + x, lesser(lesser(load(in + x - 1), load(in + x)), load(in + x + 1)));
        }
        for (; x < kWidth - 1; ++x) {
            out[x] = std::min(std::min(in[x - 1], in[x]), in[x + 1]);
        }
        out[kWidth - 1] = std::min(in[kWidth - 2], in[kWidth - 1]);
    }
    static_assert(kWidth % 4 == 0);
    for (int y = 0; y < kHeight; ++y) {
        const float* above = &m_across[static_cast<std::size_t>(std::max(y - 1, 0)) * kWidth];
        const float* in = &m_across[static_cast<std::size_t>(y) * kWidth];
        const float* below = &m_across[static_cast<std::size_t>(std::min(y + 1, kHeight - 1)) * kWidth];
        float* out = &m_kept[static_cast<std::size_t>(y) * kWidth];
        for (int x = 0; x < kWidth; x += 4) {
            store(out + x, lesser(lesser(load(above + x), load(in + x)), load(below + x)));
        }
    }
    m_ready = true;
}

bool OcclusionDepth::hidden(const renderer::Vec3& low, const renderer::Vec3& high) const {
    if (!m_ready) {
        return false;
    }
    // The corners four at a time, each of x, y and w in lanes of its own: those of the low z, then the high.
    const Lanes xs{low[0], high[0], low[0], high[0]}, ys{low[1], low[1], high[1], high[1]};
    const auto corners = [&](std::size_t row) {
        const Lanes side = xs * m_cells[row] + ys * m_cells[4 + row];
        return std::array<Lanes, 2>{
            side + (low[2] * m_cells[8 + row] + m_cells[12 + row]),
            side + (high[2] * m_cells[8 + row] + m_cells[12 + row])
        };
    };
    const std::array<Lanes, 2> w = corners(3);
    if (!(smallest(lesser(w[0], w[1])) > kNearest)) {
        return false;
    }
    const std::array<Lanes, 2> over{1.0f / w[0], 1.0f / w[1]}, x = corners(0), y = corners(1);
    const Lanes xa = x[0] * over[0], xb = x[1] * over[1], ya = y[0] * over[0], yb = y[1] * over[1];
    const float left = smallest(lesser(xa, xb)), right = greatest(greater(xa, xb));
    const float bottom = smallest(lesser(ya, yb)), top = greatest(greater(ya, yb));
    if (!(left < kWidth) || !(right >= 0.0f) || !(bottom < kHeight) || !(top >= 0.0f)) {
        return false;  // outside the screen, or not a number: the camera's planes decide
    }
    const int x0 = static_cast<int>(std::max(left, 0.0f));
    const int x1 = static_cast<int>(std::min(right, float(kWidth - 1)));
    const int y0 = static_cast<int>(std::max(bottom, 0.0f));
    const int y1 = static_cast<int>(std::min(top, float(kHeight - 1)));
    const float nearest = greatest(greater(over[0], over[1])) * kMargin;
    for (int line = y0; line <= y1; ++line) {
        const float* row = &m_kept[static_cast<std::size_t>(line) * kWidth];
        int at = x0;
        for (; at + 3 <= x1; at += 4) {
            if (!(smallest(load(row + at)) > nearest)) {
                return false;
            }
        }
        for (; at <= x1; ++at) {
            if (!(row[at] > nearest)) {
                return false;
            }
        }
    }
    return true;
}

}  // namespace openrac::scene
