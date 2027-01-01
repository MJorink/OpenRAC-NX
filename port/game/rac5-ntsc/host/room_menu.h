/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The pages for a match with another computer (room_page.h) in the front end: how they look
 * (room_draw.c), and the pad, the keyboard and the pointer on them (room_menu.c). They are drawn
 * and stepped with the front end's own functions, and with parts of the menus' picture bank that
 * the PSP game's online play had. */
#ifndef OPENRAC_RAC5_ROOM_MENU_H
#define OPENRAC_RAC5_ROOM_MENU_H

#include <rac5_version.h>

#include "openrac/guest.h"
#include "room_page.h"

/* An address of the front end's module, whose place is always the same: the USA release's `offset`, a
 * number. */
#define RAC5_FRONT_END(offset) (RAC5_BASE_00 + RAC5_AT(00, offset))

/* The glow of the selected row (seen in game code: FRONTEND 0x019860). */
#define RAC5_FRONT_GLOW RAC5_FRONT_END(0x305B8u)

/* Bytes of game memory for the choice's list. */
#define RAC5_ROOM_LIST_BYTES 0x380u

/* Makes the choice's list at `at`, as the front end's own lists are, with row `row` selected. */
void rac5_room_make_list(gaddr at, int row);

/* The list's selected row. */
#define RAC5_ROOM_LIST_SELECTED 0x08u

/* Draws a page. */
void rac5_room_draw(const struct rac5_room_page* page);

/* Draws over "Configure Game" whose half is whose. */
void rac5_room_draw_names(void);

/* The disc's text `number`, in the game's language. */
gaddr rac5_room_disc_text(int number);

/* The game's language, by the place of its texts on the disc. */
int rac5_room_language(void);

/* What is on the code's page at the pixel `x`, `y` of the game's 2D. */
enum {
    RAC5_ROOM_AT_NOTHING = -1,
    RAC5_ROOM_AT_JOIN = -2 /* the button's text; from 0 on, a place of the code */
};

int rac5_room_code_at(float x, float y);

#endif
