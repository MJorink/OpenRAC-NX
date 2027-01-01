/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Included before each unit discdiff.py and discgate.py compile: a call through a pointer tells the test
 * what the C passes. Where the address is a function the case knows, its declaration says which registers
 * to compare; where it is not (a trial's random word), only the call itself can. */
#ifndef DISCDIFF_POINTERS_H
#define DISCDIFF_POINTERS_H

#include "openrac/guest.h"

#ifdef __cplusplus
extern "C" {
#endif

/* openrac_guest_function and openrac_guest_call_regs, with the call's type or its arguments as text. */
openrac_host_fn discdiff_function(const char* type, gaddr address);
uint64_t discdiff_call_regs(
    const char* text, gaddr address, const uint64_t* general, const float* single, float* result,
    int float_result
);

#ifdef __cplusplus
}
#endif

#undef GFN
#define GFN(T, a) ((T)discdiff_function(#T, a))
#define openrac_guest_call_regs(...) discdiff_call_regs(#__VA_ARGS__, __VA_ARGS__)
#define openrac_guest_call_a0(address, a0)                                                              \
    ({                                                                                                  \
        float fr_;                                                                                      \
        uint64_t a0_ = (gaddr)(a0);                                                                     \
        (void)openrac_guest_call_regs(address, (const uint64_t[8]){a0_, 0}, (const float[8]){0.0f}, &fr_, 0); \
    })

#endif
