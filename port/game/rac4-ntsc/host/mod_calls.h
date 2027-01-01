/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked: the calls mod_calls.c gives the mods' table (play.c; game_host.h's openrac_game_play
 * says what each does). */
#ifndef OPENRAC_RAC4_MOD_CALLS_H
#define OPENRAC_RAC4_MOD_CALLS_H

#include <stdint.h>

#include "openrac/game_host.h"
#include "openrac/guest.h"

/* play.c's: nonzero in a level, the first player's hero and his moby (0 for none), a moby's slot
 * (-1 for none), and the level programs loaded since the start. */
int rac4_in_level(void);
gaddr rac4_hero(void);
gaddr rac4_hero_moby(void);
int32_t rac4_slot_of(gaddr moby);
uint32_t rac4_program_loads(void);

void rac4_mod_moby_hide(gaddr moby, int hidden);
int32_t rac4_mod_moby_class_at(gaddr moby);
int32_t rac4_mod_moby_spawn(int32_t oclass);
int rac4_mod_moby_sound_play(gaddr moby, int sound, int loop);
void rac4_mod_moby_sound_stop(gaddr moby, int voice);
void rac4_mod_post_hit(
    gaddr victim,
    gaddr attacker,
    uint32_t mask,
    float damage,
    const float position[3],
    const float velocity[3]
);
int rac4_mod_hero_held(openrac_game_held* out);
int rac4_mod_hero_sound_play(int sound, int loop);
void rac4_mod_hero_sound_stop(int voice);
int rac4_mod_hero_hurt(int damage);
int rac4_mod_hero_place(const float position[3], float yaw, uint32_t flags);
/* Each frame (play.c): the place asked for, once the player is in control on foot. */
void rac4_mod_hero_place_tick(void);
int rac4_mod_camera_position(float out[3]);
int rac4_mod_camera_view(float eye[3], float rows[9]);
int rac4_mod_camera_shake(int channel, float amplitude, int frames);
gaddr rac4_mod_weapon_record(int32_t item);

#endif /* OPENRAC_RAC4_MOD_CALLS_H */
