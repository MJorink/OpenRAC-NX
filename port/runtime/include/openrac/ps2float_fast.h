/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * openrac/ps2float.h's functions, inline and on the host's float unit, for the games' translated C.
 * Each one gives the same bits as the model in port/common/ps2_float.h: where the host's result is
 * not the console's, or may not be, it asks the model.
 *
 * The calling thread must round toward zero with denormals as zero (openrac_ee_float_mode(0, 0),
 * ee.h), as the game's thread does. ps2float.h includes this file when OPENRAC_PS2FLOAT_FAST is
 * defined; code that runs on other threads must not define it. port/tests/ps2float_test.c checks
 * these against the model. */
#ifndef OPENRAC_PS2FLOAT_FAST_H
#define OPENRAC_PS2FLOAT_FAST_H

#include <stdint.h>
#include <string.h>

#include "openrac/ps2float.h"

/* Hides a value from the optimizer. It works constants out rounding to nearest, and it does not
   know the thread's rounding mode. */
#if defined(__x86_64__)
#define OPENRAC_PS2_OPAQUE(x) __asm__("" : "+x"(x))
#elif defined(__aarch64__)
#define OPENRAC_PS2_OPAQUE(x) __asm__("" : "+w"(x))
#else
#error "openrac/ps2float_fast.h: no host float barrier for this processor"
#endif

/* Returns the bits of `x`. */
static inline uint32_t openrac_ps2_bits(float x) {
    uint32_t bits;

    memcpy(&bits, &x, 4);
    return bits;
}

/* Returns the float with these bits. */
static inline float openrac_ps2_value(uint32_t bits) {
    float x;

    memcpy(&x, &bits, 4);
    return x;
}

/* Returns the biased exponent of `x`. */
static inline uint32_t openrac_ps2_exponent(float x) {
    return (openrac_ps2_bits(x) >> 23) & 0xFFu;
}

/* mul.s. The console's product can be one place below the cut one only when bits 15 to 22 of the exact
   product are zero and the second factor has a bit below its bit 16 (ps2float_test.c). An exponent of
   254 may be an overflow the host cut to its largest float. */
static inline float openrac_ps2_fast_mul(float a, float b) {
    const uint32_t x = (openrac_ps2_bits(a) & 0x7FFFFFu) | 0x800000u;
    const uint32_t y = (openrac_ps2_bits(b) & 0x7FFFFFu) | 0x800000u;
    /* The low half of the product is enough for bits 15 to 22. */
    const int may_differ = ((x * y) & 0x7F8000u) == 0 && (y & 0xFFFFu) != 0;
    float product;

    OPENRAC_PS2_OPAQUE(a);
    product = a * b;
    return __builtin_expect(!may_differ && openrac_ps2_exponent(product) < 254, 1)
               ? product
               : openrac_ps2_mul(a, b);
}

/* add.s. The adder drops the smaller operand's bits more than one place below the larger one's
   last bit; the host then adds what is left. */
static inline float openrac_ps2_fast_add(float a, float b) {
    const uint32_t x = openrac_ps2_bits(a), y = openrac_ps2_bits(b);
    const int swap = (x & 0x7FFFFFFFu) < (y & 0x7FFFFFFFu);
    const uint32_t high = swap ? y : x, low = swap ? x : y;
    const uint32_t apart = ((high >> 23) & 0xFFu) - ((low >> 23) & 0xFFu);
    /* All ones for 0 and 1 places apart, then one more bit dropped for each place. The masked
       count keeps the shift defined where `apart` is past 24 and the sum is not used. */
    const uint32_t kept = (uint32_t)((int32_t)(0xFFFFFFFFu << (apart & 31u)) >> 1);
    float larger = openrac_ps2_value(high), sum;

    OPENRAC_PS2_OPAQUE(larger);
    sum = larger + openrac_ps2_value(low & kept);
    /* 25 or more places apart: the larger operand, unchanged. */
    sum = apart < 25 ? sum : larger;
    return __builtin_expect(openrac_ps2_exponent(sum) < 254, 1) ? sum : openrac_ps2_add(a, b);
}

/* sub.s: the sum with b's sign turned. */
static inline float openrac_ps2_fast_sub(float a, float b) {
    return openrac_ps2_fast_add(a, openrac_ps2_value(openrac_ps2_bits(b) ^ 0x80000000u));
}

/* div.s, sqrt.s, rsqrt.s: the console's last bit depends on every step of its divider, so the model
   works them out. */
#define openrac_ps2_fast_div openrac_ps2_div
#define openrac_ps2_fast_sqrt openrac_ps2_sqrt
#define openrac_ps2_fast_rsqrt openrac_ps2_rsqrt

/* c.lt.s, c.le.s, c.eq.s. The host orders everything but its NaN patterns as the console does. */
static inline int openrac_ps2_fast_lt(float a, float b) {
    OPENRAC_PS2_OPAQUE(a);
    return __builtin_expect(__builtin_isunordered(a, b), 0) ? openrac_ps2_lt(a, b) : a < b;
}

static inline int openrac_ps2_fast_le(float a, float b) {
    OPENRAC_PS2_OPAQUE(a);
    return __builtin_expect(__builtin_isunordered(a, b), 0) ? openrac_ps2_le(a, b) : a <= b;
}

static inline int openrac_ps2_fast_gt(float a, float b) {
    OPENRAC_PS2_OPAQUE(a);
    return __builtin_expect(__builtin_isunordered(a, b), 0) ? openrac_ps2_gt(a, b) : a > b;
}

static inline int openrac_ps2_fast_ge(float a, float b) {
    OPENRAC_PS2_OPAQUE(a);
    return __builtin_expect(__builtin_isunordered(a, b), 0) ? openrac_ps2_ge(a, b) : a >= b;
}

static inline int openrac_ps2_fast_eq(float a, float b) {
    OPENRAC_PS2_OPAQUE(a);
    return __builtin_expect(__builtin_isunordered(a, b), 0) ? openrac_ps2_eq(a, b) : a == b;
}

/* cvt.s.w: the thread's rounding cuts an integer of more than 24 bits. */
static inline float openrac_ps2_fast_itof(int32_t i) {
    __asm__("" : "+r"(i));
    return (float)i;
}

/* cvt.w.s. Below 2^30 the host's conversion, which also cuts toward zero, cannot overflow. */
static inline int32_t openrac_ps2_fast_ftoi(float x) {
    return __builtin_expect(openrac_ps2_exponent(x) < 157, 1) ? (int32_t)x : openrac_ps2_ftoi(x);
}

#endif /* OPENRAC_PS2FLOAT_FAST_H */
