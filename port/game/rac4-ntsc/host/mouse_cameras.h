/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's cameras turned by the mouse itself, and what its keyboard and mouse reads
 * (game/rac4/keyboard_mouse), as Up Your Arsenal's (rac3-pal/host/mouse_cameras.h). The follow
 * camera: each tick, right after it reads the sticks (camera_latch.c) and before it turns by them.
 * The free-look camera (first person and lock-strafe) and a vehicle's gun: each tick, right before
 * they turn by the stick (aim_mouse.c). Null hooks: nothing happens. Only this console's first
 * player has them. */
#ifndef OPENRAC_RAC4_MOUSE_CAMERAS_H
#define OPENRAC_RAC4_MOUSE_CAMERAS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* camera: the follow camera (its data at +0x70); turn, tilt: the addresses of the floats it turns
 * and tilts by; up: the axis it turns about (the player's camera entry). */
typedef void (*openrac_rac4_follow_mouse_fn)(
    uint32_t camera, uint32_t turn, uint32_t tilt, const float up[3]
);
/* state: the free-look camera's (kbm::free_look_mouse). */
typedef void (*openrac_rac4_free_look_fn)(uint32_t state);
/* The gun of the seat the player is in: writes how far the mouse turned it this tick, radians to
 * the left and down. Returns 0 for no motion. */
typedef int (*openrac_rac4_gun_mouse_fn)(float* left, float* down);

/* Sets the hooks, or clears one with null. */
void openrac_rac4_set_follow_mouse(openrac_rac4_follow_mouse_fn fn);
void openrac_rac4_set_free_look(openrac_rac4_free_look_fn fn);
void openrac_rac4_set_gun_mouse(openrac_rac4_gun_mouse_fn fn);

/* Whether the gun hook ran in one of the last ticks: the seat has a gun the mouse turns, and its
 * motion is not the right stick's. */
int openrac_rac4_gun_turned(void);

/* The items of the first player's quick select, eight words, 0 for an empty slot; and the item in
 * his hand (0 for none). Returns 0 when no level runs. */
int openrac_rac4_quick_select(int32_t items[8], int32_t* held);

/* Puts `item` in his hand as a pick from the quick select does. Returns 0 when it is not taken. */
int openrac_rac4_equip(int32_t item);

#ifdef __cplusplus
}
#endif

#endif
