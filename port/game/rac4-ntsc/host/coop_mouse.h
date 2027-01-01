/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The mouse in a campaign online. A local game's mouse turns the cameras as its motion comes; here every
 * computer turns every player's camera, so the motion travels with his pad as angles, and all turn by them
 * in the same tick with the same arithmetic. So does the weapon a number key asks for. */
#ifndef OPENRAC_RAC4_COOP_MOUSE_H
#define OPENRAC_RAC4_COOP_MOUSE_H

#include <stdint.h>

#include "coop_step.h"
#include "openrac/guest.h"

#ifdef __cplusplus
extern "C" {
#endif

/* --- This player's, from the keyboard and mouse (keyboard_mouse.cpp) --- */

/* Whether a camera or a gun of his takes the mouse now; without one it is the right stick. */
int rac4_coop_mouse_turns(void);
/* The mouse looks: turned `left` and `down`, in radians, since the last call. `levels`: the tilt goes back
 * to level when the mouse rests. */
void rac4_coop_mouse_look(float left, float down, int levels);
/* The item he asks for. */
void rac4_coop_mouse_item(int32_t item);

/* --- For the ticks (coop.c) --- */

/* A campaign begins: nothing is held. */
void rac4_coop_mouse_reset(void);
/* What came since the last tick goes into this player's `pad`. */
void rac4_coop_mouse_pad(struct coop_pad* pad);
/* The tick's pads of all, before the game reads them. */
void rac4_coop_mouse_tick(uint32_t tick, int own, const struct coop_pad pads[COOP_SEATS]);

/* --- In the game's cameras, each before the game's own turn by the stick --- */

/* The follow camera of `player`, as mouse_cameras.h's hook has it: its data at `data`, the value it tilts by
 * at `tilt`, and the axis it turns about. */
void rac4_coop_mouse_follow(unsigned player, gaddr data, gaddr tilt, const float up[3]);
/* The free-look camera of `player`. */
void rac4_coop_mouse_free_look(unsigned player, gaddr camera);
/* A vehicle's gun in `player`'s seat. */
void rac4_coop_mouse_gun(unsigned player, gaddr yaw, gaddr pitch);

#ifdef __cplusplus
}
#endif

#endif
