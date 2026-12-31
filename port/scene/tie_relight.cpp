// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

#include "scene/tie_relight.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "common/ps2_lanes.h"

namespace openrac::scene {

namespace {

// A double result as float32 rounded toward zero, the vector unit's rounding (gc_tie_colours._t32).
float t32(double x) {
    if (x == 0.0) {
        return 0.0f;
    }
    const float f = static_cast<float>(x);
    if (std::fabs(static_cast<double>(f)) > std::fabs(x)) {
        // One step toward zero, as std::nextafter(f, 0.0f) but without the library call: f is
        // not zero here, so its magnitude bits drop by one for either sign.
        return std::bit_cast<float>(std::bit_cast<std::uint32_t>(f) - 1u);
    }
    return f;
}

float mul(float a, float b) {
    return t32(static_cast<double>(a) * static_cast<double>(b));
}

float add(float a, float b) {
    return t32(static_cast<double>(a) + static_cast<double>(b));
}

// The executable's table of (cos, sin) of k turns / 256 that a slot's normal code indexes.
const std::array<std::array<float, 2>, 256>& trig() {
    static const auto table = [] {
        std::array<std::array<float, 2>, 256> t{};
        for (int k = 0; k < 256; ++k) {
            const double a = k * 2.0 * 3.14159265358979323846 / 256.0;
            t[static_cast<std::size_t>(k)] =
                {static_cast<float>(std::cos(a)), static_cast<float>(std::sin(a))};
        }
        return t;
    }();
    return table;
}

std::array<float, 3> unit(const float* v) {
    const float length = add(add(mul(v[0], v[0]), mul(v[1], v[1])), mul(v[2], v[2]));
    if (length <= 0.0f) {
        return {0.0f, 0.0f, 0.0f};
    }
    const float q = t32(1.0 / std::sqrt(static_cast<double>(length)));
    return {mul(v[0], q), mul(v[1], q), mul(v[2], q)};
}

using Rgba = std::array<int, 4>;

Rgba bytes(std::uint32_t w) {
    return {
        static_cast<int>(w & 0xFF),
        static_cast<int>((w >> 8) & 0xFF),
        static_cast<int>((w >> 16) & 0xFF),
        static_cast<int>(w >> 24)
    };
}

// An instance's axes and its set's two light directions in its space (gc_tie_colours.light_slots).
struct Frame {
    std::array<std::array<float, 3>, 3> axes{};
    std::array<float, 3> r0{}, r1{};
};

Frame frame_of(const renderer::Mat4& m, std::span<const float, 16> set) {
    Frame r;
    std::array<std::array<float, 3>, 3>& axes = r.axes;
    for (std::size_t j = 0; j < 3; ++j) {
        const double length = std::sqrt(
            static_cast<double>(m[4 * j]) * m[4 * j]
            + static_cast<double>(m[4 * j + 1]) * m[4 * j + 1]
            + static_cast<double>(m[4 * j + 2]) * m[4 * j + 2]
        );
        const float w = length != 0.0 ? t32(1.0 / length) : 0.0f;
        axes[j] = {mul(m[4 * j], w), mul(m[4 * j + 1], w), mul(m[4 * j + 2], w)};
    }
    auto into = [&](const std::array<float, 3>& light) {
        std::array<float, 3> d{};
        for (std::size_t j = 0; j < 3; ++j) {
            d[j] = -add(
                add(mul(axes[j][0], light[0]), mul(axes[j][1], light[1])), mul(axes[j][2], light[2])
            );
        }
        return d;
    };
    r.r0 = into(unit(set.data() + 4));
    r.r1 = into(unit(set.data() + 12));
    return r;
}

// Whether a point light reaches the instance's sphere, and then its colour and 1 / reach.
bool reaches(
    const TiePointLight& light, float reach, const std::array<float, 4>& sphere,
    std::array<float, 3>& colour, float& q
) {
    const float away[3] =
        {add(sphere[0], -light.position[0]),
         add(sphere[1], -light.position[1]),
         add(sphere[2], -light.position[2])};
    const float both = add(sphere[3], reach);
    const float d2 =
        add(add(mul(away[0], away[0]), mul(away[1], away[1])), mul(away[2], away[2]));
    if (add(d2, -mul(both, both)) >= 0.0f) {
        return false;
    }
    q = t32(1.0 / static_cast<double>(reach));
    for (std::size_t k = 0; k < 3; ++k) {
        colour[k] = mul(mul(light.colour[k], 128.0f), q);
    }
    return true;
}

// ---- The same steps on four slots at once ----
//
// Within a CutRounding (common/ps2_lanes.h): the processor cuts every result toward zero itself, as
// t32 does. A double sum also loses an operand too small to change it, and the cut float sum of the
// other alone is then t32's, where the cut float sum of both is one step below when their signs
// differ (the table's cosine of a quarter turn is 6e-17, so this happens): add4 drops it first.

using ps2::lanes::F4;
using ps2::lanes::S4;
using ps2::lanes::U4;

constexpr std::size_t kSlots = 512;

[[gnu::always_inline]] inline F4 four(float x) {
    return F4{x, x, x, x};
}

[[gnu::always_inline]] inline F4 load4(const float* p) {
    F4 v;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

[[gnu::always_inline]] inline void store4(float* p, F4 v) {
    std::memcpy(p, &v, sizeof(v));
}

[[gnu::always_inline]] inline F4 pick(S4 mask, F4 a, F4 b) {
    return reinterpret_cast<F4>((reinterpret_cast<S4>(a) & mask) | (reinterpret_cast<S4>(b) & ~mask));
}

// std::max(a, b).
[[gnu::always_inline]] inline F4 max4(F4 a, F4 b) {
    return pick(reinterpret_cast<S4>(a < b), b, a);
}

[[gnu::always_inline]] inline F4 add4(F4 a, F4 b) {
    const S4 x = reinterpret_cast<S4>(a), y = reinterpret_cast<S4>(b);
    const S4 ax = x & 0x7FFF'FFFF, ay = y & 0x7FFF'FFFF;
    const S4 more = reinterpret_cast<S4>(ax > ay);
    const S4 most = (ax & more) | (ay & ~more);
    // Half the distance from the larger one to the next double toward zero (which is half as far
    // from a power of two): up to it, the double sum is the larger one.
    const S4 lost = ((most - 1) & 0x7F80'0000) - (53 << 23);
    return reinterpret_cast<F4>(x & reinterpret_cast<S4>(ax > lost))
           + reinterpret_cast<F4>(y & reinterpret_cast<S4>(ay > lost));
}

[[gnu::always_inline]] inline F4 dot4(F4 ax, F4 ay, F4 az, F4 bx, F4 by, F4 bz) {
    return add4(add4(ax * bx, ay * by), az * bz);
}

// The slots' colours, a channel an array; places and turned normals for the point lights' pass.
struct Slots {
    alignas(16) std::int32_t colour[3][kSlots];
    alignas(16) float normal[3][kSlots];
    alignas(16) float place[3][kSlots];
    alignas(16) float turned[3][kSlots];
};

[[gnu::noinline]] void directional_lanes(
    const TieRelightClass& cls, std::span<const std::uint32_t> slots, const Frame& f,
    std::span<const float, 16> set, float ceiling, std::size_t count, Slots& s
) {
    const ps2::lanes::CutRounding rounding;
    const auto& table = trig();
    const float* c0 = set.data();
    const float* c1 = set.data() + 8;
    for (std::size_t i = 0; i < count; i += 4) {
        U4 w{};
        F4 lo0{}, lo1{}, hi0{}, hi1{};
        for (std::size_t l = 0; l < 4 && i + l < count; ++l) {
            const std::uint16_t code = cls.normals[i + l];
            w[l] = slots[i + l];
            lo0[l] = table[code & 0xFF][0];
            lo1[l] = table[code & 0xFF][1];
            hi0[l] = table[code >> 8][0];
            hi1[l] = table[code >> 8][1];
        }
        const F4 n0 = lo0 * hi0, n1 = lo1 * hi0, n2 = hi1;
        store4(s.normal[0] + i, n0);
        store4(s.normal[1] + i, n1);
        store4(s.normal[2] + i, n2);
        F4 d0 = dot4(n0, n1, n2, four(f.r0[0]), four(f.r0[1]), four(f.r0[2]));
        F4 d1 = dot4(n0, n1, n2, four(f.r1[0]), four(f.r1[1]), four(f.r1[2]));
        d0 = max4(d0, d0 * four(c0[3]));
        d1 = max4(d1, d1 * four(c1[3]));
        for (int k = 0; k < 3; ++k) {
            const F4 from = __builtin_convertvector(
                reinterpret_cast<S4>((w >> static_cast<std::uint32_t>(8 * k)) & 0xFFu), F4
            );
            F4 a = add4(four(65536.0f), from * four(1.0f / 128.0f));
            a = add4(a, four(c0[k]) * d0);
            a = add4(a, four(c1[k]) * d1);
            a = pick(reinterpret_cast<S4>(four(ceiling) < a), four(ceiling), a);
            // From 65536 up a float's steps are 1/128: the scaled value is whole; below it is 0.
            a = max4((a - four(65536.0f)) * four(128.0f), four(0.0f));
            a = pick(reinterpret_cast<S4>(four(255.0f) < a), four(255.0f), a);
            const S4 v = __builtin_convertvector(a, S4);
            std::memcpy(s.colour[k] + i, &v, sizeof(v));
        }
    }
}

// Where the slots are and their normals in the world, for the point lights' pass.
[[gnu::noinline]] void place_lanes(
    const TieRelightClass& cls, const renderer::Mat4& m, const Frame& f, std::size_t placed, Slots& s
) {
    const ps2::lanes::CutRounding rounding;
    const float scale = cls.scale * (1.0f / 1024.0f);
    for (std::size_t i = 0; i < placed; i += 4) {
        F4 at[3]{};
        for (std::size_t l = 0; l < 4 && i + l < placed; ++l) {
            for (std::size_t c = 0; c < 3; ++c) {
                at[c][l] = cls.positions[3 * (i + l) + c];
            }
        }
        const F4 n0 = load4(s.normal[0] + i), n1 = load4(s.normal[1] + i), n2 = load4(s.normal[2] + i);
        for (std::size_t r = 0; r < 3; ++r) {
            const F4 p = dot4(
                four(m[r] * scale), four(m[4 + r] * scale), four(m[8 + r] * scale), at[0], at[1], at[2]
            );
            store4(s.place[r] + i, add4(p, four(m[12 + r])));
            store4(
                s.turned[r] + i,
                dot4(four(f.axes[0][r]), four(f.axes[1][r]), four(f.axes[2][r]), n0, n1, n2)
            );
        }
    }
    for (auto& r : s.turned) {
        r[0] = 0.0f;  // the first slot's: see relight_tie_reference
    }
}

[[gnu::noinline]] void point_lanes(
    const TiePointLight& light, const std::array<float, 3>& colour, float reach, float q,
    std::size_t placed, Slots& s
) {
    const ps2::lanes::CutRounding rounding;
    // Past its reach a light of no negative colour adds nothing.
    const bool ends = colour[0] >= 0.0f && colour[1] >= 0.0f && colour[2] >= 0.0f;
    const float end = reach * reach * 1.001f;
    for (std::size_t i = 0; i < placed; i += 4) {
        const F4 v0 = add4(four(light.position[0]), -load4(s.place[0] + i));
        const F4 v1 = add4(four(light.position[1]), -load4(s.place[1] + i));
        const F4 v2 = add4(four(light.position[2]), -load4(s.place[2] + i));
        const F4 dd = dot4(v0, v1, v2, v0, v1, v2);
        F4 inv{};
        S4 lit{};
        bool any = false;
        for (std::size_t l = 0; l < 4 && i + l < placed; ++l) {
            if (dd[l] > 0.0f && !(ends && dd[l] > end)) {
                inv[l] = static_cast<float>(1.0 / std::sqrt(static_cast<double>(dd[l])));
                lit[l] = -1;
                any = true;
            }
        }
        if (!any) {
            continue;
        }
        const F4 d = dd * inv;
        const F4 rd = add4(four(reach), -d);
        const F4 fall = four(q) * rd;
        const F4 dot = dot4(
            v0 * inv, v1 * inv, v2 * inv,
            load4(s.turned[0] + i), load4(s.turned[1] + i), load4(s.turned[2] + i)
        );
        const F4 f = max4(add4(dot, fall), four(0.0f));
        for (std::size_t k = 0; k < 3; ++k) {
            S4 now;
            std::memcpy(&now, s.colour[k] + i, sizeof(now));
            // More than 255 is as good as 255, and fits an integer.
            F4 term = max4(four(colour[k]) * rd * f, four(0.0f));
            term = pick(reinterpret_cast<S4>(four(255.0f) < term), four(255.0f), term);
            now += __builtin_convertvector(term, S4) & lit;
            const S4 over = reinterpret_cast<S4>(now > 255);
            now = (now & ~over) | (over & 255);
            std::memcpy(s.colour[k] + i, &now, sizeof(now));
        }
    }
}

// One vertex's colour of four slots' by the remap's kind: every kind is weights that add up to 4.
using Rgba16 = std::uint16_t __attribute__((vector_size(8)));

[[gnu::always_inline]] inline Rgba16 wide(std::uint32_t w) {
    using B4 = std::uint8_t __attribute__((vector_size(4)));
    B4 v;
    std::memcpy(&v, &w, sizeof(v));
    return __builtin_convertvector(v, Rgba16);
}

}  // namespace

void relight_tie(
    const TieRelightClass& cls,
    std::span<const std::uint32_t> slots,
    const renderer::Mat4& m,
    std::span<const float, 16> set,
    std::vector<std::uint32_t>& out,
    std::span<const TiePointLight> points,
    const std::array<float, 4>& sphere,
    TieRelightKept* kept
) {
    const std::size_t count = std::min({slots.size(), cls.normals.size(), kSlots});
    const std::size_t placed = std::min(count, cls.positions.size() / 3);
    // Whole lanes of each.
    const std::size_t lit_slots = (count + 3) / 4 * 4, placed_slots = (placed + 3) / 4 * 4;
    Slots s;
    // What does not change while the instance stays: taken over from the last time, or made and kept.
    bool placed_yet = false;
    if (kept != nullptr && kept->matrix == m && kept->colours.size() == 3 * lit_slots) {
        for (std::size_t k = 0; k < 3; ++k) {
            std::copy_n(kept->colours.data() + k * lit_slots, lit_slots, s.colour[k]);
            std::copy_n(kept->places.data() + k * placed_slots, placed_slots, s.place[k]);
            std::copy_n(kept->places.data() + (3 + k) * placed_slots, placed_slots, s.turned[k]);
        }
        placed_yet = true;
    }
    const Frame frame = placed_yet ? Frame{} : frame_of(m, set);
    if (!placed_yet) {
        directional_lanes(cls, slots, frame, set, t32(65537.9), count, s);
        if (kept != nullptr) {
            place_lanes(cls, m, frame, placed, s);
            placed_yet = true;
            kept->matrix = m;
            kept->colours.resize(3 * lit_slots);
            kept->places.resize(6 * placed_slots);
            for (std::size_t k = 0; k < 3; ++k) {
                std::copy_n(s.colour[k], lit_slots, kept->colours.data() + k * lit_slots);
                std::copy_n(s.place[k], placed_slots, kept->places.data() + k * placed_slots);
                std::copy_n(s.turned[k], placed_slots, kept->places.data() + (3 + k) * placed_slots);
            }
        }
    }
    // As relight_tie_reference's `lit` is after its first loop; a flat colour is lit by no light
    // unless the class has as many slots.
    if (cls.flat && count == kSlots) {
        for (std::size_t k = 0; k < 3; ++k) {
            s.colour[k][kSlots - 1] = static_cast<std::int32_t>((*cls.flat >> (8 * k)) & 0xFF);
        }
    }
    for (const TiePointLight& light : points) {
        const float reach = std::max(light.reach, 1.0f);
        std::array<float, 3> colour{};
        float q = 0.0f;
        if (!reaches(light, reach, sphere, colour, q)) {
            continue;
        }
        if (!placed_yet) {
            place_lanes(cls, m, frame, placed, s);
            placed_yet = true;
        }
        point_lanes(light, colour, reach, q, placed, s);
    }

    std::array<std::uint32_t, kSlots> lit{};
    for (std::size_t i = 0; i < count; ++i) {
        lit[i] = static_cast<std::uint32_t>(s.colour[0][i])
                 | static_cast<std::uint32_t>(s.colour[1][i]) << 8
                 | static_cast<std::uint32_t>(s.colour[2][i]) << 16 | (slots[i] & 0xFF00'0000u);
    }
    if (cls.flat) {
        lit[kSlots - 1] = count == kSlots
                              ? (lit[kSlots - 1] & 0x00FF'FFFFu) | (*cls.flat & 0xFF00'0000u)
                              : *cls.flat;
    }

    // The class's remap, vertex by vertex (gc_tie_colours.mix).
    static constexpr std::uint16_t kWeights[6][4] = {
        {0, 0, 0, 0}, {4, 0, 0, 0}, {2, 2, 0, 0}, {3, 1, 0, 0}, {2, 1, 1, 0}, {1, 1, 1, 1}
    };
    const std::size_t vertices = cls.vertices.size() / 5;
    out.resize(vertices);
    for (std::size_t v = 0; v < vertices; ++v) {
        const std::uint16_t* r = cls.vertices.data() + 5 * v;
        if (r[0] == 1) {
            out[v] = lit[r[1] & 511];
            continue;
        }
        const std::uint16_t* w = kWeights[r[0] < 6 ? r[0] : 0];
        const Rgba16 x = (wide(lit[r[1] & 511]) * w[0] + wide(lit[r[2] & 511]) * w[1]
                          + wide(lit[r[3] & 511]) * w[2] + wide(lit[r[4] & 511]) * w[3])
                         >> 2;
        using B4 = std::uint8_t __attribute__((vector_size(4)));
        const B4 bytes4 = __builtin_convertvector(x, B4);
        std::memcpy(&out[v], &bytes4, sizeof(bytes4));
    }
}

void relight_tie_reference(
    const TieRelightClass& cls,
    std::span<const std::uint32_t> slots,
    const renderer::Mat4& m,
    std::span<const float, 16> set,
    std::vector<std::uint32_t>& out,
    std::span<const TiePointLight> points,
    const std::array<float, 4>& sphere
) {
    const Frame frame = frame_of(m, set);
    const auto& axes = frame.axes;
    const auto& r0 = frame.r0;
    const auto& r1 = frame.r1;
    const float* c0 = set.data();
    const float* c1 = set.data() + 8;
    const float ceiling = t32(65537.9);

    std::array<Rgba, 512> lit{};
    const std::size_t count = std::min({slots.size(), cls.normals.size(), std::size_t{512}});
    for (std::size_t i = 0; i < count; ++i) {
        const Rgba colour = bytes(slots[i]);
        const std::uint16_t code = cls.normals[i];
        const auto& lo = trig()[code & 0xFF];
        const auto& hi = trig()[code >> 8];
        const std::array<float, 3> n{mul(lo[0], hi[0]), mul(lo[1], hi[0]), hi[1]};
        float d0 = add(add(mul(n[0], r0[0]), mul(n[1], r0[1])), mul(n[2], r0[2]));
        float d1 = add(add(mul(n[0], r1[0]), mul(n[1], r1[1])), mul(n[2], r1[2]));
        d0 = std::max(d0, mul(d0, c0[3]));
        d1 = std::max(d1, mul(d1, c1[3]));
        Rgba v{0, 0, 0, colour[3]};
        for (std::size_t k = 0; k < 3; ++k) {
            float a = add(65536.0f, static_cast<float>(colour[k] / 128.0));
            a = add(a, mul(c0[k], d0));
            a = add(a, mul(c1[k], d1));
            a = std::min(a, ceiling);
            const double scaled = std::nearbyint((static_cast<double>(a) - 65536.0) * 128.0);
            v[k] = static_cast<int>(std::clamp(scaled, 0.0, 255.0));
        }
        lit[i] = v;
    }
    if (cls.flat) {
        lit[511] = bytes(*cls.flat);
    }

    // The point lights' pass, on the lit slots (0x2F4688): the slot's position by the matrix's
    // columns times the class scale / 1024, its normal by the unit columns.
    const std::size_t placed = std::min(count, cls.positions.size() / 3);
    const float s = mul(cls.scale, 1.0f / 1024.0f);
    for (const TiePointLight& light : points) {
        const float reach = std::max(light.reach, 1.0f);
        std::array<float, 3> colour{};
        float q = 0.0f;
        if (!reaches(light, reach, sphere, colour, q)) {
            continue;
        }
        for (std::size_t i = 0; i < placed; ++i) {
            const float x = cls.positions[3 * i], y = cls.positions[3 * i + 1],
                        z = cls.positions[3 * i + 2];
            std::array<float, 3> p{};
            for (std::size_t r = 0; r < 3; ++r) {
                p[r] =
                    add(add(add(mul(mul(m[r], s), x), mul(mul(m[4 + r], s), y)),
                            mul(mul(m[8 + r], s), z)),
                        m[12 + r]);
            }
            const std::uint16_t code = cls.normals[i];
            const auto& lo = trig()[code & 0xFF];
            const auto& hi = trig()[code >> 8];
            const float n0 = mul(lo[0], hi[0]), n1 = mul(lo[1], hi[0]), n2 = hi[1];
            std::array<float, 3> n{};
            for (std::size_t r = 0; r < 3; ++r) {
                n[r] = add(add(mul(axes[0][r], n0), mul(axes[1][r], n1)), mul(axes[2][r], n2));
            }
            // The first slot's normal is turned by vf17 to vf19, not the unit columns: the
            // directional programs (0x2C0, 0x420) leave there their last batch's light terms times
            // the back factors (0x2F48xx's prologue). With both back factors 0 those are 0, so
            // the slot is lit as if it faced the light edge-on; otherwise they hold the dots of
            // slots past the class's count, which are not known here, and 0 is taken too.
            if (i == 0) {
                n = {0.0f, 0.0f, 0.0f};
            }
            const float v[3] =
                {add(light.position[0], -p[0]),
                 add(light.position[1], -p[1]),
                 add(light.position[2], -p[2])};
            const float dd = add(add(mul(v[0], v[0]), mul(v[1], v[1])), mul(v[2], v[2]));
            if (dd <= 0.0f) {
                continue;
            }
            const float inv = t32(1.0 / std::sqrt(static_cast<double>(dd)));
            const float d = mul(dd, inv);
            const float rd = add(reach, -d);
            const float fall = mul(q, rd);
            const float dot =
                add(add(mul(mul(v[0], inv), n[0]), mul(mul(v[1], inv), n[1])),
                    mul(mul(v[2], inv), n[2]));
            const float f = std::max(add(dot, fall), 0.0f);
            for (std::size_t k = 0; k < 3; ++k) {
                const int term = std::max(static_cast<int>(mul(mul(colour[k], rd), f)), 0);
                lit[i][k] = std::min(lit[i][k] + term, 255);
            }
        }
    }

    // The class's remap, vertex by vertex (gc_tie_colours.mix).
    const std::size_t vertices = cls.vertices.size() / 5;
    out.resize(vertices);
    for (std::size_t v = 0; v < vertices; ++v) {
        const std::uint16_t* r = cls.vertices.data() + 5 * v;
        const auto& a = lit[r[1] & 511];
        const auto& b = lit[r[2] & 511];
        const auto& c = lit[r[3] & 511];
        const auto& d = lit[r[4] & 511];
        Rgba x{};
        for (std::size_t k = 0; k < 4; ++k) {
            switch (r[0]) {
                case 1:
                    x[k] = a[k];
                    break;
                case 2:
                    x[k] = (a[k] + b[k]) >> 1;
                    break;
                case 3:
                    x[k] = (3 * a[k] + b[k]) >> 2;
                    break;
                case 4:
                    x[k] = (2 * a[k] + b[k] + c[k]) >> 2;
                    break;
                case 5:
                    x[k] = (a[k] + b[k] + c[k] + d[k]) >> 2;
                    break;
                default:
                    x[k] = 0;
                    break;
            }
        }
        out[v] = static_cast<std::uint32_t>(x[0]) | static_cast<std::uint32_t>(x[1]) << 8
                 | static_cast<std::uint32_t>(x[2]) << 16 | static_cast<std::uint32_t>(x[3]) << 24;
    }
}

}  // namespace openrac::scene
