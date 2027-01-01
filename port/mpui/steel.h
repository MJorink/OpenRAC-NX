/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's own menu design, for the online menus and the screens of a match: the steel frame
 * with its bolts and red traces, the dark panels, the red bands, the selected row and the grey
 * message box. Places and colours are those the game draws (func_0049C988 and the layouts of its
 * multiplayer menus); the corner pieces are the disc's own shapes, read where it keeps them.
 *
 * Nothing here knows a renderer: the caller's pen draws. Every measure below is a pixel of the
 * game's 512 by 416 screen; a pen with other units gives its size of such a pixel. */
#ifndef OPENRAC_MPUI_STEEL_H
#define OPENRAC_MPUI_STEEL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Colours as the game's: 0xAABBGGRR, where 0x80 of alpha covers fully. */
#define OPENRAC_STEEL_TEXT 0x80D6CBBEu /* every text; its shadow lies 2 right and 2 down */
#define OPENRAC_STEEL_SHADOW 0x40000000u
#define OPENRAC_STEEL_SELECTED 0x80A7BEF7u /* the selected row's text, its alpha 0x66 to 0x80 */
#define OPENRAC_STEEL_GREY 0x80808080u     /* a text of what cannot be done, or of waiting */
#define OPENRAC_STEEL_BAND 0x66070B54u     /* the red bands: headings, the footer */
#define OPENRAC_STEEL_RECESS 0x33010101u   /* what darkens the steel under a list */
#define OPENRAC_STEEL_EDGE 0x80D0D0D0u     /* the selected row's edge */
#define OPENRAC_STEEL_TRACE 0x8009098Eu    /* the red traces outside the frame */

/* The disc's shapes round a frame, in the order they are drawn. The first nine hang on its top left
 * corner, the others on its bottom right one. */
#define OPENRAC_STEEL_SHAPES 19
#define OPENRAC_STEEL_FIRST_RIGHT 9

typedef struct openrac_steel_pen {
    void* user;
    /* Draws a quad, its corners in strip order (0-1-2, 1-2-3), a colour each. */
    void (*quad)(void* user, const float x[4], const float y[4], const uint32_t rgba[4]);
    /* Draws the disc's shape `number` with its middle at (x, y); NULL leaves the pieces out. */
    void (*shape)(void* user, int number, float x, float y, uint32_t rgba);
    /* One of the game's pixels in the pen's units. */
    float across, down;
} openrac_steel_pen;

typedef struct openrac_steel_box {
    float left, top, right, bottom;
} openrac_steel_box;

/* What openrac_steel_frame draws besides the plate and its four edges. */
enum {
    OPENRAC_STEEL_BOLTS_LEFT = 1,  /* the piece and the traces at the top left */
    OPENRAC_STEEL_BOLTS_RIGHT = 2, /* and at the bottom right */
    OPENRAC_STEEL_BOLTS = 3,
    /* Black behind the plate and the corner pieces, which the disc has over a black screen: for a
     * frame over a bright picture. */
    OPENRAC_STEEL_BACKED = 4,
};

/* The frame over `box`, the middle of its edges. `open` is 0 to 1: the game opens a menu by letting
 * the edges and the corner pieces fly in while the plate comes up. */
void openrac_steel_frame(
    const openrac_steel_pen* pen, const openrac_steel_box* box, float open, unsigned bolts
);

/* A panel let into the steel: its right and bottom edges in shadow. `rgba` darkens it, 0 for a
 * picture that is drawn there. */
void openrac_steel_recess(
    const openrac_steel_pen* pen, const openrac_steel_box* box, uint32_t rgba, float open
);

/* A red band. With `cut` 1 its two lower corners are cut, as the footer's are; with 2 the upper. */
void openrac_steel_band(
    const openrac_steel_pen* pen, const openrac_steel_box* box, int cut, float open
);

/* The selected row over `box`: red, a white edge round it and a light corner in two of its own. */
void openrac_steel_selected(
    const openrac_steel_pen* pen, const openrac_steel_box* box, float strength
);

/* The multiplayer menus' message box: a light edge, `head` and `foot` high bands, grey between. */
void openrac_steel_message(
    const openrac_steel_pen* pen, const openrac_steel_box* box, float head, float foot, float open
);

#ifdef __cplusplus
}
#endif

#endif /* OPENRAC_MPUI_STEEL_H */
