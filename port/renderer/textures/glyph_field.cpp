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
#include "common/ps2_lanes.h"

#ifdef __aarch64__
#include <arm_neon.h>
#endif

namespace openrac::renderer {
namespace {

constexpr int kScale = kGlyphFieldScale;
constexpr int kReach = 2 * kScale;  // the field's texels to where it is clamped
constexpr int kFar = kReach + 1;    // farther than that, only known to be farther

// Four floats and sixteen bytes at once (GCC's and Clang's vectors: NEON on the Switch, SSE on a PC).
using Floats = float __attribute__((vector_size(16)));
using Ints = std::int32_t __attribute__((vector_size(16)));
using Lanes = std::uint8_t __attribute__((vector_size(16)));
constexpr int kLanes = 16;
static_assert(kScale == 4 && kReach <= kLanes);

template <typename Vector, typename From>
Vector load(const From* from) {
    Vector v;
    std::memcpy(&v, from, sizeof v);
    return v;
}

template <typename Vector, typename To>
void store(To* to, Vector v) { std::memcpy(to, &v, sizeof v); }

template <typename Vector>
Vector lesser(Vector a, Vector b) { return a < b ? a : b; }

// The low bytes of four numbers. (GCC takes a converted vector apart, a number at a time.)
void store_bytes(std::uint8_t* to, Ints v) {
    const auto b = (Lanes)v;
    const auto low = (Ints)__builtin_shufflevector(b, b, 0, 4, 8, 12, 0, 4, 8, 12, 0, 4, 8, 12, 0, 4, 8, 12);
    std::memcpy(to, &low, 4);
}

// Four bytes as numbers.
Floats load_bytes(const std::uint8_t* from) {
    Ints four{};
    std::memcpy(&four, from, 4);
    constexpr Lanes zero{};
    const auto wide = __builtin_shufflevector((Lanes)four, zero, 0, 16, 16, 16, 1, 16, 16, 16, 2, 16, 16, 16, 3, 16, 16, 16);
    return __builtin_convertvector((Ints)wide, Floats);
}

Lanes all(int value) { return Lanes{} + static_cast<std::uint8_t>(value); }

// Whether every byte is zero.
bool none(Lanes v) {
    const auto words = (std::uint64_t __attribute__((vector_size(16))))v;
    return (words[0] | words[1]) == 0;
}

using Bytes = std::unique_ptr<std::uint8_t[]>;

Bytes bytes(int w, int h) {
    return std::make_unique_for_overwrite<std::uint8_t[]>(
        static_cast<std::size_t>(w) * static_cast<std::size_t>(h)
    );
}

std::size_t at(int w, int y) { return static_cast<std::size_t>(w) * static_cast<std::size_t>(y); }

// Runs body(begin, end) over [0, n) in bands, on the threads of common/parallel.h, rounding to the nearest in each.
// (Only there: the first call starts the pool's threads, and they keep the rounding of the thread that does.) (Few: a band makes the rows
// above its first again.)
void in_bands(int n, const std::function<void(int, int)>& body) {
    constexpr int kBands = 8;
    parallel::for_each(kBands, [&](std::size_t band) {
        const int begin =
            static_cast<int>(static_cast<long long>(n) * static_cast<int>(band) / kBands);
        const int end =
            static_cast<int>(static_cast<long long>(n) * (static_cast<int>(band) + 1) / kBands);
        if (begin < end) {
            const ps2::lanes::NearestRounding whichever_thread;  // the pool's cut toward zero, the worker does not
            body(begin, end);
        }
    });
}

// The largest alpha in the 5 x 5 texels around each: along the rows, then down the columns.
Bytes largest_nearby(const std::uint8_t* alpha, int w, int h) {
    Bytes rows = bytes(w, h), out = bytes(w, h);
    std::vector<std::uint8_t> wide(static_cast<std::size_t>(w + 4));  // a row with room on either side
    for (int y = 0; y < h; ++y) {
        std::memcpy(&wide[2], &alpha[at(w, y)], static_cast<std::size_t>(w));
        const std::uint8_t* __restrict from = wide.data();
        std::uint8_t* __restrict to = &rows[at(w, y)];
        for (int x = 0; x < w; ++x) {
            const std::uint8_t a = std::max(from[x], from[x + 1]), b = std::max(from[x + 3], from[x + 4]);
            const std::uint8_t sides = std::max(a, b);
            to[x] = std::max(sides, from[x + 2]);
        }
    }
    for (int y = 0; y < h; ++y) {
        std::uint8_t* __restrict to = &out[at(w, y)];
        std::fill_n(to, w, std::uint8_t{0});
        for (int j = std::max(y - 2, 0); j <= std::min(y + 2, h - 1); ++j) {
            const std::uint8_t* __restrict from = &rows[at(w, j)];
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

// One source row at the field's columns, a run in each.
struct WideRow {
    std::vector<Floats> cubic;        // the alpha through the cubic
    std::vector<Floats> local;        // half the nearby largest alpha, bilinear
    std::vector<Floats> most;         // the larger of the two texels', four times
    std::vector<std::uint8_t> blank;  // whether both texels are 0
    std::vector<std::uint8_t> alpha, near;  // what it is made from (widen)
};

void widen(const std::uint8_t* alpha, const std::uint8_t* local, int w, WideRow& out) {
    static const auto kWeights = [] {
        std::array<Floats, 4> by_texel{};
        for (int k = 0; k < kScale; ++k) {
            const std::array<float, 4> weights = cubic_weights(place(k));
            for (std::size_t i = 0; i < 4; ++i) {
                by_texel[i][k] = weights[i];
            }
        }
        return by_texel;
    }();
    constexpr Floats kPast{place(0), place(1), place(2), place(3)};
    const auto size = static_cast<std::size_t>(w + 1);
    out.cubic.resize(size);
    out.local.resize(size);
    out.most.resize(size);
    out.blank.resize(size);
    // Both rows with their end texels again beyond them, as far as a run reads.
    constexpr int kBeyond = 2;
    const auto padded = [&](const std::uint8_t* row, std::vector<std::uint8_t>& to) {
        to.resize(size + 2 * kBeyond + kScale);
        std::memset(to.data(), row[0], kBeyond);
        std::memcpy(&to[kBeyond], row, static_cast<std::size_t>(w));
        std::memset(&to[static_cast<std::size_t>(kBeyond + w)], row[w - 1], to.size() - static_cast<std::size_t>(kBeyond + w));
    };
    padded(alpha, out.alpha);
    padded(local, out.near);
    const std::uint8_t *from = out.alpha.data(), *nearby = &out.near[1];  // the run's texels c - 1 and c
    for (std::size_t i = 0; i < size; ++i, ++from, ++nearby) {
        out.blank[i] = (from[1] | from[2]) == 0;
        if ((nearby[0] | nearby[1]) == 0) {  // the cubic's four texels are all among those
            out.cubic[i] = out.local[i] = out.most[i] = Floats{};
            continue;
        }
        const Floats l = load_bytes(nearby) * 0.5f;
        out.local[i] = l[0] * (1.0f - kPast) + l[1] * kPast;
        if ((from[0] | from[1] | from[2] | from[3]) == 0) {
            out.cubic[i] = out.most[i] = Floats{};
            continue;
        }
        const Floats a = load_bytes(from);
        out.cubic[i] = kWeights[0] * a[0] + kWeights[1] * a[1] + kWeights[2] * a[2] + kWeights[3] * a[3];
        out.most[i] = Floats{} + std::max(a[1], a[2]);
    }
}

// The glyphs' opacity (`shade`) and shape (`inside`, 0 or 255) in the field's rows [begin, end), both
// `stride` apart.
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
    int stride,
    std::uint8_t* shade,
    std::uint8_t* inside
) {
    const int w = src_w * kScale;
    std::array<WideRow, 4> rows;  // the source rows around the field's, from one above
    int held = -2;                // the source row above the field's that `rows` is for
    const Floats least = Floats{} + opaque / 32.0f, one = Floats{} + 1.0f, full = Floats{} + 128.0f;
    const bool power = opaque == 128.0f;  // then no division: 255 / 128 is exact
    // A line of whole runs, from kLead before the field's first texel.
    std::vector<std::uint8_t> shade_line(static_cast<std::size_t>(w + kScale)), inside_line(shade_line.size());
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
        const Floats *c0 = rows[0].cubic.data(), *c1 = rows[1].cubic.data(), *c2 = rows[2].cubic.data(),
                     *c3 = rows[3].cubic.data(), *l1 = rows[1].local.data(), *l2 = rows[2].local.data(),
                     *m1 = rows[1].most.data(), *m2 = rows[2].most.data();
        const std::uint8_t *b1 = rows[1].blank.data(), *b2 = rows[2].blank.data();
        std::uint8_t *to_shade = shade_line.data(), *to_inside = inside_line.data();
        for (std::size_t i = 0, runs = at(src_w, 1) + 1; i < runs; ++i, to_shade += kScale, to_inside += kScale) {
            // Between four texels of 0 there is no glyph: what the cubic brings in from farther ones is
            // less than `least` (their weights' products above 0 come to a 50th).
            if ((b1[i] & b2[i]) != 0) {
                std::memset(to_shade, 0, kScale);
                std::memset(to_inside, 0, kScale);
                continue;
            }
            const Floats a = w0 * c0[i] + w1 * c1[i] + w2 * c2[i] + w3 * c3[i];
            // The glyph's own opacity here, from the nearest opaque-enough texel of the four (so it
            // holds up to the edge instead of fading with the filter).
            const Floats near = m1[i] < m2[i] ? m2[i] : m1[i];
            const Floats half = l1[i] * (1.0f - fy) + l2[i] * fy;
            const Floats edge = half < least ? least : half;
            const Floats held_up = lesser(near, a * 2.0f);
            const Floats in_glyph = a < held_up ? held_up : a;
            const Floats shown = a >= edge ? in_glyph : near;
            // (Never below 0: `near` is not, and `a` not where it is at the edge or above.)
            const Floats share = power ? lesser(shown, full) * (255.0f / 128.0f) : lesser(shown / opaque, one) * 255.0f;
            store_bytes(to_shade, __builtin_convertvector(share + 0.5f, Ints));
            store_bytes(to_inside, (Ints)(a >= edge));
        }
        std::memcpy(&shade[at(stride, y)], &shade_line[kLead], static_cast<std::size_t>(w));
        std::memcpy(&inside[at(stride, y)], &inside_line[kLead], static_cast<std::size_t>(w));
    }
}

// The field's value outside the glyphs by squared distance; 0 from kReach on. Inside it is 255 less.
using Values = std::array<std::uint8_t, kReach * kReach>;

// The values of sixteen texels: `inside` 0 or 255 in each.
Lanes look_up(const Values& values, Lanes inside, Lanes squared) {
#ifdef __aarch64__
    static_assert(sizeof(Values) == 64);
    return (Lanes)vqtbl4q_u8(vld1q_u8_x4(values.data()), (uint8x16_t)squared) ^ inside;
#else
    Lanes out{};
    for (int i = 0; i < kLanes; ++i) {
        out[i] = squared[i] < values.size() ? values[squared[i]] : 0;
    }
    return out ^ inside;
#endif
}

// Sixteen texels: `red`, nothing in green and blue, `alpha`.
void write_texels(std::uint8_t* to, Lanes red, Lanes alpha) {
#ifdef __aarch64__
    vst4q_u8(to, (uint8x16x4_t{{(uint8x16_t)red, vdupq_n_u8(0), vdupq_n_u8(0), (uint8x16_t)alpha}}));
#else
    for (int i = 0; i < kLanes; ++i) {
        to[i * 4] = red[i];
        to[i * 4 + 1] = to[i * 4 + 2] = 0;
        to[i * 4 + 3] = alpha[i];
    }
#endif
}

// The field's rows [begin, end) from its opacity and shape (`stride` apart, a multiple of kLanes).
//
// The squared distance of a texel to the nearest one of the other kind, exact up to kReach texels; a
// farther one is kFar^2, only known to be farther. The field needs no more (its value is clamped
// there). It is the least dx^2 + dy^2 over the other kind's texels, so the columns' nearest dy^2
// first, over the rows within reach of these, then the least dx^2 + column within reach along each
// row: whole numbers, the same as the full transform's, and all of them fit a byte.
void finish_rows(
    const std::uint8_t* shade,
    const std::uint8_t* inside,
    int w,
    int h,
    int stride,
    const Values& values,
    int begin,
    int end,
    std::uint8_t* pixels
) {
    static_assert(kFar * kFar + kReach * kReach < 256);
    const int line = stride + 2 * kLanes;  // with columns that are far on either side
    const int top = std::max(begin - kReach, 0), bottom = std::min(end + kReach, h);
    const auto size = at(line, end - begin);
    // By column: to the nearest texel inside, and to the nearest outside.
    std::vector<std::uint8_t> to_inside(size, std::uint8_t{kFar * kFar}), to_outside(size, std::uint8_t{kFar * kFar});
    std::vector<Lanes> run_in(static_cast<std::size_t>(stride / kLanes), all(kFar)), run_out(run_in);
    const Lanes far = all(kFar);
    const auto step = [&](int y, int x) {
        const auto i = static_cast<std::size_t>(x / kLanes);
        const Lanes in = load<Lanes>(&inside[at(stride, y) + static_cast<std::size_t>(x)]);
        run_in[i] = lesser(run_in[i] + all(1), far) & ~in;
        run_out[i] = lesser(run_out[i] + all(1), far) & in;
        return i;
    };
    for (int y = top; y < end; ++y) {
        for (int x = 0; x < stride; x += kLanes) {
            const std::size_t i = step(y, x);
            if (y >= begin) {
                const std::size_t to = at(line, y - begin) + static_cast<std::size_t>(kLanes + x);
                store(&to_inside[to], run_in[i]);
                store(&to_outside[to], run_out[i]);
            }
        }
    }
    std::fill(run_in.begin(), run_in.end(), far);
    std::fill(run_out.begin(), run_out.end(), far);
    for (int y = bottom - 1; y >= begin; --y) {
        for (int x = 0; x < stride; x += kLanes) {
            const std::size_t i = step(y, x);
            if (y < end) {
                const std::size_t to = at(line, y - begin) + static_cast<std::size_t>(kLanes + x);
                const Lanes in = lesser(run_in[i], load<Lanes>(&to_inside[to]));
                const Lanes out = lesser(run_out[i], load<Lanes>(&to_outside[to]));
                store(&to_inside[to], in * in);
                store(&to_outside[to], out * out);
            }
        }
    }
    const Lanes beyond = all(kFar * kFar);
    // Along a row from `row`: whole blocks with nothing in reach are passed over.
    const auto nearest = [&](const std::uint8_t* row) {
        Lanes best = load<Lanes>(row);
        if (none(lesser(load<Lanes>(row - kReach), load<Lanes>(row + kReach)) ^ beyond) && none(best ^ beyond)) {
            return best;
        }
        for (int dx = 1; dx <= kReach; ++dx) {
            const Lanes sides = lesser(load<Lanes>(row - dx), load<Lanes>(row + dx));
            best = lesser(best, sides + all(dx * dx));
        }
        return best;
    };
    for (int y = begin; y < end; ++y) {
        std::uint8_t* in_row = &to_inside[at(line, y - begin) + kLanes];
        std::uint8_t* out_row = &to_outside[at(line, y - begin) + kLanes];
        // Past the field's last column there is nothing of either kind.
        std::memset(in_row + w, kFar * kFar, static_cast<std::size_t>(stride - w));
        std::memset(out_row + w, kFar * kFar, static_cast<std::size_t>(stride - w));
        for (int x = 0; x < w; x += kLanes) {
            const Lanes in = load<Lanes>(&inside[at(stride, y) + static_cast<std::size_t>(x)]);
            const Lanes red = load<Lanes>(&shade[at(stride, y) + static_cast<std::size_t>(x)]);
            const Lanes outer = nearest(in_row + x);
            if (none(in | red) && none(outer ^ beyond)) {
                continue;  // the image is made of zeros
            }
            const Lanes squared = none(in) ? outer : in != 0 ? nearest(out_row + x) : outer;
            const Lanes alpha = look_up(values, in, squared);
            std::uint8_t* to = &pixels[(at(w, y) + static_cast<std::size_t>(x)) * 4];
            if (x + kLanes <= w) {
                write_texels(to, red, alpha);
            } else {
                std::array<std::uint8_t, kLanes * 4> last;
                write_texels(last.data(), red, alpha);
                std::memcpy(to, last.data(), static_cast<std::size_t>(w - x) * 4);
            }
        }
    }
}

}  // namespace

Rgba8Image glyph_field(const Rgba8Image& source, float opaque) {
    const int src_w = source.width, src_h = source.height;
    const int w = src_w * kScale, h = src_h * kScale;
    const int stride = (w + kLanes - 1) / kLanes * kLanes;
    // Only the alpha is filtered: the field is made from it alone.
    Bytes alpha = bytes(src_w, src_h);
    for (std::size_t i = 0, n = at(src_w, src_h); i < n; ++i) {
        alpha[i] = source.pixels[i * 4 + 3];
    }
    const Bytes local = largest_nearby(alpha.get(), src_w, src_h);
    Bytes shade = bytes(stride, h), inside = bytes(stride, h);
    in_bands(h, [&](int begin, int end) {
        for (int y = begin; y < end; ++y) {
            std::memset(&shade[at(stride, y) + static_cast<std::size_t>(w)], 0, static_cast<std::size_t>(stride - w));
            std::memset(&inside[at(stride, y) + static_cast<std::size_t>(w)], 0, static_cast<std::size_t>(stride - w));
        }
        shape(alpha.get(), local.get(), src_w, src_h, opaque, begin, end, stride, shade.get(), inside.get());
    });
    Values values{};
    in_bands(1, [&](int, int) {  // for its rounding
        for (std::size_t d = 0; d < values.size(); ++d) {
            const float v = 0.5f - std::sqrt(static_cast<float>(d)) / (2.0f * kReach);
            values[d] = static_cast<std::uint8_t>(v * 255.0f + 0.5f);
        }
    });
    Rgba8Image out(w, h);
    in_bands(h, [&](int begin, int end) {
        finish_rows(shade.get(), inside.get(), w, h, stride, values, begin, end, out.pixels.data());
    });
    return out;
}

}  // namespace openrac::renderer
