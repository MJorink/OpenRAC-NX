/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The picture behind the multiplayer menus (menu_backdrop.c). */
#ifndef OPENRAC_RAC4_MENU_BACKDROP_H
#define OPENRAC_RAC4_MENU_BACKDROP_H

#include "openrac/ui.h"

/* The shade over the match behind GAME SCORE, black: while it is played and after its end. As under the
 * campaign's pause menu, which leaves a quarter of the light (measured). */
#define RAC4_SCORE_SHADE 0x60000000u

/* Keeps the three-player panel and its image for the next GAME SCORE. */
void rac4_menu_keep_panel(const openrac_ui_quad* panel);
/* Draws the panel and extends its dark sides across the empty quarter (ui2d.c). */
void rac4_draw_panel(const openrac_ui_quad* panel);

/* The frame about to be drawn is one of the menus: once it is cleared the picture is drawn, before
 * the page. `score`: the page is GAME SCORE. */
void rac4_menu_backdrop_next(int score);
/* Draws the menus' picture over the whole window, now. */
void rac4_menu_backdrop_draw(void);
/* The whole frame was cleared (func_004594C8). */
void rac4_menu_cleared(void);
/* A solid black box was drawn over the whole screen (func_00449BF8). */
void rac4_menu_covered(void);

#endif
