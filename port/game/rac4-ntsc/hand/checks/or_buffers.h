// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
/* func_00453838: three buffers apart, 1 to 256 bytes. */
#define SEED(a) (a[0] = 0x01810000u, a[1] = 0x01820000u, a[2] = 0x01830000u, a[3] = 1 + rnd(256))
