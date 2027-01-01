/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * The open water of Up Your Arsenal and Deadlocked: a plane at one height that follows the view, with
 * eight waves, a surface and a reflection (water_plane.c). Their draw callback works out a grid for a
 * VU1 program; here the grid and its vertices are worked out in C and drawn as strips.
 */
#ifndef OPENRAC_GAME_WATER_PLANE_H
#define OPENRAC_GAME_WATER_PLANE_H

#include <stdint.h>

#include "openrac/guest.h"
#include "strip_state.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What a game's callback draws with. */
typedef struct openrac_water_plane {
    gaddr view;           /* the view block: the eye at +0x140, the axes at +0x160 */
    gaddr context;        /* the view context: the tangents of half the view at +0xB0 and +0xB4 */
    gaddr vars;           /* the water's own values */
    gaddr waves;          /* the table of eight waves */
    gaddr to_clip;        /* the matrix from round the eye to the clip space; 0: no far plane */
    int mirrored;         /* the view block's second axis is negated */
    int cut_colours;      /* a colour's fraction is dropped, not rounded */
    int frame;            /* the frame count, 60 a second */
    float row_unit;       /* units between the near rows */
    float reach;          /* the waves' amplitudes summed */
    float shade;          /* how much a slope darkens the surface */
    float picture_wider;  /* how many times the picture is wider than the game's */
    int texture_base;     /* the effect texture the water's texture 0 is */
    int white_texture;    /* the one drawn for none; -1: a layer with none is its colours alone */
    uint64_t tests_after; /* the tests left for what is drawn next */
    /* Sets `name` to `word` for the strips after it. */
    void (*set)(int name, uint64_t word);
    /* The texture word of effect texture `n`. */
    uint64_t (*texture)(int n);
    /* Before the first strip: the strip program's set-up, and the water's own fog line. */
    void (*begin)(void);
    /* Draws a strip. */
    void (*strip)(const openrac_strip* strip);
    openrac_strip_image image;
} openrac_water_plane;

/* Draws the water in the view drawn now. 0 when none of it is in view: nothing was set or drawn. */
int openrac_water_plane_draw(const openrac_water_plane* water);

#ifdef __cplusplus
}
#endif

#endif
