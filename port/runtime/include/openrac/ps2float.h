/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The EE FPU's single-precision arithmetic in software, for C that has to compute as the console
 * does: functions hostgen translates this way (hostgen.json "ps2_float";
 * port/tools/hostgen/lower.py) and the port's own C (host/, hand/). The model is
 * port/common/ps2_float.h's: no infinities, NaNs or denormals (an exponent of 0 is zero, one of
 * 255 an ordinary number), every result cut toward zero to 24 bits, the adder drops the smaller
 * operand's bits more than one place below the larger one's last bit before it adds, an overflow
 * saturates to +-0x7FFFFFFF and an underflow is zero.
 *
 * The rest of the port computes in the host's floats with the thread rounding toward zero and
 * denormals as zero (openrac_ee_float_mode, ee.h), and openrac_fdiv's saturating divide
 * (guest.h). That is the EE's arithmetic for most of what the game computes, but not all of it:
 * the adder above, and a result past the largest float (+-0x7FFFFFFF here, an infinity or
 * FLT_MAX on the host). A function whose result is cut to an integer, or compared, where one
 * last place decides, computes through these functions instead.
 *
 * The values travel as floats holding the console's bit patterns: a pattern the host reads as a
 * NaN or an infinity (a divide by zero's 0x7FFFFFFF) is an ordinary number here, so code built
 * this way compares and converts floats only through these functions. */
#ifndef OPENRAC_PS2FLOAT_H
#define OPENRAC_PS2FLOAT_H

#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* add.s, sub.s, mul.s, div.s. A divisor with exponent 0 gives +-0x7FFFFFFF, the operands' signs
   XORed; a dividend with exponent 0 gives a zero of that sign. */
float openrac_ps2_add(float a, float b);
float openrac_ps2_sub(float a, float b);
float openrac_ps2_mul(float a, float b);
float openrac_ps2_div(float a, float b);

/* sqrt.s: the root of |x|, cut (a zero for an exponent of 0). rsqrt.s: a over the cut root of
   |b|, cut again; b with exponent 0 gives +-0x7FFFFFFF by a's sign. */
float openrac_ps2_sqrt(float x);
float openrac_ps2_rsqrt(float a, float b);

/* c.lt.s, c.le.s, c.eq.s: sign and magnitude, every zero equal. 1 when true. gt and ge are lt
   and le with the operands swapped, for a > b and a >= b with their operands in source order. */
int openrac_ps2_lt(float a, float b);
int openrac_ps2_le(float a, float b);
int openrac_ps2_gt(float a, float b);
int openrac_ps2_ge(float a, float b);
int openrac_ps2_eq(float a, float b);

/* cvt.s.w: a signed integer as a float, cut to 24 bits. cvt.w.s: a float as a signed integer,
   toward zero, saturating by its sign out of range (an exponent of 255 too, which the host
   reads as a NaN); an exponent of 0 is 0. */
float openrac_ps2_itof(int32_t i);
int32_t openrac_ps2_ftoi(float x);

/* add.s, sub.s and mul.s once more, inline and in the host's floats, for code that runs with the
 * thread rounding toward zero and denormals as zero (openrac_ee_float_mode, ee.h) and does enough
 * arithmetic for the calls above to count (rac1's collision queries: 5% of the Switch's game thread,
 * Dec 2026). In that mode the host's product is the EE's, and so is its sum once the smaller
 * operand's low bits are dropped, but for results at the top of the range (exponent 254 and 255:
 * the host saturates otherwise, or read an infinity or a NaN): those go to the functions above.
 * In any other mode the answers are wrong. ps2float_test holds the two to the same bits. */
static inline uint32_t openrac_ps2_bits_(float x) {
    uint32_t u;
    memcpy(&u, &x, 4);
    return u;
}

static inline float openrac_ps2_float_(uint32_t u) {
    float x;
    memcpy(&x, &u, 4);
    return x;
}

/* Whether a host result is the EE's: a zero, or an exponent of 1..253. A denormal is not (the
 * compiler may fold x * 1 to x, which leaves one). */
static inline int openrac_ps2_plain_(float r) {
    const uint32_t twice = openrac_ps2_bits_(r) << 1;
    return __builtin_expect(twice - 0x01000000u < 0xFD000000u, 1) || twice == 0;
}

static inline float openrac_ps2_mul_ee(float a, float b) {
    const float r = a * b;
    return openrac_ps2_plain_(r) ? r : openrac_ps2_mul(a, b);
}

/* An operand without its bits more than one place below the other's last bit: `below` is how far its
 * exponent is under the other's. All of it goes at 25. */
static inline uint32_t openrac_ps2_cut_(uint32_t x, int below) {
    const uint32_t cut = below > 24 ? 0 : x & (~(uint32_t)0 << ((below - 1) & 31));
    return below > 1 ? cut : x;
}

static inline float openrac_ps2_add_ee(float a, float b) {
    const uint32_t x = openrac_ps2_bits_(a), y = openrac_ps2_bits_(b);
    const int over = (int)((x >> 23) & 0xFF) - (int)((y >> 23) & 0xFF);
    const float r =
        openrac_ps2_float_(openrac_ps2_cut_(x, -over)) + openrac_ps2_float_(openrac_ps2_cut_(y, over));
    return openrac_ps2_plain_(r) ? r : openrac_ps2_add(a, b);
}

static inline float openrac_ps2_sub_ee(float a, float b) {
    return openrac_ps2_add_ee(a, openrac_ps2_float_(openrac_ps2_bits_(b) ^ 0x80000000u));
}

/* The same for code that may name two constants, as translated C does: those go to the functions,
 * since the compiler would fold them rounding to nearest. */
#define OPENRAC_PS2_CONSTANTS_(a, b) (__builtin_constant_p(a) && __builtin_constant_p(b))
static inline float openrac_ps2_add_any(float a, float b) {
    return OPENRAC_PS2_CONSTANTS_(a, b) ? openrac_ps2_add(a, b) : openrac_ps2_add_ee(a, b);
}
static inline float openrac_ps2_sub_any(float a, float b) {
    return OPENRAC_PS2_CONSTANTS_(a, b) ? openrac_ps2_sub(a, b) : openrac_ps2_sub_ee(a, b);
}
static inline float openrac_ps2_mul_any(float a, float b) {
    return OPENRAC_PS2_CONSTANTS_(a, b) ? openrac_ps2_mul(a, b) : openrac_ps2_mul_ee(a, b);
}

/* A game's translated C built with this computes inline wherever it names the functions
 * (cmake/Games.cmake: Going Commando, whose collision queries hostgen translates). */
#ifdef OPENRAC_PS2_FLOAT_INLINE
#define openrac_ps2_add(a, b) openrac_ps2_add_any(a, b)
#define openrac_ps2_sub(a, b) openrac_ps2_sub_any(a, b)
#define openrac_ps2_mul(a, b) openrac_ps2_mul_any(a, b)
#include "openrac/guest_hot.h"
#endif

#ifdef __cplusplus
}
#endif

#endif /* OPENRAC_PS2FLOAT_H */
