/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The console's double arithmetic. The EE has no doubles: its programs work on them in libgcc's software (dp-bit.c),
 * which rounds to the nearest, a tie to the even one. The port's game thread rounds toward zero, as the EE's floats
 * do (openrac_ee_float_mode, ee.h), so a double worked out there by the host is one unit in the last place off half
 * the time, and so is the float it is cut to. These give the console's bits in any rounding mode: hostgen.json
 * "ps2_double" uses them for the game's C operators and its libgcc calls
 * (port/trespasser/translator/lower/lower.py and hostgen.py).
 *
 * As there, a double with exponent 0 is a zero, a result too small for a double keeps the bits it has left (which the
 * next operation reads as a zero), and zero over zero, or infinities that cancel, are 0x7FF8000000000000. */
#ifndef OPENRAC_PS2DOUBLE_H
#define OPENRAC_PS2DOUBLE_H

#include <stdint.h>
#include <string.h>

/* What a number is. */
enum openrac_ps2d_kind { OPENRAC_PS2D_NAN, OPENRAC_PS2D_ZERO, OPENRAC_PS2D_NUMBER, OPENRAC_PS2D_INFINITY };

/* A double taken apart: its fraction with the leading one at bit 60 and eight guard bits below the last one (a NaN's
 * as it stands). */
struct openrac_ps2d {
    enum openrac_ps2d_kind kind;
    int sign;
    int exponent;
    uint64_t fraction;
};

#define OPENRAC_PS2D_ONE (1ull << 60)
#define OPENRAC_PS2D_QUIET (1ull << 51)

static inline struct openrac_ps2d openrac_ps2d_unpack(double value) {
    struct openrac_ps2d out;
    uint64_t bits;

    memcpy(&bits, &value, 8);
    out.sign = (int)(bits >> 63);
    out.exponent = (int)(bits >> 52 & 0x7FF);
    out.fraction = bits & 0xFFFFFFFFFFFFFull;

    if (out.exponent == 0) {
        out.kind = OPENRAC_PS2D_ZERO;
    } else if (out.exponent == 0x7FF) {
        out.kind = out.fraction == 0 ? OPENRAC_PS2D_INFINITY : OPENRAC_PS2D_NAN;
    } else {
        out.kind = OPENRAC_PS2D_NUMBER;
        out.exponent -= 0x3FF;
        out.fraction = out.fraction << 8 | OPENRAC_PS2D_ONE;
    }

    return out;
}

/* The bits of a number whose fraction has `guards` guard bits below a last place at bit 0 of `width` bits, rounded to
 * the nearest: the exponent field and the fraction. `bias` is also the largest exponent. */
static inline uint64_t openrac_ps2d_round(uint64_t fraction, int exponent, int guards, int width, int bias) {
    const uint64_t half = 1ull << (guards - 1);
    const uint64_t mask = (1ull << guards) - 1;
    uint64_t field;

    if (fraction == 0) {
        return 0;
    }

    /* Too small: the bits that are left, not rounded. */
    if (exponent < 1 - bias) {
        const int shift = 1 - bias - exponent;

        return shift >= 64 ? 0 : fraction >> shift >> guards;
    }

    if (exponent > bias) {
        return (uint64_t)(2 * bias + 1) << width;
    }

    field = (uint64_t)(exponent + bias);

    if ((fraction & mask) == half) {
        fraction += (fraction >> guards & 1) != 0 ? half : 0;
    } else {
        fraction += half - 1;
    }

    /* Rounded up to the next power of two. */
    if (fraction >= 1ull << (width + guards + 1)) {
        fraction >>= 1;
        field++;
    }

    return field << width | (fraction >> guards & ((1ull << width) - 1));
}

static inline double openrac_ps2d_pack(struct openrac_ps2d in) {
    uint64_t bits = 0;
    double out;

    switch (in.kind) {
        case OPENRAC_PS2D_NAN: bits = 0x7FFull << 52 | in.fraction | OPENRAC_PS2D_QUIET; break;
        case OPENRAC_PS2D_INFINITY: bits = 0x7FFull << 52; break;
        case OPENRAC_PS2D_ZERO: break;
        case OPENRAC_PS2D_NUMBER: bits = openrac_ps2d_round(in.fraction, in.exponent, 8, 52, 0x3FF); break;
    }

    bits |= (uint64_t)(in.sign & 1) << 63;
    memcpy(&out, &bits, 8);
    return out;
}

