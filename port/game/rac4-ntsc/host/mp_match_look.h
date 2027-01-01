/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The screens of an online match in Deadlocked's own design: GAME SCORE with the port's columns and
 * pages, the lists and the keyboard of its online menus, and the HUD's steel brackets. */
#ifndef OPENRAC_RAC4_MP_MATCH_LOOK_H
#define OPENRAC_RAC4_MP_MATCH_LOOK_H

#include <stdint.h>

#include "../../common/lib/mp_match_draw.h"
#include "../../common/lib/mp_match_hud.h"

extern const mp_match_look rac4_match_look;

/* Ranks the occupied slots in place, leading team first. The totals cover the whole match,
 * and each view opens on its own player's page of ten. */
void rac4_match_board(MpBoard* board, int local, int mode, mpui_score* players, int count);

/* The disc's pictures: the strips of its score screen, and the HUD's symbols by their own numbers. */
enum {
    MATCH_ART_HEAD = 35,
    MATCH_ART_TIME = 38,
    MATCH_ICON_HEADSET = 0x756F
};

/* Draws the part `cell` of picture `number` over `rect` (left, top, right, bottom in the picture's
 * pixels). Returns 0 when the program does not have it. */
int rac4_match_picture(int number, const float rect[4], const float cell[4], uint32_t rgba);

/* Prepares `v` to draw over the view being drawn, outside a match too (mp_hud.c). Returns 0 for a view
 * too small. The room beside the picture is open until openrac_ui_room(0). */
int rac4_hud_page(MpView* v);

/* One of the HUD's two brackets over `left` to `right` of a view: its bar at `y`, its ends down from
 * the upper one (`toward` 1) and up from the lower (-1). */
void rac4_match_bracket(const MpView* v, float left, float right, float y, float toward);

#endif
