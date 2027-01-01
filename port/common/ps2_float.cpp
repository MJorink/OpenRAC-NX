// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// Adapted from ReRAC (https://github.com/re-rac/rerac), crates/rc-formats/src/tfrag_light.rs
// (module ps2) and moby_anim.rs (ftoi): ISC License, Copyright (c) 2026 ReRAC contributors. The
// divider and the square root are adapted from PCSX2's soft float (pcsx2/PS2Float.cpp,
// https://github.com/GitHubProUser67/pcsx2): GPL-3.0+, Copyright (C) 2002-2024 PCSX2 Dev Team.
//
// The PS2's float arithmetic on bit patterns (ps2_float.h, which says what is modelled): the
// functions too large to inline there.

#include "common/ps2_float.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace openrac::ps2 {

namespace {

// Bits of a quotient or a root the divider works out: 24 and one more.
constexpr int kDigits = 25;

// Works out one digit after the other. `x` is what the digit before multiplies; `digit` becomes the
// next one: 1, 0 or -1. The divider adds only the high bits of the remainder's two halves, so the
// digit is a guess that a later digit may take back; nothing takes back the last one. (Radix 2 with
// carry-save remainders: doi:10.1109/ARITH.1995.465363.) No branches: the digits are as good as
// random, and a wrongly guessed branch costs more than the step.
inline void step(detail::CarrySave& remainder, s32& digit, u32 x) {
    const u32 plus = 0u - static_cast<u32>(digit > 0);
    const u32 minus = 0u - static_cast<u32>(digit < 0);
    // Take digit * x away. Minus x is its complement and a one, which goes in the carry's free bit.
    const u32 carry = remainder.carry - plus;
    const detail::CarrySave taken =
        detail::carry_save(remainder.sum, carry, (~x & plus) | (x & minus));
    // The estimate reads the halves before they pass the adder when there was nothing to take.
    const u32 high = digit != 0 ? taken.sum : remainder.sum;
    const u32 low = digit != 0 ? taken.carry : carry;
    // The binary point is between bits 24 and 25; bits 0 to 23 only join in.
    constexpr u32 kLow = (u32{1} << 24) - 1;
    const auto estimate = static_cast<s32>(((high & ~kLow) + low) | (high & kLow));

    // 1 from a quarter up, -1 below minus a half.
    digit =
        static_cast<s32>(estimate >= s32{1} << 23) - static_cast<s32>(estimate < -(s32{1} << 24));
    remainder = {taken.sum << 1, taken.carry << 1};
}

// Returns a key that orders bit patterns as their values: sign and magnitude become one signed
// number, so -0 and +0 compare equal.
s64 order_key(u32 x) {
    // A negative pattern's magnitude becomes a negative key.
    return (x & kSign) != 0 ? -static_cast<s64>(x & kMax) : static_cast<s64>(x);
}

// One row of the multiplier: a multiple of the first factor, and the bit that completes its two's
// complement when it is negative.
struct BoothRow {
    u32 data;
    u32 negate;
};

// Returns the row for the second factor's digit `n` (two bits, and the bit below them): -2, -1, 0,
// 1 or 2 times the first factor, shifted to its place.
BoothRow booth_row(u32 a, u32 b, u32 n) {
    const u32 digit = (n != 0 ? b >> (n * 2 - 1) : b << 1) & 7;
    const u32 place = u32{1} << (n * 2);
    const u32 twice = digit == 3 || digit == 4 ? 1 : 0;
    u32 data = a << (n * 2 + twice);
    const bool negative = digit >= 4 && digit <= 6;

    // Minus a row is its complement plus one; `negate` is the one, added by the caller.
    if (negative) {
        data ^= 0u - place;
    }

    // Digits 0 and 7 are zero.
    if (digit == 0 || digit == 7) {
        data = 0;
    }
    return {data, negative ? place : 0};
}

using detail::exponent;
using detail::mantissa;
using detail::pack;

}  // namespace

namespace detail {

u64 multiply_significands(u32 a, u32 b) {
    const u64 exact = u64{a} * b;

    // A round first factor (1.0 and the powers of two above all) leaves bits below 16 only in the
    // complements of the negative rows, so which rows are negative says it all. Only four of the 256
    // sets lose nothing: rows 0 to 4 are not negative, and 5 and 7 are both or neither.
    if ((a & 0xffff) == 0) {
        // Bit 2n: digit n is negative.
        const u32 rows = (b >> 1) & ~(b & (b << 1));
        const bool whole = (rows & 0x155) == 0 && (((rows >> 10) ^ (rows >> 14)) & 1) == 0;
        return exact - (whole ? 0 : 0x8000);
    }

    const BoothRow r0 = booth_row(a, b, 0);
    const BoothRow r1 = booth_row(a, b, 1);
    const BoothRow r2 = booth_row(a, b, 2);
    const BoothRow r3 = booth_row(a, b, 3);
    const BoothRow r4 = booth_row(a, b, 4);
    const BoothRow r5 = booth_row(a, b, 5);
    const BoothRow r6 = booth_row(a, b, 6);
    BoothRow r7 = booth_row(a, b, 7);
    // Rows 4 and 5 lose their low bits; a few of them come back in free places of other rows.
    const CarrySave s0 = carry_save(r1.data, r2.data, r3.data);
    CarrySave s1 = carry_save(r4.data & ~0x7ffu, r5.data & ~0xfffu, r6.data);
    s1.carry |= r6.negate | (r5.data & 0x800);
    r7.data |= (r5.data & 0x400) + r5.negate;

    const CarrySave s2 = carry_save(r0.data, s0.sum, s0.carry);
    const CarrySave s3 = carry_save(r7.data, s1.sum, s1.carry);
    const CarrySave s4 = carry_save(s2.carry, s3.sum, s3.carry);
    CarrySave s5 = carry_save(s2.sum, s4.sum, s4.carry);

    // The bits below 15 go before the last addition, so their carry is lost.
    s5.carry += r7.negate;
    const u32 low = (s5.sum & ~0x7fffu) + (s5.carry & ~0x7fffu);
    return exact - ((low ^ exact) & 0x8000);
}

}  // namespace detail

