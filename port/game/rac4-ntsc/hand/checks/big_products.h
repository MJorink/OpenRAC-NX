// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* Big numbers whose sizes in bits (what func_01EAD5D8 returns) are up to 60 words, most of them short. */
#include "big_numbers.h"

static uint32_t number_bits(uint32_t at, int n) {
    if (at == 0x01EAD64C) {
        return (trial_seed >> 5) & 1;  // whether the modulus still fits into the sum
    }
    return (trial_seed >> (11 * n)) % ((trial_seed >> 40) & 7 ? 200 : 1920);
}

#define RETURNS(at, n, kind) number_bits(at, n)
