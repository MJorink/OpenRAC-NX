/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The console's way to VU0's program memory. The port has the programs it carries as C
 * (host/vu0_programs.c), so nothing is sent; as rac3-pal's KickVif0Chain (host/dma.c). */
#include "openrac/guest.h"

void func_0015A078(unsigned int chain);

/* 0x0015A078: waits for VIF0's channel, starts it on the chain and waits until it is through. The callers
 * (0x0015ADA8, 0x0015BBF8) send the resident programs D_0010F1E0 and D_001170D0. */
void func_0015A078(unsigned int chain) {
    (void)chain;
}
