/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Up Your Arsenal's distance to a point, whose matching C is void: it leaves the result of the
 * function it calls last in the register, and its callers read it. Returned here. */
#include "common.h"

/* The distance in space for an object in the air, else the distance in the plane. */
f32 func_L05_00355D00(struct Moby *o, vu0_q *v) {
    vu0_q t = *v;

    if (((struct SoldierBotVars *)o->pvar)->delayed != 0 || ((s32 (*)(struct Moby *))func_L05_00355B30)(o) != 0) {
        return ((f32 (*)(void *, void *))func_0038CF00)(&o->position, &t);
    }
    return ((f32 (*)(void *, void *))func_0038CF38)(&o->position, &t);
}
