// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
#include "joints.h"
static void seed_(uint32_t* a) {
    joints(a, 0);
    for (uint32_t at = 0; at < 0x800; at += 16) {
        for (uint32_t i = 0; i < 12; i += 4) {
            WF(0x70002000u + at + i, rndf(-300, 300));
        }
    }
}
#define SEED(a) seed_(a)
