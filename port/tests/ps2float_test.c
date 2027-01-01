/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * openrac/ps2float.h, the EE FPU's arithmetic for C: saturation where the host has infinities and
 * NaNs, sums cut toward zero, the adder's dropped bits, zeros for denormals, the divide's and
 * the reciprocal root's edges, and comparisons by sign and magnitude. The expected bits come from a
 * console (ps2float_console.h) or are worked out by hand from the EE's rules; the random runs
 * check against the host's double arithmetic, and the fast forms (ps2float_fast.h) against the
 * model. */
#include <fenv.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "openrac/ee.h"
#include "openrac/ps2float.h"
#include "openrac/ps2float_fast.h"
#include "ps2float_console.h"

static int failures; /* The checks that failed so far. */

#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #c);                  \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

/* Returns the float whose bits are `bits`. */
static float f(uint32_t bits) {
    float x;

    memcpy(&x, &bits, 4);
    return x;
}

/* Returns the bits of `x`. */
static uint32_t u(float x) {
    uint32_t bits;

    memcpy(&bits, &x, 4);
    return bits;
}

/* A float of the console's: positive, exponent 1..254 (no zero or denormal, no host infinity). */
static uint32_t state = 12345;

/* Returns a float of the console's with an exponent from `low_exponent` to `high_exponent`, from a
 * linear congruential generator. */
static float some_float(int low_exponent, int high_exponent) {
    state = state * 1103515245u + 12345u;
    uint32_t mantissa = (state >> 4) & 0x7FFFFFu;

    state = state * 1103515245u + 12345u;
    uint32_t span = (uint32_t)(high_exponent - low_exponent + 1);
    int exponent = low_exponent + (int)((state >> 16) % span);

    return f((uint32_t)exponent << 23 | mantissa);
}

/* The next float above a positive one. */
static double next_up(float x) {
    return (double)f(u(x) + 1);
}

/* Checks overflow, exponent 255 and underflow. */
static void saturation(void) {
    const float big = f(0x7F000000u); /* 2^127 */
    /* An overflow is +-0x7FFFFFFF, the largest value with exponent 255, not an infinity. */
    CHECK(u(openrac_ps2_mul(big, big)) == 0x7FFFFFFFu);
    CHECK(u(openrac_ps2_mul(big, -big)) == 0xFFFFFFFFu);
    CHECK(u(openrac_ps2_add(f(0x7F7FFFFFu), f(0x7F7FFFFFu))) == 0x7FFFFFFFu);
    CHECK(u(openrac_ps2_sub(f(0xFF7FFFFFu), f(0x7F7FFFFFu))) == 0xFFFFFFFFu);
    /* Exponent 255 is an ordinary number: the host's infinity and NaN patterns compute. */
    CHECK(u(openrac_ps2_mul(f(0x7F800000u), 0.5f)) == 0x7F000000u);
    CHECK(u(openrac_ps2_mul(f(0x7FC00000u), 0.5f)) == 0x7F400000u);
    /* one place of 2^128's binade: 2^-23 * 2^128 */
    CHECK(u(openrac_ps2_sub(f(0x7F800001u), f(0x7F800000u))) == 0x74000000u);
    /* An underflow is a zero of the product's sign. */
    CHECK(u(openrac_ps2_mul(f(0x0D800000u), f(0x0D800000u))) == 0x00000000u);
    CHECK(u(openrac_ps2_mul(f(0x8D800000u), f(0x0D800000u))) == 0x80000000u);
}

