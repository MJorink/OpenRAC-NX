/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* The front end's swaying part, by hand: the console keeps the move's w in the position it stores, and the
 * translation of the matching C keeps the position's own. The same C with
 * that w and the time of the 60 Hz patch (tables/pal60.tsv). The levels' copies run it too
 * (tables/frontbin_copies.tsv). */
#include "common.h"
#include "vu0.h"

void func_003C6990(struct Moby *o, MobySway *c, vu0_v4 *tgt) {
    vu0_v4 a, b;
    f32 cc[4] __attribute__((aligned(16)));
    vu0_v4 e, g, f, h[3], i, k, l;
    s32 n;
    f32 *pe;
    s32 r;
    s32 m;
    a = o->position;
    b = o->rotation;
    func_0011A264(cc, 0, 0x10);
    if (tgt != 0 || (D_1A4BE0.ground_moby == o && D_1A4BE0.ground_frames >= 2)) {
        if (tgt != 0) vec_sub_ab(&e, tgt, &o->position);
        else vec_sub_ab(&e, &D_1A4BE0.pos, &o->position);
        func_003C5060(o, &e, &e, 0);
        vec_sub_ab(&e, &e, &c->position);
        cc[0] = -e.y * c->unk_6C;
        cc[1] = e.x * c->ground_offset;
        cc[2] = -c->shadow_depth;
        if (c->pose_key == 0) {
            for (m = 0; m < 3; m++) c->tilt_rate[m] += cc[m] * c->unk_78[m];
            c->pose_key = 10;
        }
    } else {
        func_0038CAD0(&c->pose_key);
    }
    pe = &e.x;
    for (n = 0; n < 3; n++) {
        c->tilt_rate[n] += c->tilt_stiffness[n] * (cc[n] - c->tilt[n]);
        c->tilt_rate[n] -= c->unk_54[n] * c->tilt_rate[n];
        c->tilt[n] += c->tilt_rate[n];
        c->bob_angle[n] = func_0038DAB8_003C6990(c->bob_angle[n], c->bob_rate[n]);
        pe[n] = c->bob_size[n] * func_0038D0B0(c->bob_angle[n]);
    }
    *(vu0_q *)&f = 0;
    f.x = c->tilt[0] + e.x;
    f.y = c->tilt[1] + e.y;
    g = f;
    if (c->max_tilt_x < g.x) g.x = c->max_tilt_x;
    else if (g.x < -c->max_tilt_x) g.x = -c->max_tilt_x;
    if (g.y > c->max_tilt_y) g.y = c->max_tilt_y;
    else if (g.y < -c->max_tilt_y) g.y = -c->max_tilt_y;
    func_0038D308(h, &g);
    func_0038D308(o->matrix, c->unk_20);
    func_0038D5F0(o->matrix, o->matrix, h);
    f = c->position;
    f.z = f.z + e.z;
    func_0038D000(&i, &f, o->matrix);
    {
        vu0_q t1, t2, t3, t4, w, t5, t6, t7, t8;
        __asm__("lqc2 %0, %1" : "=j"(t1) : "m"(i));
        __asm__("lqc2 %0, %1" : "=j"(t2) : "m"(o->position));
        __asm__("vadd.xyz %0, %1, %2" : "=j"(t3) : "j"(t1), "j"(t2));
        __asm__("sqc2 %1, %0" : "=m"(i) : "j"(t3));
        __asm__("lqc2 %0, %1" : "=j"(w) : "m"(o->position));
        __asm__("lqc2 %0, %1" : "=j"(t4) : "m"(c->bsphere));
        __asm__("lqc2 %0, %1" : "=j"(t5) : "m"(i));
        __asm__("vsub.xyz %0, %1, %2" : "=j"(t6) : "j"(t4), "j"(t5));
        __asm__("sqc2 %1, %0" : "=m"(k) : "j"(t6));
        __asm__("lqc2 %0, %1" : "=j"(t7) : "m"(k));
        __asm__("vadd.xyz %0, %1, %2" : "=j"(t8) : "j"(w), "j"(t7));
        __asm__("sqc2 %1, %0" : "=m"(o->position) : "j"(t8));
        o->position.w = k.w;
    }
    {
        f32 v = -c->tilt[2];
        if (c->max_tilt_z < v) v = c->max_tilt_z;
        else if (v < -c->max_tilt_z) v = -c->max_tilt_z;
        func_003C52F8(o, &o->position, &o->position, v);
    }
    r = func_003C4D58(o);
    if (r != 0) {
        vec_sub_ba(&l, &o->position, &a);
        func_003C4DA8(r, &l, &b, &o->rotation);
    }
}
