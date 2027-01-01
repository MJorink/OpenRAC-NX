// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// openrac/ps2float.h: the C entry points to port/common/ps2_float.h's model of the EE's float
// arithmetic, for the functions hostgen translates with it (hostgen.json "ps2_float") and for the
// port's own C that computes as the console does. The games' library links it
// (cmake/Games.cmake).

#include "openrac/ps2float.h"

#include <bit>
#include <cstdint>

#include "common/ps2_float.h"

#if defined(__x86_64__)
#include <xmmintrin.h>
#endif

namespace {

namespace ps2 = openrac::ps2;

// Returns the bit pattern the float `x` carries.
std::uint32_t bits(float x) {
    return std::bit_cast<std::uint32_t>(x);
}

// Returns a float carrying the bit pattern `x`.
float value(std::uint32_t x) {
    return std::bit_cast<float>(x);
}

// Returns where `x` sorts in the EE's comparisons: by sign and magnitude, every zero (exponent 0)
// equal.
std::int64_t key(float x) {
    const std::uint32_t u = bits(x);

    // Every zero, of either sign and any fraction, sorts as one value.
    if ((u & 0x7F800000u) == 0) {
        return 0;
    }

    const auto magnitude = static_cast<std::int64_t>(u & ps2::kMax);

    return (u & ps2::kSign) != 0 ? -magnitude : magnitude;
}

// Hides a value from the optimizer, which could move the operation on it out of the scope of a
// NearestMode or work it out itself.
template <typename T>
inline void opaque(T& x) {
#if defined(__x86_64__)
    __asm__ __volatile__("" : "+x"(x));
#elif defined(__aarch64__)
    __asm__ __volatile__("" : "+w"(x));
#endif
}

// While it lives, the thread rounds to nearest and keeps denormals; then its own mode is back.
class NearestMode {
public:
    NearestMode() {
#if defined(__x86_64__)
        saved_ = _mm_getcsr();
        // Rounding is bits 13 and 14, flush to zero bit 15, denormals are zero bit 6.
        _mm_setcsr(saved_ & ~0xE040u);
#elif defined(__aarch64__)
        __asm__ __volatile__("mrs %0, fpcr" : "=r"(saved_));
        // Rounding is bits 22 and 23, flush to zero bit 24.
        const std::uint64_t nearest = saved_ & ~(std::uint64_t{7} << 22);
        __asm__ __volatile__("msr fpcr, %0" : : "r"(nearest));
#endif
    }

    ~NearestMode() {
#if defined(__x86_64__)
        _mm_setcsr(saved_);
#elif defined(__aarch64__)
        __asm__ __volatile__("msr fpcr, %0" : : "r"(saved_));
#endif
    }

    NearestMode(const NearestMode&) = delete;
    NearestMode& operator=(const NearestMode&) = delete;

private:
#if defined(__aarch64__)
    std::uint64_t saved_ = 0;
#else
    std::uint32_t saved_ = 0;
#endif
};

// Returns `operation` of two doubles, rounded to nearest.
template <typename Operation>
double nearest(double a, double b, Operation operation) {
    const NearestMode mode;
    opaque(a);
    opaque(b);
    double result = operation(a, b);

    opaque(result);
    return result;
}

}  // namespace

extern "C" {

float openrac_ps2_add(float a, float b) {
    return value(ps2::add(bits(a), bits(b)));
}

float openrac_ps2_sub(float a, float b) {
    return value(ps2::sub(bits(a), bits(b)));
}

float openrac_ps2_mul(float a, float b) {
    return value(ps2::mul(bits(a), bits(b)));
}

float openrac_ps2_div(float a, float b) {
    return value(ps2::div(bits(a), bits(b)));
}

float openrac_ps2_sqrt(float x) {
    return value(ps2::sqrt(bits(x)));
}

float openrac_ps2_rsqrt(float a, float b) {
    return value(ps2::rsqrt(bits(a), bits(b)));
}

int openrac_ps2_lt(float a, float b) {
    return key(a) < key(b) ? 1 : 0;
}

int openrac_ps2_le(float a, float b) {
    return key(a) <= key(b) ? 1 : 0;
}

int openrac_ps2_gt(float a, float b) {
    return key(b) < key(a) ? 1 : 0;
}

int openrac_ps2_ge(float a, float b) {
    return key(b) <= key(a) ? 1 : 0;
}

int openrac_ps2_eq(float a, float b) {
    return key(a) == key(b) ? 1 : 0;
}

float openrac_ps2_itof(std::int32_t i) {
    return value(ps2::itof0(i));
}

std::int32_t openrac_ps2_ftoi(float x) {
    return ps2::ftoi(bits(x), 0);
}

double openrac_ps2_dadd(double a, double b) {
    return nearest(a, b, [](double x, double y) { return x + y; });
}

double openrac_ps2_dsub(double a, double b) {
    return nearest(a, b, [](double x, double y) { return x - y; });
}

double openrac_ps2_dmul(double a, double b) {
    return nearest(a, b, [](double x, double y) { return x * y; });
}

double openrac_ps2_ddiv(double a, double b) {
    return nearest(a, b, [](double x, double y) { return x / y; });
}

float openrac_ps2_dtof(double x) {
    const NearestMode mode;
    opaque(x);
    auto result = static_cast<float>(x);

    opaque(result);
    return result;
}

}  // extern "C"
