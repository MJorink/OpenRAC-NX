/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A multiplayer hero's state, by hand: the matching C names globals after the story's $gp, and this level
 * has another: each is 0x6B710 further. The same C with the right
 * address and the number of the 60 Hz patch (tables/pal60.tsv). */
#include "common.h"

extern s32 D_L39_002429C0;

s32 func_L39_0062CD88(struct MpHero *s) {
    s32 st = s->magnet_mode;

    if (D_L39_002429BC != 0 && D_L39_002429C0 == 0) {
        st = 2;
    }
    if (D_L39_002429C0 != 0 || DecEq_0062CD88(&s->state, 0x3B) ||
        (DecEq_0062CD88(&s->state, 0x70) && s->unk_378 == 0) ||
        DecEq_0062CD88(&s->state, 0x6F) || s->timer_33E != 0 ||
        (s->on_magnet_ground != 0 && ((Dec2_0062CD88(s->owned_items) >> 14) & 1) &&
         DecEq_0062CD88(&s->state, 0) && s->air_frames < 4)) {
        st = 1;
    }
    if (st == 1 && s->unk_378 != 0) {
        st = 0;
    }
    return st;
}
