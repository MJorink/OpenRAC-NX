/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Moves a shot on by its step (x, y and z; w is kept). The matching C is void, but its caller takes the place the
 * shot was at, which the code loads into $v0 to add to. */
vu0_q func_L01_00417050(Moby *obj) {
    vu0_q was = obj->position;

    obj->position = vu0_add_xyz(was, *(vu0_q *)obj->pvar);
    return was;
}
