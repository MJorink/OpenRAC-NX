/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Deadlocked's leaning flyer, in C: the decompilation's is C++ with the turns in inline VU0 assembly
 * (src/overlays/shared/L02_004CA368.c). In tables/ps2_float.tsv. */
#include "common.h"
#include "vu0.h"

typedef struct {
    f32 x, y, z, w;
} __attribute__((aligned(16))) FlyerQuad;

typedef struct {
    u8 pad000[0x250];
    FlyerQuad way;
} FlyerBody;

typedef struct {
    FlyerQuad turn;
    u8 pad10[0x10];
    FlyerQuad offset; /* in 1/1024 */
    u8 pad30[0x10];
} FlyerJoint;

typedef struct {
    u8 pad000[0x170];
    FlyerBody *body;
    u8 pad174[0x1DC - 0x174];
    f32 up, right, left; /* how far each three of the joints are bent */
    u8 pad1E8[0x1F0 - 0x1E8];
    f32 steer;
    f32 climb;
    u8 pad1F8[0x3F0 - 0x1F8];
    FlyerJoint joints[9];
} FlyerVars;

typedef struct {
    u8 pad00[0x20];
    u8 state;
    u8 pad21[0xAC - 0x21];
    FlyerVars *vars;
    u8 padB0[0x10];
    FlyerQuad forward;
} FlyerMoby;

extern void func_L02_004CA2B0(f32 *value, f32 target); /* moves a value towards a target */

/* A turn about the y (1) or z (2) axis by twice an angle; returns its sine. */
static f32 turn_about(FlyerQuad *out, s32 axis, f32 half_angle) {
    f32 half[2]; /* the sine and the cosine */
    s32 vf15;

    vu0_sin_cos(half_angle, half, vf15);
    out->x = 0.0f;
    out->y = axis == 1 ? 0.0f + half[0] : 0.0f;
    out->z = axis == 2 ? 0.0f + half[0] : 0.0f;
    out->w = 0.0f - half[1];
    return half[0];
}

/* Bends three joints about an axis. The disc's code does not load the second joint's angle, the same as the first's,
 * again after the first turn has replaced it: the second turn is by the first one's sine. */
static void bend(FlyerJoint *joint, s32 axis, f32 angle, f32 last_angle) {
    f32 sine = turn_about(&joint[0].turn, axis, angle * 0.5f);

    turn_about(&joint[1].turn, axis, sine);
    turn_about(&joint[2].turn, axis, last_angle * 0.5f);
}

/* A turn about all three axes. */
static void turn_about_all(FlyerQuad *out, f32 about_x, f32 about_y, f32 about_z) {
    f32 x[2], y[2], z[2];
    s32 vf15;

    vu0_sin_cos(about_x * 0.5f, x, vf15);
    vu0_sin_cos(about_y * 0.5f, y, vf15);
    vu0_sin_cos(about_z * 0.5f, z, vf15);
    out->x = y[1] * (x[0] * z[1]) - y[0] * (x[1] * z[0]);
    out->y = y[1] * (x[0] * z[0]) + y[0] * (x[1] * z[1]);
    out->z = y[1] * (x[1] * z[0]) - y[0] * (x[0] * z[1]);
    out->w = -(y[1] * (x[1] * z[1]) + y[0] * (x[0] * z[0]));
}

/* How far a bend has come: fast at first. */
static f32 ease_out(f32 t) {
    f32 left = 1.0f - t;

    return 1.0f - left * left;
}

/* Sets the pose of a flyer's nine joints from the way it leans: how far its body tilts and which way it steers each
 * move one of three amounts, and every amount bends three joints and shifts two of them. */
void func_L02_004CA368(FlyerMoby *moby) {
    FlyerVars *vars = moby->vars;
    FlyerJoint *joint = vars->joints;
    f32 up = 0.0f, left = 0.0f, right = 0.0f;
    f32 t, out;

    if (moby->state == 5) {
        up = 1.0f;
    } else if (moby->state == 4) {
        FlyerQuad *way = &vars->body->way;
        f32 lean = way->x * moby->forward.x + way->y * moby->forward.y + way->z * moby->forward.z;
        f32 side = __builtin_fabsf(lean) / 0.40000004f;

        side = side < 1.0f ? side : 1.0f;
        if (lean > 0.0f && vars->climb >= 0.0f) {
            up = side * 1.5f * vars->climb;
        }
        if (vars->steer < 0.0f) {
            left = side * vars->steer * -0.6f;
        } else if (vars->steer > 0.0f) {
            right = side * vars->steer * 0.6f;
        }
    }

    func_L02_004CA2B0(&vars->up, up);
    t = vars->up;
    out = ease_out(t);
    bend(&joint[0], 1, t * 0.2617994f, t * 0.5235988f);
    joint[1].offset.x = 0.0f;
    joint[1].offset.z = out * 1024.0f;
    joint[2].offset.x = t * t * 0.5f * 1024.0f;
    joint[2].offset.z = out * 0.8f * 1024.0f;

    func_L02_004CA2B0(&vars->right, up + right);
    t = vars->right;
    out = ease_out(t);
    bend(&joint[3], 2, t * -0.2617994f, t * -0.5235988f);
    joint[4].offset.x = 0.0f;
    joint[4].offset.y = out * 1024.0f;
    joint[5].offset.x = 0.0f;
    joint[5].offset.y = out * 1024.0f;

    func_L02_004CA2B0(&vars->left, up + left);
    t = vars->left;
    out = ease_out(t);
    turn_about_all(&joint[6].turn, t * -0.5235988f, 0.0f, t * -0.2617994f);
    turn_about_all(&joint[7].turn, t * 0.0f, 0.0f, t * -0.2617994f);
    turn_about_all(&joint[8].turn, t * 0.0f, 0.0f, t * -0.5235988f);
    joint[7].offset.x = 0.0f;
    joint[7].offset.y = out * -1024.0f;
    joint[7].offset.z = out * -0.15f * 1024.0f;
    joint[8].offset.x = 0.0f;
    joint[8].offset.y = out * -1024.0f;
    joint[8].offset.z = out * -0.15f * 1024.0f;
}
