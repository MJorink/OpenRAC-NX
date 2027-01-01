/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's wait for a scratchpad transfer, in C: hand-written assembly in the decompilation (ASM_FUNC in
 * src/overlays/shared/L00_00671744.c). */
#include "common.h"

/* Waits while the channel whose registers start 0x3000 below `registers` is busy. The port's transfers are over when they
 * have been asked for. (The disc also puts the scratchpad's address in $31 for its assembly.) */
void func_L00_00671744(u8 *registers) {
    while (*(volatile u32 *)(registers - 0x3000) & 0x100) {
    }
}