u32 div(u32 a, u32 b) {
    const u32 sign = (a ^ b) & kSign;

    // Division by zero gives the largest magnitude of the quotient's sign (documented).
    if (exponent(b) == 0) {
        return sign | kMax;
    }

    // Zero divided by anything else is a signed zero.
    if (exponent(a) == 0) {
        return sign;
    }

    const u32 divisor = static_cast<u32>(mantissa(b)) << 2;
    detail::CarrySave remainder = {static_cast<u32>(mantissa(a)) << 2, 0};
    u32 quotient = 0;
    s32 digit = 1;

    // The first digit is always 1.
    for (int i = 0; i < kDigits; i++) {
        quotient = (quotient << 1) + static_cast<u32>(digit);
        step(remainder, digit, divisor);
    }

    // Bit 23 of the quotient, in [2^23, 2^25), is worth 2^(ea - eb - 1); 127 is the bias.
    return pack(sign, quotient, exponent(a) - exponent(b) + 127 - 1);
}

u32 sqrt(u32 x) {
    // The root of zero is +0.
    if (exponent(x) == 0) {
        return 0;
    }

    // An odd exponent (the bias is odd too) moves one bit into the mantissa so the halved exponent
    // is whole.
    const int odd = (exponent(x) & 1) == 0 ? 1 : 0;
    detail::CarrySave remainder = {static_cast<u32>(mantissa(x)) << (1 + odd), 0};
    u32 root = 0;
    s32 digit = 1;

    // A digit d at place p adds d * p * (2 * root + d * p) to the root's square.
    for (int i = 0; i < kDigits; i++) {
        const u32 adjust = root + (static_cast<u32>(digit) << (kDigits - 1 - i));
        root += static_cast<u32>(digit) << (kDigits - i);
        step(remainder, digit, adjust);
    }

    // The root's 24 bits stand above two more.
    return pack(0, root >> 2, (exponent(x) - 127 - odd) / 2 + 127);
}

u32 itof12(s32 i) {
    // Zero has no top bit for pack(); it is +0.
    if (i == 0) {
        return 0;
    }

    // The magnitude goes through 64 bits so the most negative s32 has one too.
    const u64 magnitude =
        i < 0 ? u64{0} - static_cast<u64>(static_cast<s64>(i)) : static_cast<u64>(i);

    // Bit 23 of the magnitude is worth 2^(23 - 12): 12 fraction bits, biased by 127.
    return pack(i < 0 ? kSign : 0, magnitude, 127 + 23 - 12);
}

u32 itof0(s32 i) {
    // Zero has no top bit for pack(); it is +0.
    if (i == 0) {
        return 0;
    }

    // The magnitude goes through 64 bits so the most negative s32 has one too.
    const u64 magnitude =
        i < 0 ? u64{0} - static_cast<u64>(static_cast<s64>(i)) : static_cast<u64>(i);

    // Bit 23 of the magnitude is worth 2^23, biased by 127.
    return pack(i < 0 ? kSign : 0, magnitude, 127 + 23);
}

f32 to_host(u32 x) {
    // Exponent 255 is an ordinary number on the console (documented); the host would read it as
    // infinity or NaN, so it becomes the largest float of its sign.
    if (exponent(x) == 0xff) {
        return (x & kSign) != 0 ? -std::numeric_limits<f32>::max()
                                : std::numeric_limits<f32>::max();
    }

    return std::bit_cast<f32>(x);
}

u32 max(u32 a, u32 b) {
    // On equal keys the first operand is kept.
    return order_key(b) > order_key(a) ? b : a;
}

u32 min(u32 a, u32 b) {
    // On equal keys the first operand is kept.
    return order_key(b) < order_key(a) ? b : a;
}

s32 ftoi(u32 x, int n) {
    const int e = exponent(x);

    // Exponent 0 is zero (documented).
    if (e == 0) {
        return 0;
    }

    const bool negative = (x & kSign) != 0;

    // Exponent 255 is a number far past the s32 range, so it saturates; the host cannot multiply it
    // as a float.
    if (e == 255) {
        return negative ? std::numeric_limits<s32>::min() : std::numeric_limits<s32>::max();
    }

    // The magnitude times 2^n, exact in a double, truncated toward zero.
    double v = std::trunc(static_cast<double>(to_float(x & ~kSign)) * std::ldexp(1.0, n));

    // The sign goes back on after truncation, so negative values also truncate toward zero.
    if (negative) {
        v = -v;
    }

    // Values past the s32 range saturate, as the VU's ftoi does (documented).
    v = std::clamp(
        v,
        static_cast<double>(std::numeric_limits<s32>::min()),
        static_cast<double>(std::numeric_limits<s32>::max())
    );

    return static_cast<s32>(v);
}

}  // namespace openrac::ps2
