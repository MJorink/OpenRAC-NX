/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/*
 * Going Commando: which hits of the camera's water probe are water (camera_water.c).
 */
#ifndef OPENRAC_RAC2_CAMERA_WATER_H
#define OPENRAC_RAC2_CAMERA_WATER_H

#include <stdint.h>

/* The class type of a moby that is water (MOBY_TYPE_WATER in rac2-decomp's structs/moby.h). */
#define RAC2_MOBY_TYPE_WATER 18
/* A hit's ground type is its surface's low five bits: 0 is water, 31 none. */
#define RAC2_GROUND_BITS 0x1F
/* The surface of a hit with no ground type, as the game writes it for a moby's volume. */
#define RAC2_SURFACE_NO_GROUND 0x103F

/* The surface the camera's probe should see for a hit on a moby whose class type is `type`: a hit
 * that reads as water on a moby that is not water has no ground type; any other is kept. A shape's
 * surface is minus its address, whose low bits read as a ground type too. */
static inline int32_t rac2_camera_probe_surface(int32_t surface, int16_t type) {
    return type != RAC2_MOBY_TYPE_WATER && (surface & RAC2_GROUND_BITS) == 0
               ? RAC2_SURFACE_NO_GROUND
               : surface;
}

/* Called by CollLine's wrap (coll_line.c) after a line that hit something: while the camera's
 * water probe runs, corrects the hit's surface. Any other line's hit is left alone. */
void rac2_camera_water_hit(void);

#endif