/* The NaN of an operation that has no answer. */
static inline struct openrac_ps2d openrac_ps2d_none(void) {
    const struct openrac_ps2d none = {OPENRAC_PS2D_NAN, 0, 0, 0};

    return none;
}

/* `fraction` moved down by `places`, with bit 0 set when a bit that was set is lost. */
static inline uint64_t openrac_ps2d_down(uint64_t fraction, int places) {
    if (places == 0) {
        return fraction;
    }

    if (places >= 64) {
        return 0;
    }

    return fraction >> places | ((fraction & ((1ull << places) - 1)) != 0);
}

static inline struct openrac_ps2d openrac_ps2d_sum(struct openrac_ps2d a, struct openrac_ps2d b) {
    struct openrac_ps2d out;

    if (a.kind == OPENRAC_PS2D_NAN || b.kind == OPENRAC_PS2D_NAN) {
        return a.kind == OPENRAC_PS2D_NAN ? a : b;
    }

    if (a.kind == OPENRAC_PS2D_INFINITY) {
        return b.kind == OPENRAC_PS2D_INFINITY && a.sign != b.sign ? openrac_ps2d_none() : a;
    }

    if (b.kind == OPENRAC_PS2D_INFINITY) {
        return b;
    }

    if (b.kind == OPENRAC_PS2D_ZERO) {
        if (a.kind == OPENRAC_PS2D_ZERO) {
            a.sign &= b.sign;
        }

        return a;
    }

    if (a.kind == OPENRAC_PS2D_ZERO) {
        return b;
    }

    out.kind = OPENRAC_PS2D_NUMBER;

    /* The smaller moved down to the larger's exponent. */
    if (a.exponent > b.exponent) {
        b.fraction = openrac_ps2d_down(b.fraction, a.exponent - b.exponent);
        out.exponent = a.exponent;
    } else {
        a.fraction = openrac_ps2d_down(a.fraction, b.exponent - a.exponent);
        out.exponent = b.exponent;
    }

    if (a.sign == b.sign) {
        out.sign = a.sign;
        out.fraction = a.fraction + b.fraction;

        if (out.fraction >= OPENRAC_PS2D_ONE << 1) {
            out.fraction = openrac_ps2d_down(out.fraction, 1);
            out.exponent++;
        }

        return out;
    }

    /* A difference of nothing is a positive zero. */
    out.sign = a.fraction == b.fraction ? 0 : (a.fraction > b.fraction ? a.sign : b.sign);
    out.fraction = a.fraction > b.fraction ? a.fraction - b.fraction : b.fraction - a.fraction;

    while (out.fraction != 0 && out.fraction < OPENRAC_PS2D_ONE) {
        out.fraction <<= 1;
        out.exponent--;
    }

    return out;
}

/* `fraction` with a tie at its guard bits broken by what is lost below them. */
static inline uint64_t openrac_ps2d_untie(uint64_t fraction, uint64_t below) {
    if ((fraction & 0xFF) == 0x80 && ((fraction & 0x100) != 0 || below != 0)) {
        fraction += 0x80;
    }

    return fraction;
}

/* a + b, a - b (libgcc's dpadd, dpsub). */
static inline double openrac_soft_dadd(double a, double b) {
    return openrac_ps2d_pack(openrac_ps2d_sum(openrac_ps2d_unpack(a), openrac_ps2d_unpack(b)));
}

static inline double openrac_soft_dsub(double a, double b) {
    struct openrac_ps2d right = openrac_ps2d_unpack(b);

    right.sign ^= 1;
    return openrac_ps2d_pack(openrac_ps2d_sum(openrac_ps2d_unpack(a), right));
}