/* Checks every result written down on a console. */
static void console_results(void) {
    /* One row a time, so a failure names its operands. */
    for (size_t i = 0; i < sizeof kConsoleRows / sizeof kConsoleRows[0]; ++i) {
        const ConsoleRow* row = &kConsoleRows[i];
        const float a = f(row->a), b = f(row->b);
        float result = 0.0f;

        /* The row's operation, through the same entry points the games use. */
        switch (row->operation) {
            case ROW_ADD:
                result = openrac_ps2_add(a, b);
                break;
            case ROW_SUB:
                result = openrac_ps2_sub(a, b);
                break;
            case ROW_MUL:
                result = openrac_ps2_mul(a, b);
                break;
            case ROW_DIV:
                result = openrac_ps2_div(a, b);
                break;
            case ROW_SQRT:
                result = openrac_ps2_sqrt(a);
                break;
            case ROW_RSQRT:
                result = openrac_ps2_rsqrt(a, b);
                break;
        }

        /* Bit for bit. */
        if (u(result) != row->result) {
            fprintf(
                stderr,
                "row %d: %08X and %08X gave %08X, the console %08X\n",
                (int)i,
                (unsigned)row->a,
                (unsigned)row->b,
                (unsigned)u(result),
                (unsigned)row->result
            );
            failures++;
        }
    }
}

/* Checks that products, quotients and conversions are cut toward zero, but for the last place that
 * the multiplier and the divider can miss. */
static void cut_toward_zero(void) {
    int i;

    /* 1/3: the divider ends one place above the cut quotient; -1/3 the same magnitude. */
    CHECK(u(openrac_ps2_div(1.0f, 3.0f)) == 0x3EAAAAABu);
    CHECK(u(openrac_ps2_div(-1.0f, 3.0f)) == 0xBEAAAAABu);
    /* The order of the factors counts: 0.5 * x can lose x's last bit, x * 0.5 never does. */
    CHECK(u(openrac_ps2_mul(f(0x3F800003u), 0.5f)) == 0x3F000003u);
    CHECK(u(openrac_ps2_mul(0.5f, f(0x3F800003u))) == 0x3F000002u);
    /* 1.1 * 1.1: the exact product is cut, not rounded. */
    CHECK(u(openrac_ps2_mul(f(0x3F8CCCCDu), f(0x3F8CCCCDu))) == 0x3F9AE148u);
    /* cvt.s.w cuts an integer of more than 24 bits: 2^24 + 3 is 2^24 + 2 to the nearest. */
    CHECK(u(openrac_ps2_itof(16777219)) == 0x4B800001u);
    CHECK(u(openrac_ps2_itof(-16777219)) == 0xCB800001u);
    CHECK(u(openrac_ps2_itof(0)) == 0u);
    CHECK(openrac_ps2_itof(-7) == -7.0f);
    /* cvt.w.s: toward zero, saturating by the sign; exponent 255 is a number, exponent 0 zero. */
    CHECK(openrac_ps2_ftoi(f(0x3FF33333u)) == 1);
    CHECK(openrac_ps2_ftoi(f(0xBFF33333u)) == -1);
    CHECK(openrac_ps2_ftoi(3e9f) == 2147483647);
    CHECK(openrac_ps2_ftoi(-3e9f) == -2147483647 - 1);
    CHECK(openrac_ps2_ftoi(openrac_ps2_div(1.0f, 0.0f)) == 2147483647);
    CHECK(openrac_ps2_ftoi(openrac_ps2_div(-1.0f, 0.0f)) == -2147483647 - 1);
    CHECK(openrac_ps2_ftoi(f(0x00400000u)) == 0);
    /* A product of positive normal numbers is the exact one cut, or one place below that; a
       quotient the exact one cut, or one place above. */

    /* Exponents 64 to 190 keep products and quotients normal. */
    for (i = 0; i < 20000; i++) {
        const float a = some_float(64, 190), b = some_float(64, 190);
        const double p = (double)a * (double)b, q = (double)a / (double)b;
        const float mp = openrac_ps2_mul(a, b), mq = openrac_ps2_div(a, b);

        CHECK((double)mp <= p && p < next_up(f(u(mp) + 1)));
        CHECK((double)f(u(mq) - 1) <= q && q < next_up(mq));
    }
}

