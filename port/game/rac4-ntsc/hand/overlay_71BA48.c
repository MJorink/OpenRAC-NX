/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Moves a menu page's frame of the selected row to `row`, or hides it for -1. The matching C hides it with
 * the kind alone: the frame's number is still in $a1 from the test above, where the translation handed on `row`
 * and cleared a record before the first. The local game's STAGING kept the frame of the page before it. */
void func_L00_0071BA48(MpScreen* page, u32 row) {
    const u32 frame = page->hint_element;
    const s32 kind = (page->unkA9 ^ 1) ? 0 : 4;

    if (frame >= 4 || (page->hint == (s32)row && row != 0xFFFFFFFFU)) {
        return;
    }

    page->hint = row;

    if (row == 0xFFFFFFFFU) {
        ((s32 (*)(s32, s32))func_L00_00623B50)(kind, frame);
        return;
    }

    func_L00_00623A60(kind, frame, page->widget_id_base | row, 0);
    func_L00_00623C30(kind, page->hint_element, 1);
    func_L00_00623B08(kind, page->hint_element);
}
