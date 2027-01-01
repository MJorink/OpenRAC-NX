// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* A small number of bytes. */
#define SEED(a) (a)[2] = rnd(8) ? rnd(200) : -rnd(3)
