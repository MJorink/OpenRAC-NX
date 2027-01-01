/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/*
 * Tests which hits of Going Commando's camera probe are water (camera_water.h): a solid moby with
 * ground type 0 is not, a water moby is, and every other surface is kept.
 */
#include <stdio.h>
#include <stdlib.h>

#include "../game/rac2/host/camera_water.h"

/* Prints the line of a failed check and ends the test with 1. */
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "%d: %s\n", __LINE__, #c);                                             \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

/* Checks solid mobys, water mobys, shapes and the surfaces that are kept. */
int main(void) {
    /* The first level's classes 2881 and 2882: surface byte 0x60, class type -1. */
    CHECK(rac2_camera_probe_surface(0x1060, -1) == RAC2_SURFACE_NO_GROUND);
    /* Tabora's and Grelbin's water, class 4606: the same byte, class type 18. */
    CHECK(rac2_camera_probe_surface(0x1060, RAC2_MOBY_TYPE_WATER) == 0x1060);
    /* A shape's surface is minus its address; only one that reads as water is changed. */
    CHECK(rac2_camera_probe_surface(-0x10B88E0, 0) == RAC2_SURFACE_NO_GROUND);
    CHECK(rac2_camera_probe_surface(-0x10B88D0, 0) == -0x10B88D0);
    CHECK(rac2_camera_probe_surface(-0x10B88E0, RAC2_MOBY_TYPE_WATER) == -0x10B88E0);
    /* Other ground types, and none, are kept. */
    CHECK(rac2_camera_probe_surface(0x1064, -1) == 0x1064);
    CHECK(rac2_camera_probe_surface(0x107F, -1) == 0x107F);
    /* The replacement reads as no ground type. */
    CHECK((RAC2_SURFACE_NO_GROUND & RAC2_GROUND_BITS) == RAC2_GROUND_BITS);
    puts("RAC2 camera water probe passed");

    return 0;
}
