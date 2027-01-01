/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Draws a text entry's part when its font has one of four styles. The matching C drops the result its caller
 * tests: that of the draw, and 0 when the font has none of them. */
s32 func_01F00D68(u8 *arg0, s32 arg1) {
    s32 font = *(u32 *)(*(u32 *)(arg0 + 0x80) + 4);
    s32 text;

    if (func_01EED8A4(font, 0x11, 0) == 0 && func_01EED8A4(font, 0x11, 1) == 0 && func_01EED8A4(font, 0x11, 3) == 0
        && func_01EED8A4(font, 0x11, 2) == 0) {
        return 0;
    }
    text = *(u32 *)(*(u32 *)(arg0 + 0x80));
    if (text == 0) {
        func_01F0C090(D_0019DC20, 0x16D);
    }
    return ((s32 (*)(u8 *, s32, s32, s32, s32))func_01EF4188)(arg0, font, text, *(s32 *)arg0, arg1);
}
