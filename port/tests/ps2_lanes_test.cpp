// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// common/ps2_lanes.h against the scalar model it stands in for (common/ps2_float.h): each operation
// over pairs of every exponent with the mantissas that round, carry and cancel, then whole
// transforms of pseudo-random matrices, bit for bit.

#include <array>
#include <cstdint>
#include <vector>

#include "check.h"
#include "common/ps2_lanes.h"

namespace {

namespace ps2 = openrac::ps2;
namespace lanes = openrac::ps2::lanes;
using ps2::u32;

// Never inlined, as the header's own functions: within the caller's CutRounding.
[[gnu::noinline]] void both(const ps2::V4& x, const ps2::V4& y, ps2::V4& product, ps2::V4& sum) {
    product = lanes::store(lanes::mul(lanes::load(x), lanes::load(y)));
    sum = lanes::store(lanes::add(lanes::load(x), lanes::load(y)));
}

void every_exponent_pair() {
    constexpr std::array<u32, 9> kMantissas{0,        1,        2,        3,       0x2AAAAA,
                                            0x400000, 0x555555, 0x7FFFFE, 0x7FFFFF};
    std::uint64_t wrong_mul = 0, wrong_add = 0, wrong_range = 0;
    const lanes::CutRounding rounding;
    for (u32 ea = 0; ea < 256; ++ea) {
        const bool in = ea == 0 || (ea >= lanes::kLow && ea <= lanes::kHigh);
        wrong_range += lanes::any(lanes::outside(lanes::load({0, 0, 0, ea << 23 | 5}))) == in;
        // Products of what the lanes take; sums of what those products and sums can be.
        const bool summed = ea == 0 || (ea >= 18 && ea <= 218);
        for (u32 eb = 0; eb < 256; ++eb) {
            const bool factor = in && (eb == 0 || (eb >= lanes::kLow && eb <= lanes::kHigh));
            const bool term = summed && (eb == 0 || (eb >= 18 && eb <= 218));
            for (const u32 ma : kMantissas) {
                for (const u32 mb : kMantissas) {
                    const u32 a = ea << 23 | ma, b = eb << 23 | mb;
                    const u32 s = ps2::kSign;
                    const ps2::V4 x{a, a | s, a, a | s}, y{b, b, b | s, b | s};
                    ps2::V4 product, sum;
                    both(x, y, product, sum);
                    for (std::size_t k = 0; k < 4; ++k) {
                        // An exponent of 0 with a mantissa is an operand the sums never see: the
                        // processor's products and the evaluator's inputs give zeros there.
                        wrong_mul += factor && product[k] != ps2::mul(x[k], y[k]);
                        wrong_add += term && sum[k] != ps2::add(x[k], y[k])
                                     && !((ea == 0 && ma != 0) || (eb == 0 && mb != 0));
                    }
                }
            }
        }
    }
    CHECK(wrong_mul == 0);
    CHECK(wrong_add == 0);
    CHECK(wrong_range == 0);
}

}  // namespace

int main() {
    every_exponent_pair();
    for (std::uint64_t seed = 1; seed <= 4; ++seed) {
        CHECK(lanes::differences(500'000, seed) == 0);
    }
    return openrac::test::result();
}
