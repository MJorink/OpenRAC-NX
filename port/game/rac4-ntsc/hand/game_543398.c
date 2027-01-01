/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Two kill records per slot. Local deaths can arrive after the last free record was
 * taken by a remote one. The next table is Conquest's node timers. */
void func_00543398(const void *record) {
    if ((u32)D_00220E4C / 2 < 10) {
        func_00453718(&D_00354EA0[D_00220E4C], record, 0x18);
        D_00220E4C++;
    }
}
