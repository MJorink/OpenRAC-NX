/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The names over the other players' heads in a room wider than eight (mp_names.c). */
#ifndef OPENRAC_RAC3_MP_NAMES_H
#define OPENRAC_RAC3_MP_NAMES_H

#include "openrac/guest.h"

#define MP_NAMES_MAX 24

/* A name in a view: its middle and half its width in the view's pixels, and what came of it. */
typedef struct {
    float x, y, half, depth;
    int aimed; /* the viewer aims at this player */
    int shown; /* in: drawn the last time. Out: drawn now */
    float up;  /* how far it is raised, two lines and a half at most */
} MpName;

/* Keeps names apart: the one aimed at comes first, then the nearest. A name that would cover one
 * already placed goes up over it, by two and a half lines at most, and is left out if that is not
 * enough. */
void mp_names_place(MpName* names, int count);

/* A map's func_L39_00635270 (`game`), which draws the names in the view of hero `moby`. */
void mp_names_draw(gaddr moby, void (*game)(gaddr));

#endif /* OPENRAC_RAC3_MP_NAMES_H */
