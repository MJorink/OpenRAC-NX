/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* The settings' 88 bytes. The matching C has the loads of its aligned loop in inline assembly. */
static __inline__ void copy_settings(u8 *to, const u8 *from) {
    s32 i;

    for (i = 0; i < 88; i++) {
        to[i] = from[i];
    }
}