/* Checks the adder's dropped bits, far exponents and the signs of zero sums. */
static void adder(void) {
    const float small = f(0x33C00000u); /* 1.5 * 2^-24 */
    /* The adder drops the smaller operand's bits more than one place below the larger one's last
       bit before it adds: 1 - 1.5 * 2^-24 is 1 - 2^-24 here, where the exact difference cut toward
       zero (the host rounding toward zero) is 1 - 2^-23. */
    CHECK(u(openrac_ps2_sub(1.0f, small)) == 0x3F7FFFFFu);
    CHECK(u(openrac_ps2_add(1.0f, small)) == 0x3F800000u);
    /* Exponents 25 or more apart: the larger operand, unchanged. */
    CHECK(u(openrac_ps2_add(1.0f, f(0x33000000u))) == 0x3F800000u);
    CHECK(u(openrac_ps2_sub(1.0f, f(0x33000000u))) == 0x3F800000u);
    /* x - x is +0, -0 + -0 is -0. */
    CHECK(u(openrac_ps2_sub(f(0x3F9AE148u), f(0x3F9AE148u))) == 0u);
    CHECK(u(openrac_ps2_add(-0.0f, -0.0f)) == 0x80000000u);
}

/* Checks that denormal operands count as zeros of their sign. */
static void denormals_are_zero(void) {
    const float tiny = f(0x00000001u), negative_tiny = f(0x80400000u);

    CHECK(u(openrac_ps2_add(tiny, 1.0f)) == 0x3F800000u);
    CHECK(u(openrac_ps2_add(tiny, tiny)) == 0u);
    CHECK(u(openrac_ps2_mul(negative_tiny, 2.0f)) == 0x80000000u);
    CHECK(u(openrac_ps2_div(tiny, 2.0f)) == 0u);
    CHECK(openrac_ps2_eq(tiny, 0.0f));
    CHECK(openrac_ps2_eq(negative_tiny, 0.0f));
    CHECK(!openrac_ps2_lt(negative_tiny, tiny));
}

/* Checks division by zero, zero over a number, the square root and the reciprocal root. */
static void divide_and_roots(void) {
    int i;

    /* A divisor of zero (or a denormal): +-0x7FFFFFFF, the operands' signs XORed. */
    CHECK(u(openrac_ps2_div(1.0f, 0.0f)) == 0x7FFFFFFFu);
    CHECK(u(openrac_ps2_div(-1.0f, 0.0f)) == 0xFFFFFFFFu);
    CHECK(u(openrac_ps2_div(1.0f, -0.0f)) == 0xFFFFFFFFu);
    CHECK(u(openrac_ps2_div(0.0f, 0.0f)) == 0x7FFFFFFFu);
    CHECK(u(openrac_ps2_div(2.0f, f(0x00000010u))) == 0x7FFFFFFFu);
    /* A dividend of zero over a number: a zero of the signs XORed. */
    CHECK(u(openrac_ps2_div(0.0f, -4.0f)) == 0x80000000u);
    /* sqrt.s: the root of the magnitude, cut or one place above. */
    CHECK(openrac_ps2_sqrt(4.0f) == 2.0f);
    CHECK(openrac_ps2_sqrt(-4.0f) == 2.0f);
    CHECK(u(openrac_ps2_sqrt(f(0x00000003u))) == 0u);
    CHECK(u(openrac_ps2_sqrt(f(0x7FFFFFFFu))) == 0x5FB504F3u);
    /* rsqrt.s: a over sqrt.s of |b|; b of zero saturates by a's sign. */
    CHECK(openrac_ps2_rsqrt(1.0f, 4.0f) == 0.5f);
    CHECK(openrac_ps2_rsqrt(1.0f, -4.0f) == 0.5f);
    CHECK(openrac_ps2_rsqrt(-3.0f, 9.0f) == -1.0f);
    CHECK(u(openrac_ps2_rsqrt(1.0f, 0.0f)) == 0x7FFFFFFFu);
    CHECK(u(openrac_ps2_rsqrt(-1.0f, 0.0f)) == 0xFFFFFFFFu);
    CHECK(u(openrac_ps2_rsqrt(1.0f, -0.0f)) == 0x7FFFFFFFu);
    CHECK(u(openrac_ps2_rsqrt(1.0f, f(0x00000001u))) == 0x7FFFFFFFu);
    CHECK(u(openrac_ps2_rsqrt(0.0f, 2.0f)) == 0u);
    /* 1 / sqrt(2): the root first, then the quotient. */
    CHECK(u(openrac_ps2_sqrt(2.0f)) == 0x3FB504F3u);
    CHECK(u(openrac_ps2_rsqrt(1.0f, 2.0f)) == 0x3F3504F3u);

    /* The root of any normal number is the exact one cut, or one place above, and the reciprocal
     * root is 1 over it. */
    for (i = 0; i < 20000; i++) {
        const float x = some_float(1, 254);
        const float r = openrac_ps2_sqrt(x);

        const double below = (double)f(u(r) - 1);

        CHECK(below * below <= (double)x && (double)x < next_up(r) * next_up(r));
        CHECK(u(openrac_ps2_rsqrt(1.0f, x)) == u(openrac_ps2_div(1.0f, r)));
    }
}

