// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors

/**
 * The parts of the console's multiplier, divider and square root that give a result its last bit,
 * for fp.h. The port has the same model in port/common/ps2_float.h, which its tests check against
 * results written down on a console; the interpreter stands alone, so it keeps a copy.
 *
 * Adapted from PCSX2's soft float (pcsx2/PS2Float.cpp, https://github.com/GitHubProUser67/pcsx2):
 * GPL-3.0+, Copyright (C) 2002-2024 PCSX2 Dev Team.
 */

#pragma once

#include "types.h"

namespace ps2::fp {

/**
 * One row of the multiplier: a multiple of the first factor, and the bit that completes its two's
 * complement when it is negative.
 */
struct BoothRow {
    u32 data;
    u32 negate;
};

/**
 * Returns the row for the second factor's digit `n` (two bits, and the bit below them): -2, -1, 0,
 * 1 or 2 times the first factor, shifted to its place.
 */
constexpr BoothRow booth_row(u32 a, u32 b, u32 n) {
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

/**
 * A sum kept as two numbers, as a carry-save adder gives it.
 */
struct CarrySave {
    u32 sum;
    u32 carry;
};

/**
 * Returns x + y + z without passing the carries on.
 */
constexpr CarrySave carry_save(u32 x, u32 y, u32 z) {
    const u32 u = x ^ y;
    return {u ^ z, ((u & z) | (x & y)) << 1};
}

/**
 * Returns the 48-bit product of two significands as the multiplier has it before it cuts the low
 * 23 bits. It leaves bits of the low rows out of its sum, so bit 15 can come out wrong; when it
 * does, the product is one place of that bit too small.
 */
constexpr u64 multiply_significands(u32 a, u32 b) {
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
    const u64 exact = u64{a} * b;
    return exact - ((low ^ exact) & 0x8000);
}

/**
 * Bits of a quotient or a root the divider works out: 24 and one more.
 */
constexpr int kDigits = 25;

/**
 * Works out one digit after the other. `x` is what the digit before multiplies; `digit` becomes the
 * next one: 1, 0 or -1. The divider adds only the high bits of the remainder's two halves, so the
 * digit is a guess that a later digit may take back; nothing takes back the last one. (Radix 2 with
 * carry-save remainders: doi:10.1109/ARITH.1995.465363.) No branches: the digits are as good as
 * random, and a wrongly guessed branch costs more than the step.
 */
constexpr void step(CarrySave& remainder, s32& digit, u32 x) {
    const u32 plus = 0u - static_cast<u32>(digit > 0);
    const u32 minus = 0u - static_cast<u32>(digit < 0);
    // Take digit * x away. Minus x is its complement and a one, which goes in the carry's free bit.
    const u32 carry = remainder.carry - plus;
    const CarrySave taken = carry_save(remainder.sum, carry, (~x & plus) | (x & minus));
    // The estimate reads the halves before they pass the adder when there was nothing to take.
    const u32 high = digit != 0 ? taken.sum : remainder.sum;
    const u32 low = digit != 0 ? taken.carry : carry;
    // The binary point is between bits 24 and 25; bits 0 to 23 only join in.
    constexpr u32 kLow = (u32{1} << 24) - 1;
    const s32 estimate = static_cast<s32>(((high & ~kLow) + low) | (high & kLow));

    // 1 from a quarter up, -1 below minus a half.
    digit =
        static_cast<s32>(estimate >= s32{1} << 23) - static_cast<s32>(estimate < -(s32{1} << 24));
    remainder = {taken.sum << 1, taken.carry << 1};
}

}  // namespace ps2::fp
