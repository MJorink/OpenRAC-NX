/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Sets up its globals, runs a call with a local buffer and, when that went well, the call after it; gives back the
 * last call's result, which the matching C drops. */
s32 func_L00_00556F28(s32 arg0, s32 arg1, s32 arg2) {
    s32 buf[4];
    s32 r;

    D_004A3B30[0] = arg2;
    D_004A3B34[0] = 0;
    D_004A3B38[0] = arg0;
    r = func_L00_00560B50(D_004B0B28, D_004B0B30, D_004B0B38, buf, func_L00_00556FD8);
    D_004A3B38[0] = arg0;
    D_004A3B34[0] = 0;
    if (r >= 0) {
        r = func_L00_00561548(arg2, arg1);
    }
    return r;
}