/* Checks comparisons of saturated values, exponent 255, signed zeros and negative numbers. */
static void comparisons(void) {
    const float q = openrac_ps2_div(1.0f, 0.0f); /* 0x7FFFFFFF, a NaN to the host */
    CHECK(openrac_ps2_lt(1.0f, q));
    CHECK(openrac_ps2_gt(q, 1.0f));
    CHECK(openrac_ps2_ge(q, q));
    CHECK(openrac_ps2_eq(q, q));
    CHECK(openrac_ps2_lt(openrac_ps2_div(-1.0f, 0.0f), -1.0f));
    CHECK(openrac_ps2_lt(f(0x7F800000u), q));
    CHECK(openrac_ps2_eq(-0.0f, 0.0f));
    CHECK(!openrac_ps2_lt(-0.0f, 0.0f));
    CHECK(openrac_ps2_le(-0.0f, 0.0f));
    CHECK(openrac_ps2_lt(-2.0f, -1.0f));
    CHECK(!openrac_ps2_gt(-2.0f, -1.0f));
    CHECK(openrac_ps2_ge(-1.0f, -2.0f));
    CHECK(!openrac_ps2_eq(1.0f, f(0x3F800001u)));
}

/* The inline add, sub and mul give the functions' bits for any two patterns, with the thread as the
 * game's is. Kept out of line, so that the compiler folds nothing. */
static void __attribute__((noinline)) same_bits(uint32_t x, uint32_t y) {
    const float a = f(x), b = f(y);
    CHECK(u(openrac_ps2_add_ee(a, b)) == u(openrac_ps2_add(a, b)));
    CHECK(u(openrac_ps2_sub_ee(a, b)) == u(openrac_ps2_sub(a, b)));
    CHECK(u(openrac_ps2_mul_ee(a, b)) == u(openrac_ps2_mul(a, b)));
    CHECK(u(openrac_ps2_add_any(a, b)) == u(openrac_ps2_add(a, b)));
    CHECK(u(openrac_ps2_sub_any(a, b)) == u(openrac_ps2_sub(a, b)));
    CHECK(u(openrac_ps2_mul_any(a, b)) == u(openrac_ps2_mul(a, b)));
}

static uint32_t some_bits(void) {
    state = state * 1103515245u + 12345u;
    const uint32_t high = state >> 16;
    state = state * 1103515245u + 12345u;
    return high << 16 | state >> 16;
}

static void inline_ones(void) {
    static const uint32_t mantissas[] = {0, 1, 2, 0x400000u, 0x555555u, 0x7FFFFEu, 0x7FFFFFu};
    enum { MANTISSAS = sizeof mantissas / sizeof mantissas[0] };
    fenv_t saved;
    int i, j, k, m;
    fegetenv(&saved);
    openrac_ee_float_mode(0, 0);
    /* Constants are not folded in the compiler's rounding: 1.1 * 1.1, and 1 + 1.9 * 2^-24. */
    CHECK(u(openrac_ps2_mul_any(1.1f, 1.1f)) == u(openrac_ps2_mul(1.1f, 1.1f)));
    CHECK(u(openrac_ps2_add_any(1.0f, 0x1.E66666p-24f)) == 0x3F800000u);
    /* Every pair of exponents, both signs of the second operand, a few mantissas. */
    for (i = 0; i < 256; i++) {
        for (j = 0; j < 256; j++) {
            for (k = 0; k < MANTISSAS; k++) {
                for (m = 0; m < MANTISSAS; m++) {
                    const uint32_t x = (uint32_t)i << 23 | mantissas[k];
                    const uint32_t y = (uint32_t)j << 23 | mantissas[m];
                    same_bits(x, y);
                    same_bits(x | 0x80000000u, y);
                }
            }
        }
    }
    /* Any two patterns, and any two whose exponents are near. */
    for (i = 0; i < 2000000; i++) {
        const uint32_t x = some_bits(), y = some_bits();
        const uint32_t near = (x & 0x7F800000u) + ((y >> 23) % 28 << 23);
        same_bits(x, y);
        same_bits(x, (y & 0x807FFFFFu) | (near & 0x7F800000u));
    }
    fesetenv(&saved);
}

