/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The loading screen shared by the host in tools.c and the profile's choice of world. */
#ifndef OPENRAC_RAC4_LOADING_SCENE_H
#define OPENRAC_RAC4_LOADING_SCENE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Returns the pack chosen for the trip, or -1 for none (seen in game code: level_change_begin). */
int rac4_loading_scene(void);

#ifdef __cplusplus
}
#endif

#endif
