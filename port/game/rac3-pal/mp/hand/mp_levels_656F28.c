/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* A helper of func_L39_00656F28 (its own file's) with the 60 Hz numbers of tables/pal60.tsv. The function's other
 * numbers are in its literals (pal60_c.tsv), which has no row for a helper. */
#include "common.h"

/* A multiplayer hero in the states 0x19 and 0x1A, a step to one side or the other: it ends in state 0x18 when there is
 * no more way to go and bit 1 of 0x618 is set. A press of button 0x40 no more than 9 frames old (7 at 50 Hz) ends it
 * before: in state 6, and 40 frames (33) of 0x308, for a stick held the other way, or else in state 0x1B. */
static __inline__ void St19_00656F28(struct MpHero* s) {
    vu0_v4 ahead;
    f32 side = DecEq_00656F28(&s->state, 0x1A) ? -1.5707964f : 1.5707964f;

    *(vu0_q*)&ahead = *(vu0_q*)&s->position;
    ahead.x += func_0038D098(func_0038DAB8(s->rotation.z, side)) * 0.3f;
    ahead.y += func_0038D0B0(func_0038DAB8(s->rotation.z, side)) * 0.3f;
    func_L39_00632D78(s, 0, 1.0f);
    if ((s->stick_mag < 0.5f
         || func_0038DBA0(s->move_yaw, func_0038DAB8(s->rotation.z, side)) > 0.7853982f
         || func_L39_006233A8(s, &ahead, &s->rotation, 0) == 0)
        && (s->anim_flags & 2)) {
        SetState_00656F28(s, 0x18);
        return;
    }
    if (s->stick_mag > 0.5f
        && func_L01_004606E8(func_L39_005C42E8(0x40, s->player_index), 9, 0, s->pad) != 0
        && func_0038DBA0(s->move_yaw, s->rotation.z) > 2.3561945f) {
        SetState_00656F28(s, 6);
        s->no_firing = 1;
        s->timer_308 = 40;
        return;
    }
    if (func_L01_004606E8(func_L39_005C42E8(0x40, s->player_index), 9, 0, s->pad) != 0) {
        SetState_00656F28(s, 0x1B);
    }
}
