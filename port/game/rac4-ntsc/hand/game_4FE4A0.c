/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's hand-written code keeps the caller's registers in VU0's memory while it works with all of them: this
 * routine puts $16 to $23 and $vf1 to $vf14 there by VU0's programs 0xE90 and 0xE10, and func_004FE4D8 gets them back.
 * The code between them is the port's own or C, which has no registers of a caller to save. */
#include "common.h"

/* save_caller_registers. */
void func_004FE4A0(void) {
}
