// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* The last hit's word: any, or one with no material. */
#define SEED(a) W32(0x00239740u + 0x1C, rnd(3) ? rnd(64) : static_cast<uint32_t>(next64()))
