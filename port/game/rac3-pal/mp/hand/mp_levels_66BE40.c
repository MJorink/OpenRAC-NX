/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* The networked units, each frame: the messages come and the units act. The decompilation's C calls a unit's first
 * callback with nothing. On the console the unit's object is still in the argument register from the tests before the
 * call, and the callback reads it there: here it is the argument it is. The types are the decompilation's, from the
 * file this goes into. */
#include "common.h"

#define UNITS_0066BE40 50
#define SEND_FRAMES_0066BE40 15 /* between two sendings of what waits */
#define SEND_MOST_0066BE40 5
#define ANIMATED_0066BE40 0x109D /* the class of object whose animation goes on here */

/* The unit tests these two moby pointers as signed words. */
typedef struct {
    /* 0x00 */ u8 pad[0x68];
    /* 0x68 */ s32 w68;
    /* 0x6C */ u8 pad6C[0x24];
    /* 0x90 */ s32 w90;
} UnitMobyWords_0066BE40;

typedef void (*UnitCallback_0066BE40)(struct Moby*);

/* A unit past the edges of the map, on one axis. */
static __inline__ s32 outside_0066BE40(f32 at) {
    return at < 2.0f || at > 1021.0f;
}

static __inline__ void update_0066BE40(NetUnit* unit) {
    if (unit->unk_30 && unit->unk_2C) {
        ((UnitCallback_0066BE40)unit->unk_2C)(unit->obj); /* only on the console the unit is of */
    }
    if (unit->unk_28) {
        unit->unk_28(unit->obj);
    }
    if (unit->obj && unit->obj->oclass == ANIMATED_0066BE40) {
        func_003C6FE0(unit->obj);
        func_003C7C38(unit->obj);
    }
    if (outside_0066BE40(unit->obj->position.x) || outside_0066BE40(unit->obj->position.y)
        || outside_0066BE40(unit->obj->position.z)) {
        func_L39_0066C470(unit->uid);
    }
}

void func_L39_0066BE40(void) {
    s32 i;

    func_L39_0066C420_0066BE40();
    D_L39_0024CF70 = 0;
    D_L39_0024CF38 = D_001A5DF8[0];
    func_L39_0066BBB8();
    if (D_L39_0024112C % SEND_FRAMES_0066BE40 == 0) {
        func_L39_0066BD80(SEND_MOST_0066BE40);
    }
    for (i = 0; i < UNITS_0066BE40; i++) {
        NetUnit* unit = &D_L39_0033ABA0[i];

        if (unit->unk_31 == 1 && unit->obj && ((UnitMobyWords_0066BE40*)unit->obj)->w90
            && ((UnitMobyWords_0066BE40*)unit->obj)->w68) {
            update_0066BE40(unit);
        }
    }
    func_L39_0066C420_0066BE40();
}
