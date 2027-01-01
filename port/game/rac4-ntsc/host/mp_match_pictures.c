/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The disc's pictures on the screens of a match. A map holds the HUD's symbols; the score screen's
 * strips belong to the menus and are not in its memory. */
#include "mp_match_look.h"
#include "openrac/ui.h"
#include "textures.h"

#define FIRST_ICON 0x7530

int func_0045EB60(int icon, int frame);
unsigned long long func_0045EC28(int number);

int rac4_match_picture(int number, const float rect[4], const float cell[4], uint32_t rgba) {
    const uint32_t colours[4] = {rgba, rgba, rgba, rgba};
    openrac_game_ui_image image;

    return number >= FIRST_ICON
           && rac4_texture_image(func_0045EC28(func_0045EB60(number, 0)), &image)
           && openrac_ui_draw_rect(&image, rect, cell, colours, 0);
}
