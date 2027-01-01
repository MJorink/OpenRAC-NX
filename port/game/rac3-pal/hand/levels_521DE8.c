/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Up Your Arsenal's flash of a multiplayer weapon, whose matching C adds two vectors in inline VU0
 * assembly, which hostgen leaves out. The same C with the sum in C. */
#include "common.h"
#include "vu0.h"

void func_L39_00521DE8(void *arg) {
    struct Moby *obj = arg;
    TwinGunQuadVars *data = obj->pvar;
    TwinGunQuadViewer *t = data->player;
    vu0_v4 m[4];
    TwinGunFlashQuad p;
    f32 s1, s2;
    s32 i;
    vu0_q qa, qb;

    s1 = func_L39_005B4410(0.75f, 0.95f);
    s2 = func_L39_005B4410(2.0f, 2.5f);
    m[0] = obj->matrix[1];
    vec_sub_ba(&m[1], &t->unk_23A0, &obj->position);
    func_0038CE90(&m[2], &m[1], &m[0]);
    func_0038CF68(&m[2], &m[2], s1);
    func_0038CF68(&m[0], &m[0], s2);
    m[0].w = 0.0f;
    m[1].w = 0.0f;
    m[2].w = 0.0f;
    func_003D93B0(&p, 0x3F, 1, 0x80);
    p.unk_50 = 0;
    p.unk_54 = 0;
    p.unk_58 = 0;
    p.unk_5C = 1.0f;
    p.unk_60 = 1.0f;
    p.unk_64 = 0;
    p.unk_68 = 1.0f;
    p.unk_6C = 1.0f;
    for (i = 0; i < 4; i++) {
        qzero(&p.v[i]);
        if (i < 2) {
            p.v[i].x = 0.0f;
        } else {
            p.v[i].x = 1.0f;
        }
        p.v[i].y = 0.0f;
        if (i & 1) {
            p.v[i].z = 1.0f;
        } else {
            p.v[i].z = -1.0f;
        }
        p.v[i].w = 1.0f;
        p.c[i] = 0x7FFFFFFF;
    }
    *(vu0_q *)&p.unk_90 = 0;
    p.unk_90.y = -2.0f;
    func_0038D000(&m[3], &p.unk_90, &obj->matrix[0]);
    vec_add_ab(&m[3], &m[3], data->unk_64 != 0 ? &data->unk_00 : &data->unk_10);
    m[3].w = 1.0f;
    func_003D2DA0(&p, m, 0);
}
