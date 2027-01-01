/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* The multiplayer camera's turn, by hand: the matching C names globals after the story's $gp, and this level
 * has another: each is 0x6B710 further. The same C with the right
 * addresses and the numbers of the 60 Hz patch (tables/pal60.tsv). */
#include "common.h"
#include "vu0.h"

/* The camera uses the four bytes at 0x134 as a float. */
typedef struct {
    /* 0x000 */ u8 pad[0x134];
    /* 0x134 */ f32 value;
} CameraFloat_00595C18;

extern f32 D_L39_00242870;
extern f32 D_L39_00242874;
extern f32 D_L39_00242878;

void func_L39_00595C18(struct CameraBoomCollideCam *o, struct FpsCamRecord *pad, vu0_v4 *pos, vu0_v4 *tgt, vu0_v4 *up, s32 idx, f32 dt) {
    f32 scale;
    f32 sx, sy;
    f32 yawIn;
    f32 yaw, pitch;
    f32 yawRate, pitchRate;
    s32 i;
    s32 mode;
    struct Moby *targ;
    f32 tmp;
    vu0_v4 a;
    vu0_v4 b;

    func_003C4138(&((CameraFloat_00595C18 *)o)->value, dt * D_L39_00242878, 0.0333333351f);
    if (idx == -1) {
        i = (func_0038CEA8(&o->boom) != 0.0f) ? 1 : 2;
    } else {
        i = idx;
    }
    scale = (&D_L39_0024DE80[o->mp_game_camera_index])->fov / 1.11002934f;
    scale *= func_003C4088(0.25f, 1.25f, (f32)D_001A5990[i][o->player] * 0.015625f);
    func_L39_00596A08(o);
    func_0038CB00(&o->timer);
    if (o->unk_E8 != 0 && !(o->flags & 2)) {
        func_0038D000(&o->unk_F0, &o->unk_F0, o->unk_EC);
        o->angle = func_0038D160(o->unk_F0.x, o->unk_F0.y);
        o->angle2 = -func_0038D160(func_0038CED8(&o->unk_F0), o->unk_F0.z);
    }
    sx = -pad->unk_100;
    sy = pad->stick_y_104;
    if (o->flags & 1) {
        if (fabs_asm(sy) < fabs_asm(pad->stick_y_10C)) {
            sy = pad->stick_y_10C;
        }
        if (fabs_asm(sx) < fabs_asm(pad->unk_108)) {
            sx = -pad->unk_108;
        }
        if (sy * sy + sx * sx < 0.25f) {
            s32 buttons = pad->buttons;
            s32 down = (buttons >> 14) & 1;
            s32 up = (buttons >> 12) & 1;
            s32 left = (buttons >> 15) & 1;
            s32 right = (buttons >> 13) & 1;
            up = down - up;
            right = left - right;
            sy = up;
            sx = right;
        }
    }
    if (D_001A58D0[i][o->player] != 0) {
        sy = -sy;
    }
    if (!(o->flags & 8) && D_001A5930[i][o->player] != 0) {
        sx = -sx;
    }
    sx = sx * fabs_asm(sx);
    sy = sy * fabs_asm(sy);
    yawIn = sx;
    if (o->timer != 0 && fabs_asm(sx) < fabs_asm(o->stick_x)) {
        if (func_L01_00413AE0(o, o->unk_44) != 0) {
            sx = o->stick_x;
        } else {
            o->timer = 0;
        }
    }
    switch (o->turn_state) {
    case 1:
        if (fabs_asm(sx) <= 0.99000001f) {
            o->turn_state = 0;
        }
        break;
    case 0:
        if (0.99000001f < fabs_asm(sx)) {
            if (o->target == 0 || o->counter >= 9) {
                o->turn_state = 1;
            } else {
                o->counter += 1;
            }
        } else {
            o->counter = 0;
        }
        break;
    }
    if (0.850000024f <= fabs_asm(yawIn)) {
        if (func_L01_00413AE0(o, sx)) {
            o->stick_x = sx;
            o->timer = 7;
        }
    } else if (o->timer != 0) {
        if (func_L01_00413AE0(o, o->unk_44) == 0) {
            o->timer = 0;
        }
    }
    mode = o->turn_state;
    switch (mode) {
    case 1: {
        f32 sign = -1.0f;
        if (0.0f < sx) {
            sign = 1.0f;
        }
        yaw = o->unk_48 * sign;
        targ = o->target;
        yawRate = o->yaw_accel;
        if (targ != 0) {
            yawRate *= 0.333000004f;
        }
        break;
    }
    case 0:
    default: {
        f32 absX = fabs_asm(sx);
        yaw = o->unk_4C * sx;
        targ = o->target;
        yawRate = o->unk_54 * absX;
        if (fabs_asm(yawIn) < absX) {
            yawRate += yawRate;
        }
        break;
    }
    }
    yawRate *= scale;
    pitch = o->unk_68 * sy;
    pitchRate = o->unk_6C * fabs_asm(sy);
    pitch *= scale;
    yaw *= scale;
    pitchRate *= scale;
    if (o->target_weight != 0.0f) {
        f32 lim;
        f32 damp = mode == 0 ? o->unk_5C : o->unk_58;
        lim = yaw * (1.0f - damp * o->target_weight);
        lim = fabs_asm(lim);
        if (lim < yaw) {
            yaw = lim;
        } else {
            lim = -lim;
            if (yaw < lim) {
                yaw = lim;
            }
        }
        lim = pitch * (1.0f - o->unk_70 * o->target_weight);
        lim = fabs_asm(lim);
        if (lim < pitch) {
            pitch = lim;
        } else {
            lim = -lim;
            if (pitch < lim) {
                pitch = lim;
            }
        }
    }
    if (fabs_asm(yawIn) < 0.850000024f && o->timer != 0) {
        f32 ang;
        if (targ == 0) {
            goto apply;
        }
        ang = func_0038DB00(func_0038D160(targ->position.x - pos->x, targ->position.y - pos->y), o->angle);
        tmp = o->unk_44;
        func_003C4138(&tmp, yaw, yawRate);
        if (yaw < tmp) {
            tmp = yaw;
        } else if (tmp < -yaw) {
            tmp = -yaw;
        }
        if (fabs_asm(ang) < fabs_asm(tmp)) {
            o->timer = 0;
            yaw = ang;
        }
    }
    if (o->target != 0 && o->turn_state != 1 && !(o->flags & 0x20)
        && !(pad->unk_100 == 0.0f && pad->stick_y_104 == 0.0f && pad->unk_108 == 0.0f && pad->stick_y_10C == 0.0f)) {
        f32 half = 0.5f;
        f32 dist;
        f32 d;
        f32 k;
        vec_sub_ab(&a, tgt, &o->target_motion);
        if (0.0666666701f < func_0038CEA8(&a)) {
            func_0038CF68(&a, &a, 0.0666666701f);
        }
        dist = func_0038CF00(pos, (u8 *)o->target + 0x10);
        d = -(func_0038CE68(&a, &o->unk_10) / dist) * o->unk_74 * o->target_weight * half;
        if (0.0130899707f < d) {
            d = 0.0130899707f;
        } else if (d < -0.0130899707f) {
            d = -0.0130899707f;
        }
        yawRate += fabs_asm(d);
        k = o->pitch_factor;
        yaw += d;
        if (dist < D_L39_00242870) {
            f32 t = (dist - D_L39_00242874) / (D_L39_00242870 - D_L39_00242874);
            if (t < 0.0f) {
                t = 0.0f;
            }
            k *= t;
        }
        {
            f32 e = func_0038CE68(&a, &o->unk_20) / dist * k * o->target_weight * half;
            pitchRate += fabs_asm(e);
            pitch += e;
        }
    }
apply:
    if (fabs_asm(pitch) < fabs_asm(o->pitch_speed)) {
        o->pitch_speed = pitch;
    } else {
        func_003C4138(&o->pitch_speed, pitch, pitchRate);
    }
    if (fabs_asm(yaw) < fabs_asm(o->unk_44)) {
        o->unk_44 = yaw;
    } else {
        func_003C4138(&o->unk_44, yaw, yawRate);
    }
    o->angle2 = func_0038DAB8(o->angle2, o->pitch_speed);
    o->angle = func_0038DAB8(o->angle, o->unk_44);
    if (o->angle2 > o->angle3) {
        o->angle2 = o->angle3;
    } else if (o->angle2 < o->angle22) {
        o->angle2 = o->angle22;
    }
    func_00382760(&o->unk_F0, 1.0f, o->angle, -o->angle2);
    if (o->unk_E8 != 0 && !(o->flags & 2)) {
        func_0038D000(&o->unk_F0, &o->unk_F0, o->unk_E8);
        o->cam_state = o->unk_F0;
        func_0038CE90(&o->unk_10, o, (u8 *)o->unk_E8 + 0x20);
        func_0038CF68(&o->unk_10, &o->unk_10, 1.0f);
        func_0038CE90(&o->unk_20, &o->unk_10, o);
        func_0038CF68(&o->unk_20, &o->unk_20, 1.0f);
    } else {
        *(vu0_q *)&b = 0;
        b.y = *(f32 *)((u8 *)o + 0x60);
        b.z = *(f32 *)((u8 *)o + 0x40);
        a = b;
        func_0038D308(o, &a);
    }
    a = *pos;
    b = *up;
    func_L39_00596630(o, &a, &b);
}
