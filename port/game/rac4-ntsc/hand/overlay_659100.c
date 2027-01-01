/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* func_L00_0069C148 as the levels have it: the object a handle stands for has the value at +0x14 there, and at +0x1C
 * in level 0, whose copy is the decompilation's. */
#include "common.h"

typedef struct Object Object;
typedef struct {
    void *unused[5];
    s32 (*supports)(Object *, u32);
} Vtable;
struct Object {
    s32 f0, f4;
    Vtable *vtable;
    s32 fC, f10;
    f32 f14;
};
typedef struct {
    s32 f0;
    s32 *context;
} Manager;

extern Manager D_L01_002239F8[];
extern u32 D_L01_002205E8;
extern Manager *func_005010E0(void);
extern Object *func_005005E8(void *world, s32 handle);

f32 func_L01_00659100(s32 handle);
f32 func_L01_00659100(s32 handle)
{
    Manager *manager = D_L01_002239F8[0].context ? D_L01_002239F8 : func_005010E0();
    void *world = 0;
    Object *object;
    if (manager->context)
        world = (void *)manager->context[manager->context[5]];
    object = func_005005E8(world, handle);
    if (object && object->vtable->supports(object, D_L01_002205E8))
        return object->f14;
    return 255.0f;
}
