// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// common/ps2_float.h's arithmetic on four lanes at once, bit for bit the same, for the animation
// evaluator's matrices and blends (most of a pose's time on the Switch).
//
// While no operand's exponent is above kHigh, no product or sum of the few in a row here reaches 255,
// where the console's floats go on and IEEE's end, and what is left to match is:
//  - every result cut toward zero: the processor's own rounding mode (CutRounding), with denormals
//    as zero, as an exponent of 0 is; a result too small is a zero of its sign on both;
//  - the adder, which first drops the smaller operand's bits more than one place below the larger
//    one's last bit: masked off here before the processor adds.
// Larger operands go through ps2_float.h. The code is the compiler's vector extension,
// the same on every computer: the host's test (tests/ps2_lanes_test.cpp) checks what the Switch
// runs, and OPENRAC_POSE_VERIFY checks it there.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

#if defined(__x86_64__)
#include <immintrin.h>
#endif

#include "common/ps2_float.h"

namespace openrac::ps2::lanes {

// Whether this computer has the four lanes (else: the scalar functions).
#if defined(__aarch64__) || defined(__x86_64__)
constexpr bool kAvailable = true;
#else
constexpr bool kAvailable = false;
#endif

// How the thread's float arithmetic rounds while this lives: cut toward zero with denormals as zero, or to the
// nearest with denormals kept. The switches are memory barriers.
class Rounding {
  public:
    Rounding(const Rounding&) = delete;
    Rounding& operator=(const Rounding&) = delete;

  protected:
#if defined(__aarch64__)
    explicit Rounding(bool cut) {
        __asm__ volatile("mrs %0, fpcr" : "=r"(m_before) : : "memory");
        set((m_before & ~kCut) | (cut ? kCut : 0));
    }
    ~Rounding() {
        set(m_before);
    }

  private:
    static constexpr std::uint64_t kCut = std::uint64_t{7} << 22;  // FZ, RMode: toward zero
    static void set(std::uint64_t value) {
        __asm__ volatile("msr fpcr, %0" : : "r"(value) : "memory");
    }
    std::uint64_t m_before = 0;
#elif defined(__x86_64__)
    explicit Rounding(bool cut) : m_before(_mm_getcsr()) {
        set((m_before & ~kCut) | (cut ? kCut : 0));
    }
    ~Rounding() {
        set(m_before);
    }