/* Checks the double arithmetic: IEEE's, to the nearest, also on a thread that cuts. */
static void doubles(void) {
    openrac_ee_float_mode(0, 0);
    /* 0.1 + 0.2 and 1 / 3 are above their exact values, which a thread that cuts would not give. */
    CHECK(openrac_ps2_dadd(0.1, 0.2) == 0x1.3333333333334p-2);
    CHECK(openrac_ps2_dsub(0.3, -0.6) == 0x1.cccccccccccccp-1);
    CHECK(openrac_ps2_dmul(0.1, 3.0) == 0x1.3333333333334p-2);
    CHECK(openrac_ps2_ddiv(2.0, 3.0) == 0x1.5555555555555p-1);
    CHECK(openrac_ps2_ddiv(5.0, 3.0) == 0x1.aaaaaaaaaaaabp+0);
    CHECK(u(openrac_ps2_dtof(0.1)) == 0x3DCCCCCDu);
}

/* A float for the fast forms: any bits, or few mantissa bits near 1, which is where the multiplier
 * drops its last place. */
static float any_float(int few) {
    state = state * 1103515245u + 12345u;
    const uint32_t high = state >> 16;

    state = state * 1103515245u + 12345u;
    const uint32_t bits = high << 16 | state >> 16;

    return f(few ? (bits & 0x807FF000u) | (110u + (bits & 31u)) << 23 : bits);
}

/* Checks that the fast forms give the model's bits on a thread in the EE's float mode. */
static void fast_forms(void) {
    openrac_ee_float_mode(0, 0);

    /* Every mix of any and few bits. */
    for (int i = 0; i < 2000000; i++) {
        const float a = any_float(i & 1), b = any_float(i & 2);

        CHECK(u(openrac_ps2_fast_add(a, b)) == u(openrac_ps2_add(a, b)));
        CHECK(u(openrac_ps2_fast_sub(a, b)) == u(openrac_ps2_sub(a, b)));
        CHECK(u(openrac_ps2_fast_mul(a, b)) == u(openrac_ps2_mul(a, b)));
        CHECK(openrac_ps2_fast_lt(a, b) == openrac_ps2_lt(a, b));
        CHECK(openrac_ps2_fast_le(a, b) == openrac_ps2_le(a, b));
        CHECK(openrac_ps2_fast_gt(a, b) == openrac_ps2_gt(a, b));
        CHECK(openrac_ps2_fast_ge(a, b) == openrac_ps2_ge(a, b));
        CHECK(openrac_ps2_fast_eq(a, b) == openrac_ps2_eq(a, b));
        CHECK(openrac_ps2_fast_ftoi(a) == openrac_ps2_ftoi(a));
        CHECK(u(openrac_ps2_fast_itof((int32_t)u(a))) == u(openrac_ps2_itof((int32_t)u(a))));
    }
}

/* Runs each check; fails when any did. */
int main(void) {
    console_results();
    saturation();
    cut_toward_zero();
    adder();
    denormals_are_zero();
    divide_and_roots();
    comparisons();
    inline_ones();
    doubles();
    fast_forms();

    /* The checks go on after a failure, so the count is reported at the end. */
    if (failures != 0) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }

    return 0;
}
