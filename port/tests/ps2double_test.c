/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * openrac/ps2double.h, libgcc's doubles: against the host's own, which are the same format rounded the same way, over
 * random operands with the thread rounding toward zero; and by hand where the console's differ from the host's (a NaN,
 * a zero of exponent 0, a float's NaN). */
#include <fenv.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "openrac/ps2double.h"

static int failures; /* The checks that failed so far. */

#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #c);                  \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

static double d(uint64_t bits) {
    double x;

    memcpy(&x, &bits, 8);
    return x;
}

static uint64_t u(double x) {
    uint64_t bits;

    memcpy(&bits, &x, 8);
    return bits;
}

static uint32_t uf(float x) {
    uint32_t bits;

    memcpy(&bits, &x, 4);
    return bits;
}

/* The next of a fixed run of random numbers (xorshift64). */
static uint64_t next(void) {
    static uint64_t state = 88172645463325252ull;

    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}

/* A random double between 2^-20 and 2^20, one in four with few bits set (ties), one in four close to `near`. */
static uint64_t operand(int which, uint64_t near) {
    const uint64_t bits = (next() & 0x800FFFFFFFFFFFFFull) | (uint64_t)(1003 + next() % 40) << 52;

    switch (which & 3) {
        case 1: return bits & ~0xFFFFFFFull;
        case 2: return near != 0 ? near ^ (next() & 0x80000000000000FFull) : bits;
        default: return bits;
    }
}

/* The host's answers, rounded to the nearest; volatile so that they are worked out in that mode. */
static void host(double a, double b, double out[4], float* cut) {
    volatile double x = a;
    volatile double y = b;
    volatile double r[4];
    volatile float f;

    fesetround(FE_TONEAREST);
    r[0] = x + y;
    r[1] = x - y;
    r[2] = x * y;
    r[3] = x / y;
    f = (float)x;
    fesetround(FE_TOWARDZERO);

    for (int i = 0; i < 4; i++) {
        out[i] = r[i];
    }

    *cut = f;
}

int main(void) {
    fesetround(FE_TOWARDZERO);

    for (int i = 0; i < 200000; i++) {
        const uint64_t a = operand(i, 0);
        const uint64_t b = operand(i, a);
        double want[4];
        float cut;

        host(d(a), d(b), want, &cut);
        CHECK(u(openrac_soft_dadd(d(a), d(b))) == u(want[0]));
        CHECK(u(openrac_soft_dsub(d(a), d(b))) == u(want[1]) || want[1] == 0.0);
        CHECK(u(openrac_soft_dmul(d(a), d(b))) == u(want[2]));
        CHECK(u(openrac_soft_ddiv(d(a), d(b))) == u(want[3]));
        CHECK(uf(openrac_soft_dtof(d(a))) == uf(cut));
    }

    /* No answer: a positive quiet NaN. */
    CHECK(u(openrac_soft_ddiv(0.0, 0.0)) == 0x7FF8000000000000ull);
    CHECK(u(openrac_soft_dsub(d(0x7FF0000000000000ull), d(0x7FF0000000000000ull))) == 0x7FF8000000000000ull);
    CHECK(uf(openrac_soft_dtof(d(0x7FF8000000000000ull))) == 0x7FB00000u);

    /* By zero an infinity, and past the largest. */
    CHECK(u(openrac_soft_ddiv(-1.0, 0.0)) == 0xFFF0000000000000ull);
    CHECK(u(openrac_soft_dmul(d(0x7FE0000000000000ull), 4.0)) == 0x7FF0000000000000ull);
    CHECK(uf(openrac_soft_dtof(1e300)) == 0x7F800000u);

    /* A double with exponent 0 is a zero, and a result that small is not rounded. */
    CHECK(u(openrac_soft_dadd(d(0x000FFFFFFFFFFFFFull), 0.0)) == 0);
    CHECK(u(openrac_soft_dmul(d(0x0010000000000000ull), 0.5)) == 0x0008000000000000ull);
    CHECK(uf(openrac_soft_dtof(1e-300)) == 0);

    /* Zeros keep their sign, and a difference of nothing is positive. */
    CHECK(u(openrac_soft_dmul(-1.0, 0.0)) == 0x8000000000000000ull);
    CHECK(u(openrac_soft_dadd(-0.0, -0.0)) == 0x8000000000000000ull);
    CHECK(u(openrac_soft_dsub(1.5, 1.5)) == 0);

    fesetround(FE_TONEAREST);
    return failures == 0 ? 0 : 1;
}
