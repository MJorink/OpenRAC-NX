/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Going Commando: a solid object is not water to the camera.
 *
 * Each tick cam_update_grounded (func_00271E88) runs a line of 1.5 units down through the eye. A
 * hit with ground type 0, water, sets the camera's under-water flag when the eye is below it, and
 * the flag colours the picture blue and dulls the sound. When the line hits nothing the flag keeps
 * its value, so that it lasts in deep water.
 *
 * Three solid mobys of the disc have triangles with ground type 0 (surface byte 0x60): classes
 * 2881 and 2882 by the first level's glass room, and 3614 of the Hrugis Cloud. An eye that goes
 * through one counts as under water, and stays so for as long as nothing is under it. The PS2 does
 * the same. The game itself tells water mobys by their class type, 18.
 *
 * With fix_camera_water on, a water hit on a moby that is not of that type has no ground type for
 * this probe, which then looks further down as it does under any other floor. Off keeps the
 * console's behaviour.
 */
#include "camera_water.h"

#include <stdint.h>

#include "game_protos.h"
#include "openrac/game_host.h"
#include "rac2.h"

/* CollLine's result (g_collision_hit): the moby it hit, 0 for the level, and the surface. */
#define COLL_RESULT OPENRAC_DATA(RAC2_ADDR(0x001BAF80u))
#define COLL_HIT_MOBY 0x18u
#define COLL_HIT_SURFACE 0x1Cu
/* A moby's class, and the class's type. */
#define MOBY_CLASS 0x24u
#define CLASS_TYPE 0x46u

/* The fix's setting, looked up on first use. */
static const unsigned char* water_fix;
/* Whether the camera's probe is running with the fix on. */
static int probing;

void rac2_camera_water_hit(void) {
    /* Only the camera's own lines are corrected. */
    if (!probing) {
        return;
    }

    const gaddr hit = COLL_RESULT;
    const gaddr moby = GREF(gaddr, hit + COLL_HIT_MOBY);
    const gaddr class_data = moby != 0 ? GREF(gaddr, moby + MOBY_CLASS) : 0;

    /* The level's own surfaces say what they are. */
    if (class_data == 0) {
        return;
    }

    GREF(int32_t, hit + COLL_HIT_SURFACE) = rac2_camera_probe_surface(
        GREF(int32_t, hit + COLL_HIT_SURFACE), GREF(int16_t, class_data + CLASS_TYPE)
    );
}

/* cam_update_grounded: whether the eye is under water, once a tick. */
void func_00271E88(void) {
    /* The setting is looked up once and read each tick. */
    if (!water_fix) {
        water_fix = openrac_game_fix("fix_camera_water");
    }

    probing = *water_fix;
    func_00271E88__game();
    probing = 0;
}