/* a * b (dpmul). */
static inline double openrac_soft_dmul(double a, double b) {
    struct openrac_ps2d x = openrac_ps2d_unpack(a);
    struct openrac_ps2d y = openrac_ps2d_unpack(b);
    const int sign = x.sign != y.sign;

    if (x.kind != OPENRAC_PS2D_NUMBER || y.kind != OPENRAC_PS2D_NUMBER) {
        /* The one that decides: a NaN, then an infinity, then a zero. */
        struct openrac_ps2d out = x;

        if (x.kind == OPENRAC_PS2D_NAN) {
            out = x;
        } else if (y.kind == OPENRAC_PS2D_NAN) {
            out = y;
        } else if (x.kind == OPENRAC_PS2D_INFINITY || y.kind == OPENRAC_PS2D_INFINITY) {
            if (x.kind == OPENRAC_PS2D_ZERO || y.kind == OPENRAC_PS2D_ZERO) {
                return openrac_ps2d_pack(openrac_ps2d_none());
            }

            out.kind = OPENRAC_PS2D_INFINITY;
        } else {
            out.kind = OPENRAC_PS2D_ZERO;
        }

        out.sign = sign;
        return openrac_ps2d_pack(out);
    }

    {
        /* The 128-bit product, its high half with the leading one at bit 56 or 57. */
        const uint64_t xl = x.fraction & 0xFFFFFFFFu;
        const uint64_t xh = x.fraction >> 32;
        const uint64_t yl = y.fraction & 0xFFFFFFFFu;
        const uint64_t yh = y.fraction >> 32;
        const uint64_t middle = (xl * yl >> 32) + (xh * yl & 0xFFFFFFFFu) + (xl * yh & 0xFFFFFFFFu);
        uint64_t high = xh * yh + (xh * yl >> 32) + (xl * yh >> 32) + (middle >> 32);
        uint64_t low = x.fraction * y.fraction;

        x.exponent += y.exponent + 4;

        while (high < OPENRAC_PS2D_ONE) {
            high = high << 1 | low >> 63;
            low <<= 1;
            x.exponent--;
        }

        x.sign = sign;
        x.fraction = openrac_ps2d_untie(high, low);
    }

    return openrac_ps2d_pack(x);
}

/* a / b (dpdiv): by zero an infinity. */
static inline double openrac_soft_ddiv(double a, double b) {
    struct openrac_ps2d x = openrac_ps2d_unpack(a);
    const struct openrac_ps2d y = openrac_ps2d_unpack(b);
    uint64_t quotient = 0;
    uint64_t rest = x.fraction;

    if (x.kind == OPENRAC_PS2D_NAN || y.kind == OPENRAC_PS2D_NAN) {
        return openrac_ps2d_pack(x.kind == OPENRAC_PS2D_NAN ? x : y);
    }

    x.sign ^= y.sign;

    if (x.kind != OPENRAC_PS2D_NUMBER) {
        return openrac_ps2d_pack(x.kind == y.kind ? openrac_ps2d_none() : x);
    }

    if (y.kind != OPENRAC_PS2D_NUMBER) {
        x.kind = y.kind == OPENRAC_PS2D_ZERO ? OPENRAC_PS2D_INFINITY : OPENRAC_PS2D_ZERO;
        return openrac_ps2d_pack(x);
    }

    x.exponent -= y.exponent;

    if (rest < y.fraction) {
        rest <<= 1;
        x.exponent--;
    }

    for (uint64_t bit = OPENRAC_PS2D_ONE; bit != 0; bit >>= 1) {
        if (rest >= y.fraction) {
            quotient |= bit;
            rest -= y.fraction;
        }

        rest <<= 1;
    }

    x.fraction = openrac_ps2d_untie(quotient, rest);
    return openrac_ps2d_pack(x);
}

/* A double as a float (dptofp): to the nearest, an infinity past the largest. */
static inline float openrac_soft_dtof(double value) {
    const struct openrac_ps2d in = openrac_ps2d_unpack(value);
    /* Seven guard bits, the last set when a bit that was set is cut. */
    const uint32_t fraction = (uint32_t)(in.fraction >> 30) | ((in.fraction & 0x3FFFFFFF) != 0);
    uint32_t bits = 0;
    float out;

    switch (in.kind) {
        case OPENRAC_PS2D_NAN: bits = 0x7F800000u | fraction | 0x100000u; break;
        case OPENRAC_PS2D_INFINITY: bits = 0x7F800000u; break;
        case OPENRAC_PS2D_ZERO: break;
        case OPENRAC_PS2D_NUMBER: bits = (uint32_t)openrac_ps2d_round(fraction, in.exponent, 7, 23, 0x7F); break;
    }

    bits |= (uint32_t)in.sign << 31;
    memcpy(&out, &bits, 4);
    return out;
}

#endif
