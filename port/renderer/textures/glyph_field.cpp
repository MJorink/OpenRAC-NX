// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

#include "renderer/textures/glyph_field.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <vector>

#include "common/parallel.h"

namespace openrac::renderer {
namespace {

constexpr int kScale = kGlyphFieldScale;
constexpr int kReach = 2 * kScale;  // the field's texels to where it is clamped
constexpr int kFar = kReach + 1;    // farther than that, only known to be farther

using Bytes = std::unique_ptr<std::uint8_t[]>;

Bytes bytes(int w, int h) {
    return std::make_unique_for_overwrite<std::uint8_t[]>(
        static_cast<std::size_t>(w) * static_cast<std::size_t>(h)
    );
}

std::size_t at(int w, int y) { return static_cast<std::size_t>(w) * static_cast<std::size_t>(y); }

// Runs body(begin, end) over [0, n) in bands, on the threads of common/parallel.h.
void in_bands(int n, const std::function<void(int, int)>& body) {
    constexpr int kBands = 16;
    parallel::for_each(kBands, [&](std::size_t band) {
        const int begin =
            static_cast<int>(static_cast<long long>(n) * static_cast<int>(band) / kBands);
        const int end =
            static_cast<int>(static_cast<long long>(n) * (static_cast<int>(band) + 1) / kBands);
        if (begin < end) {
            body(begin, end);
        }
    });
}

// The largest alpha in the 5 x 5 texels around each: along the rows, then down the columns.
Bytes largest_nearby(const std::uint8_t* alpha, int w, int h) {
    Bytes rows = bytes(w, h), out = bytes(w, h);
    for (int y = 0; y < h; ++y) {
        const std::uint8_t* from = &alpha[at(w, y)];
        for (int x = 0; x < w; ++x) {
            std::uint8_t most = 0;
            for (int i = std::max(x - 2, 0); i <= std::min(x + 2, w - 1); ++i) {
                most = std::max(most, from[i]);
            }
            rows[at(w, y) + static_cast<std::size_t>(x)] = most;
        }
    }
    for (int y = 0; y < h; ++y) {
        std::uint8_t* to = &out[at(w, y)];
        std::fill_n(to, w, std::uint8_t{0});
        for (int j = std::max(y - 2, 0); j <= std::min(y + 2, h - 1); ++j) {
            const std::uint8_t* from = &rows[at(w, j)];
            for (int x = 0; x < w; ++x) {
                to[x] = std::max(to[x], from[x]);
            }
        }
    }
    return out;
}

// Catmull-Rom weights of the four texels around a place `t` past the second.
std::array<float, 4> cubic_weights(float t) {
    const float t2 = t * t;
    const float t3 = t2 * t;
    return {
        (-t3 + 2.0f * t2 - t) * 0.5f,
        (3.0f * t3 - 5.0f * t2 + 2.0f) * 0.5f,
        (-3.0f * t3 + 4.0f * t2 + t) * 0.5f,
        (t3 - t2) * 0.5f,
    };
}

// The field's columns fall between source texels c and c + 1 in runs of kScale, the first run
// (c = -1) starting this many columns before the field: the rows below keep the whole runs.
constexpr int kLead = kScale / 2;

// Where in its run the field's texel `k` lies between the two source texels.
constexpr float place(int k) { return (static_cast<float>(k) + 0.5f) / kScale; }

// One source row at the field's columns.
struct WideRow {
    std::vector<float> cubic;  // the alpha through the cubic
    std::vector<float> most;   // the larger of the two texels'
    std::vector<float> local;  // the nearby largest alpha, bilinear
};

void widen(const std::uint8_t* alpha, const std::uint8_t* local, int w, WideRow& out) {
    static const auto kWeights = [] {
        std::array<std::array<float, kScale>, 4> by_texel{};
        for (int k = 0; k < kScale; ++k) {
            const std::array<float, 4> weights = cubic_weights(place(k));
            for (std::size_t i = 0; i < 4; ++i) {
                by_texel[i][static_cast<std::size_t>(k)] = weights[i];
            }
        }
        return by_texel;
    }();
    const std::size_t size = static_cast<std::size_t>((w + 1) * kScale);
    out.cubic.resize(size);
    out.most.resize(size);
    out.local.resize(size);
    for (int run = 0; run <= w; ++run) {
        const int c = run - 1;
        const auto texel = [&](const std::uint8_t* row, int x) {
            return static_cast<float>(row[std::clamp(x, 0, w - 1)]);
        };
        const float a0 = texel(alpha, c - 1), a1 = texel(alpha, c), a2 = texel(alpha, c + 1),
                    a3 = texel(alpha, c + 2);
        const float l0 = texel(local, c), l1 = texel(local, c + 1);
        const float larger = std::max(a1, a2);
        float* cubic = &out.cubic[static_cast<std::size_t>(run * kScale)];
        float* most = &out.most[static_cast<std::size_t>(run * kScale)];
        float* near = &out.local[static_cast<std::size_t>(run * kScale)];
        for (int k = 0; k < kScale; ++k) {
            const auto i = static_cast<std::size_t>(k);
            cubic[k] = kWeights[0][i] * a0 + kWeights[1][i] * a1 + kWeights[2][i] * a2
                       + kWeights[3][i] * a3;
            most[k] = larger;
            near[k] = l0 * (1.0f - place(k)) + l1 * place(k);
        }
    }
}

// The glyphs' opacity (`shade`) and shape (`inside`, 0 or 1) in the field's rows [begin, end).
// The shape: at least half as opaque as the glyph is nearby (a source texel's 5 x 5 neighbourhood),
// so a font that fades its glyphs downwards in their alpha keeps its lower part and one that does
// not keeps its weight; below a 32nd of opaque is always outside. It is read through a Catmull-Rom
// cubic of the alpha, not the bilinear filter: a bilinear edge bends at every source texel, so a
// 16-pixel glyph drawn large gets lumpy curves (the save list's planet names). The cubic's curves
// are smooth across texels, and it passes through every texel, so thin strokes, accents and the TM
// sign keep their weight.
void shape(
    const std::uint8_t* alpha,
    const std::uint8_t* local,
    int src_w,
    int src_h,
    float opaque,
    int begin,
    int end,
    std::uint8_t* shade,
    std::uint8_t* inside
) {
    const int w = src_w * kScale;
    std::array<WideRow, 4> rows;  // the source rows around the field's, from one above
    int held = -2;                // the source row above the field's that `rows` is for
    const float least = opaque / 32.0f;
    for (int y = begin; y < end; ++y) {
        const int run = (y + kLead) / kScale;
        const int y0 = run - 1;
        const float fy = place((y + kLead) % kScale);
        if (y0 != held) {
            const int keep = y == begin ? 0 : 3;  // the next row's are these moved up by one
            if (keep != 0) {
                std::rotate(rows.begin(), rows.begin() + 1, rows.end());
            }
            for (int j = keep; j < 4; ++j) {
                const int from = std::clamp(y0 - 1 + j, 0, src_h - 1);
                widen(&alpha[at(src_w, from)], &local[at(src_w, from)], src_w,
                      rows[static_cast<std::size_t>(j)]);
            }
            held = y0;
        }
        const std::array<float, 4> weights = cubic_weights(fy);
        const float w0 = weights[0], w1 = weights[1], w2 = weights[2], w3 = weights[3];
        const float* __restrict c0 = &rows[0].cubic[kLead];
        const float* __restrict c1 = &rows[1].cubic[kLead];
        const float* __restrict c2 = &rows[2].cubic[kLead];
        const float* __restrict c3 = &rows[3].cubic[kLead];
        const float* __restrict m1 = &rows[1].most[kLead];
        const float* __restrict m2 = &rows[2].most[kLead];
        const float* __restrict l1 = &rows[1].local[kLead];
        const float* __restrict l2 = &rows[2].local[kLead];
        std::uint8_t* __restrict to_shade = &shade[at(w, y)];
        std::uint8_t* __restrict to_inside = &inside[at(w, y)];
        for (int x = 0; x < w; ++x) {
            const float a = w0 * c0[x] + w1 * c1[x] + w2 * c2[x] + w3 * c3[x];
            // The glyph's own opacity here, from the nearest opaque-enough texel of the four (so it
            // holds up to the edge instead of fading with the filter).
            const float n1 = m1[x], n2 = m2[x];
            const float near = n1 < n2 ? n2 : n1;
            const float half = (l1[x] * (1.0f - fy) + l2[x] * fy) * 0.5f;
            const float edge = half < least ? least : half;
            const float twice = a * 2.0f;
            const float held_up = near < twice ? near : twice;
            const float in_glyph = a < held_up ? held_up : a;
            const float own = (a >= edge ? in_glyph : near) / opaque;
            const float above = own < 0.0f ? 0.0f : own;
            const float share = above > 1.0f ? 1.0f : above;
            to_shade[x] = static_cast<std::uint8_t>(static_cast<std::int32_t>(share * 255.0f + 0.5f));
            to_inside[x] = a >= edge ? 1 : 0;
        }
    }
}

// The squared distance of every texel to the nearest one where `inside` is `set`, exact up to
// kReach texels; a farther one is kFar^2, only known to be farther. The field needs no more (its
// value is clamped there). A texel's distance is the least dx^2 + dy^2 over the set texels, so the
// columns' nearest dy^2 first, then the least dx^2 + column within reach along each row: whole
// numbers, the same as the full transform's, and all of them fit a byte.
Bytes distance_squared(const std::uint8_t* inside, std::uint8_t set, int w, int h) {
    static_assert(kFar * kFar + kReach * kReach < 256);
    Bytes column = bytes(w, h);
    // Columns, a band of them on each thread: down, then up.
    in_bands(w, [&](int x0, int x1) {
        const int n = x1 - x0;
        std::vector<std::uint8_t> run(static_cast<std::size_t>(n), std::uint8_t{kFar});
        std::uint8_t* __restrict r = run.data();
        const auto step = [set](std::uint8_t in, std::uint8_t last) {
            const auto next = static_cast<std::uint8_t>(last + 1);
            const std::uint8_t near = next < kFar ? next : std::uint8_t{kFar};
            return in == set ? std::uint8_t{0} : near;
        };
        for (int y = 0; y < h; ++y) {
            const std::uint8_t* __restrict in = &inside[at(w, y) + static_cast<std::size_t>(x0)];
            std::uint8_t* __restrict to = &column[at(w, y) + static_cast<std::size_t>(x0)];
            for (int x = 0; x < n; ++x) {
                r[x] = step(in[x], r[x]);
                to[x] = r[x];
            }
        }
        std::fill(run.begin(), run.end(), std::uint8_t{kFar});
        for (int y = h - 1; y >= 0; --y) {
            const std::uint8_t* __restrict in = &inside[at(w, y) + static_cast<std::size_t>(x0)];
            std::uint8_t* __restrict to = &column[at(w, y) + static_cast<std::size_t>(x0)];
            for (int x = 0; x < n; ++x) {
                r[x] = step(in[x], r[x]);
                const std::uint8_t dy = r[x] < to[x] ? r[x] : to[x];
                to[x] = static_cast<std::uint8_t>(dy * dy);
            }
        }
    });
    // Rows, a band of them on each thread, with columns that are far on either side of each.
    Bytes out = bytes(w, h);
    in_bands(h, [&](int y0, int y1) {
        const int n = w;  // the bytes written below may not alias it
        std::vector<std::uint8_t> wide(
            static_cast<std::size_t>(n + 2 * kReach), std::uint8_t{kFar * kFar}
        );
        for (int y = y0; y < y1; ++y) {
            std::memcpy(&wide[kReach], &column[at(w, y)], static_cast<std::size_t>(w));
            const std::uint8_t* __restrict row = &wide[kReach];
            std::uint8_t* __restrict best = &out[at(w, y)];
            std::memcpy(best, row, static_cast<std::size_t>(w));
            for (int dx = 1; dx <= kReach; ++dx) {
                const auto across = static_cast<std::uint8_t>(dx * dx);
                for (int x = 0; x < n; ++x) {
                    const std::uint8_t a = row[x - dx], b = row[x + dx];
                    const std::uint8_t nearer = a < b ? a : b, was = best[x];
                    const auto by_side = static_cast<std::uint8_t>(nearer + across);
                    best[x] = by_side < was ? by_side : was;
                }
            }
        }
    });
    return out;
}

}  // namespace

Rgba8Image glyph_field(const Rgba8Image& source, float opaque) {
    const int src_w = source.width, src_h = source.height;
    const int w = src_w * kScale, h = src_h * kScale;
    // Only the alpha is filtered: the field is made from it alone.
    Bytes alpha = bytes(src_w, src_h);
    for (std::size_t i = 0, n = at(src_w, src_h); i < n; ++i) {
        alpha[i] = source.pixels[i * 4 + 3];
    }
    const Bytes local = largest_nearby(alpha.get(), src_w, src_h);
    Bytes shade = bytes(w, h), inside = bytes(w, h);
    in_bands(h, [&](int begin, int end) {
        shape(alpha.get(), local.get(), src_w, src_h, opaque, begin, end, shade.get(), inside.get());
    });
    const Bytes to_inside = distance_squared(inside.get(), 1, w, h);
    const Bytes to_outside = distance_squared(inside.get(), 0, w, h);
    // The field's value by squared distance, outside the glyphs and inside.
    std::array<std::array<std::uint8_t, 256>, 2> value{};
    for (int d = 0; d <= kFar * kFar; ++d) {
        const float distance = std::sqrt(static_cast<float>(d));
        for (int in = 0; in < 2; ++in) {
            const float v = 0.5f + (in != 0 ? distance : -distance) / (2.0f * kReach);
            value[static_cast<std::size_t>(in)][static_cast<std::size_t>(d)] =
                static_cast<std::uint8_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f);
        }
    }
    Rgba8Image out(w, h);
    in_bands(h, [&](int begin, int end) {
        std::uint8_t* to = &out.pixels[at(w, begin) * 4];
        const std::uint8_t *in = inside.get(), *red = shade.get();
        const std::uint8_t* squared[2] = {to_inside.get(), to_outside.get()};
        for (std::size_t i = at(w, begin), last = at(w, end); i < last; ++i, to += 4) {
            to[0] = red[i];
            to[3] = value[in[i]][squared[in[i]][i]];
        }
    });
    return out;
}

}  // namespace openrac::renderer