  private:
    static constexpr unsigned kCut = 0xE040;  // toward zero, results and operands flushed
    static void set(unsigned value) {
        __asm__ volatile("ldmxcsr %0" : : "m"(value) : "memory");
    }
    unsigned m_before = 0;
#else
    explicit Rounding(bool) {}
    ~Rounding() {}
#endif
};

// The functions below need it. They are never inlined, so the compiler moves none of their arithmetic out of it.
class CutRounding : public Rounding {
  public:
    CutRounding() : Rounding(true) {}
};

// As the render worker rounds. The pool's threads round as the game's, which started them, does: toward zero.
class NearestRounding : public Rounding {
  public:
    NearestRounding() : Rounding(false) {}
};

using U4 = std::uint32_t __attribute__((vector_size(16)));
using S4 = std::int32_t __attribute__((vector_size(16)));
using F4 = float __attribute__((vector_size(16)));

// The largest exponent the lanes take: a product of two has at most 216, three such sums at most 219.
constexpr u32 kHigh = 171;

[[gnu::always_inline]] inline U4 load(const V4& v) {
    U4 r;
    std::memcpy(&r, v.data(), 16);
    return r;
}

[[gnu::always_inline]] inline V4 store(U4 v) {
    V4 r;
    std::memcpy(r.data(), &v, 16);
    return r;
}

[[gnu::always_inline]] inline U4 all(u32 x) {
    return U4{x, x, x, x};
}

// Lanes with an exponent above kHigh, as nonzero bits.
[[gnu::always_inline]] inline U4 outside(U4 x) {
    return reinterpret_cast<U4>((x << 1) > (kHigh << 24 | 0xFF'FFFF));
}

[[gnu::always_inline]] inline bool any(U4 x) {
    std::uint64_t half[2];
    std::memcpy(half, &x, 16);
    return (half[0] | half[1]) != 0;
}

[[gnu::always_inline]] inline U4 mul(U4 a, U4 b) {
    return reinterpret_cast<U4>(reinterpret_cast<F4>(a) * reinterpret_cast<F4>(b));
}

// `x` without the bits the adder drops from it beside an operand whose exponent is `above` higher:
// none up to 1 above, above - 1 of them up to 24, all but the sign from 25 on.
[[gnu::always_inline]] inline U4 dropped(U4 x, S4 above) {
    const S4 places = (((above - 1) & (above > 0)) | (above > 24)) & 31;
    return x & (~U4{} << reinterpret_cast<U4>(places));
}

[[gnu::always_inline]] inline U4 add(U4 a, U4 b) {
    const S4 d = reinterpret_cast<S4>((a << 1) >> 24) - reinterpret_cast<S4>((b << 1) >> 24);
    return reinterpret_cast<U4>(
        reinterpret_cast<F4>(dropped(a, -d)) + reinterpret_cast<F4>(dropped(b, d))
    );
}

// ---- What the evaluator computes. Each `_scalar` is what the one without must equal. ----

// `rows` through the matrix `m`, as the evaluator's macro-mode code forms them: the first three as
// directions, m0 x + m1 y + m2 z, the last as a point, the same + m3 x 1.0; every sum in that order.
inline std::array<V4, 4> transform_scalar(
    const std::array<V4, 4>& m, const std::array<V4, 4>& rows
) {
    std::array<V4, 4> out;
    for (std::size_t i = 0; i < 4; ++i) {
        for (std::size_t k = 0; k < 4; ++k) {
            u32 r = ps2::add(ps2::mul(m[0][k], rows[i][0]), ps2::mul(m[1][k], rows[i][1]));
            r = ps2::add(r, ps2::mul(m[2][k], rows[i][2]));
            out[i][k] = i == 3 ? ps2::add(r, ps2::mul(m[3][k], kOne)) : r;
        }
    }
    return out;
}

// Within a CutRounding.
[[gnu::noinline]] inline void transform(
    const std::array<V4, 4>& m, const std::array<V4, 4>& rows, std::array<V4, 4>& out
) {
    const U4 m0 = load(m[0]), m1 = load(m[1]), m2 = load(m[2]), m3 = load(m[3]);
    const U4 r[4] = {load(rows[0]), load(rows[1]), load(rows[2]), load(rows[3])};
    // A row's last lane is not read: a class's bind matrices hold anything there.
    constexpr U4 kRead = {~0u, ~0u, ~0u, 0};
    if (any(outside(m0) | outside(m1) | outside(m2) | outside(m3)
            | ((outside(r[0]) | outside(r[1]) | outside(r[2]) | outside(r[3])) & kRead))) {
        out = transform_scalar(m, rows);
        return;
    }
    U4 sums[4];
    for (std::size_t i = 0; i < 4; ++i) {
        sums[i] = add(
            add(mul(m0, all(r[i][0])), mul(m1, all(r[i][1]))), mul(m2, all(r[i][2]))
        );
    }
    sums[3] = add(sums[3], mul(m3, all(kOne)));
    std::memcpy(out.data(), sums, sizeof(sums));
}

// a * u + b * t on every lane.
inline V4 blend_scalar(const V4& a, const V4& b, u32 u, u32 t) {
    V4 r;
    for (std::size_t k = 0; k < 4; ++k) {
        r[k] = ps2::add(ps2::mul(a[k], u), ps2::mul(b[k], t));
    }
    return r;
}

// Within a CutRounding.
[[gnu::noinline]] inline void blend(const V4& a, const V4& b, u32 u, u32 t, V4& out) {
    const U4 x = load(a), y = load(b), uu = all(u), tt = all(t);
    if (any(outside(x) | outside(y) | outside(uu) | outside(tt))) {
        out = blend_scalar(a, b, u, t);
        return;
    }
    out = store(add(mul(x, uu), mul(y, tt)));
}

// The rows of the rotation matrix of a quaternion, with the unit's operation order: every product
// is (q_a + q_a) * q_b.
inline std::array<V4, 3> rotation_scalar(const V4& q) {
    using ps2::add, ps2::mul, ps2::sub;
    const u32 x = q[0], y = q[1], z = q[2], w = q[3];
    const u32 x2 = add(x, x), y2 = add(y, y), z2 = add(z, z);
    const u32 xw2 = mul(x2, w), yw2 = mul(y2, w), zw2 = mul(z2, w);
    const u32 xx2 = mul(x2, x), yx2 = mul(y2, x), zx2 = mul(z2, x);
    const u32 yy2 = mul(y2, y), zy2 = mul(z2, y), zz2 = mul(z2, z);
    return {
        V4{sub(sub(kOne, yy2), zz2), sub(yx2, zw2), add(zx2, yw2), 0},
        V4{add(add(0, zw2), yx2), sub(sub(kOne, xx2), zz2), sub(zy2, xw2), 0},
        V4{add(sub(0, yw2), zx2), add(add(0, xw2), zy2), sub(sub(kOne, xx2), yy2), 0},
    };
}

// Within a CutRounding.
[[gnu::noinline]] inline void rotation(const V4& q, std::array<V4, 3>& out) {
    const U4 v = load(q);
    if (any(outside(v))) {
        out = rotation_scalar(q);
        return;
    }
    const U4 twice = add(v, v);
    const U4 by_w = mul(twice, all(v[3]));  // xw2 yw2 zw2
    const U4 by_x = mul(twice, all(v[0]));  // xx2 yx2 zx2
    const U4 by_y = mul(twice, all(v[1]));  //  -  yy2 zy2
    const u32 zz2 = mul(twice, all(v[2]))[2];
    // Two sums a lane; where the order above has one, -0 is added first, which changes nothing.
    constexpr u32 kNone = kSign;
    const U4 first[3] = {
        add(U4{kOne, by_x[1], by_x[2], 0}, U4{by_y[1] ^ kSign, kNone, kNone, 0}),
        add(U4{0, kOne, by_y[2], 0}, U4{by_w[2], by_x[0] ^ kSign, kNone, 0}),
        add(U4{0, 0, kOne, 0}, U4{by_w[1] ^ kSign, by_w[0], by_x[0] ^ kSign, 0}),
    };
    const U4 rows[3] = {
        add(first[0], U4{zz2 ^ kSign, by_w[2] ^ kSign, by_w[1], 0}),
        add(first[1], U4{by_x[1], zz2 ^ kSign, by_w[0] ^ kSign, 0}),
        add(first[2], U4{by_x[2], by_y[2], by_y[1] ^ kSign, 0}),
    };
    std::memcpy(out.data(), rows, sizeof(rows));
}

// Two quaternions blended, b turned when their dot product is negative (the shorter way round), then
// divided by the root of their squares' sum.
inline V4 quaternion_blend_scalar(const V4& a, const V4& b, u32 u, u32 t) {
    using ps2::add, ps2::mul;
    V4 p{}, nb{}, sq{};
    for (std::size_t k = 0; k < 4; ++k) {
        p[k] = mul(a[k], b[k]);
        nb[k] = mul(b[k], kNegOne);
    }
    const u32 d = add(add(add(p[1], p[0]), mul(kOne, p[2])), mul(kOne, p[3]));
    const V4 q = blend_scalar(a, (d & kSign) == 0 ? b : nb, u, t);
    for (std::size_t k = 0; k < 4; ++k) {
        sq[k] = mul(q[k], q[k]);
    }
    const u32 n = add(add(add(sq[0], sq[1]), mul(kOne, sq[2])), mul(kOne, sq[3]));
    return scale(q, ps2::rsqrt(kOne, n));
}

// Within a CutRounding.
[[gnu::noinline]] inline void quaternion_blend(
    const V4& a, const V4& b, u32 u, u32 t, V4& out
) {
    const U4 x = load(a), y = load(b), uu = all(u), tt = all(t);
    if (any(outside(x) | outside(y) | outside(uu) | outside(tt))) {
        out = quaternion_blend_scalar(a, b, u, t);
        return;
    }
    // Times 1.0 changes nothing here: every product is a value the unit gave.
    const V4 p = store(mul(x, y));
    const u32 d = ps2::add(ps2::add(ps2::add(p[1], p[0]), p[2]), p[3]);
    const U4 turned = (d & kSign) == 0 ? y : mul(y, all(kNegOne));
    const U4 q = add(mul(x, uu), mul(turned, tt));
    if (any(outside(q))) {
        out = quaternion_blend_scalar(a, b, u, t);
        return;
    }
    const V4 sq = store(mul(q, q));
    const u32 n = ps2::add(ps2::add(ps2::add(sq[0], sq[1]), sq[2]), sq[3]);
    const U4 by = all(ps2::rsqrt(kOne, n));
    out = any(outside(by)) ? scale(store(q), by[0]) : store(mul(q, by));
}

// In how many of `count` pseudo-random cases the functions above and their scalar ones give other
// bits; 0 wherever the compiler and the processor do as this file says. Values of every kind:
// ordinary ones, near ones that cancel, zeros, exponents 0, 1, 254 and 255 and the ends of the
// lanes' range.
inline std::size_t differences(std::size_t count, std::uint64_t seed) {
    const auto next = [&seed] {  // splitmix64
        std::uint64_t z = (seed += 0x9E37'79B9'7F4A'7C15);
        z = (z ^ (z >> 30)) * 0xBF58'476D'1CE4'E5B9;
        z = (z ^ (z >> 27)) * 0x94D0'49BB'1331'11EB;
        return z ^ (z >> 31);
    };
    std::size_t differ = 0;
    for (std::size_t n = 0; n < count; ++n) {
        const std::uint64_t kind = next();
        // The exponents of a case: all of them, the lanes' range, or a few close together in it.
        const u32 width = kind % 4 == 0 ? 255 : kind % 4 == 1 ? kHigh : kind % 4 == 2 ? 26 : 3;
        const u32 low = kind % 4 == 0 ? 0 : static_cast<u32>((kind >> 8) % (kHigh - width + 1));
        const bool edges = kind % 4 == 0 || (kind >> 4) % 16 == 0;
        const auto value = [&] {
            const std::uint64_t r = next();
            u32 mantissa = static_cast<u32>(r) & 0x7F'FFFF;
            if ((r >> 32) % 8 == 0) {
                mantissa = (r >> 35) % 2 == 0 ? 0 : 0x7F'FFFF;
            } else if ((r >> 32) % 8 == 1) {
                mantissa &= 0x7F'0000;
            }
            u32 exponent = low + static_cast<u32>((r >> 40) % (width + 1));
            if ((r >> 56) % 16 == 0) {
                constexpr std::array<u32, 6> kEdges{1, 254, 255, 2, kHigh + 1, 0};
                exponent = edges ? kEdges[(r >> 60) % 6] : 0;
            }
            return static_cast<u32>(r >> 63) << 31 | (exponent & 0xFF) << 23 | mantissa;
        };
        std::array<V4, 4> m, rows;
        for (std::size_t i = 0; i < 4; ++i) {
            for (std::size_t k = 0; k < 4; ++k) {
                m[i][k] = value();
                rows[i][k] = value();
            }
        }
        if (kind % 3 == 0) {  // sums that cancel, all but the last bits
            for (std::size_t k = 0; k < 4; ++k) {
                m[1][k] = m[0][k] ^ kSign ^ static_cast<u32>(next() % 3);
                rows[k][1] = rows[k][0];
            }
        }
        std::array<V4, 4> transformed;
        std::array<V4, 3> rotated;
        V4 blended, turned;
        {
            const CutRounding cut;
            transform(m, rows, transformed);
            rotation(rows[0], rotated);
            blend(m[0], m[1], rows[1][0], rows[1][1], blended);
            quaternion_blend(m[0], m[2], rows[1][0], rows[1][1], turned);
        }
        differ += transformed != transform_scalar(m, rows) || rotated != rotation_scalar(rows[0])
                          || blended != blend_scalar(m[0], m[1], rows[1][0], rows[1][1])
                          || turned != quaternion_blend_scalar(m[0], m[2], rows[1][0], rows[1][1])
                      ? 1
                      : 0;
    }
    return differ;
}

}  // namespace openrac::ps2::lanes
