/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/* Deadlocked's menus for the mouse and the keyboard (menu_font.c, key_caps.c): its fonts for the
 * record of printed texts, the row a menu has selected, and the keys shown for the pad's buttons. */
#pragma once

#include "../../common/lib/menu_texts.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The button icons' glyph codes: Cross, Circle, Triangle, Square, L1, R1, L2, R2, the sticks and the
 * d-pad's left, right, down and up. */
#define RAC4_FIRST_ICON 0x10
#define RAC4_LAST_ICON 0x1D
#define RAC4_ICONS (RAC4_LAST_ICON - RAC4_FIRST_ICON + 1)

/* How this game's font reads a text. */
extern const openrac_menu_font rac4_menu_font;

/* The size, in pixels, of the screen the recorded places are on. */
void openrac_rac4_menu_screen(float* width, float* height);

/* The selected row of the first player's menu, left, top, right and bottom in those pixels: where it
 * is going while it moves. 0 when no menu shows one. */
int openrac_rac4_menu_bar(float bar[4]);

/* A slider the menus filled last: its track in those pixels, and how full it is, 0 to 1. */
typedef struct openrac_rac4_menu_slider {
    float x0, y0, x1, y1;
    float value;
} openrac_rac4_menu_slider;

#define OPENRAC_RAC4_SLIDERS_MAX 8

/* The sliders filled so far, the newest last; those of pages gone are among them. Returns how many.
 * One is on the screen when a box of its place was drawn. */
int openrac_rac4_menu_sliders(openrac_rac4_menu_slider out[OPENRAC_RAC4_SLIDERS_MAX]);

/* The keys drawn in place of the button icons in texts, by glyph code from RAC4_FIRST_ICON: one or
 * two lines of capitals ("W", "NUM\n4"); an empty one, or null `labels`, leaves the game's icon. */
void openrac_rac4_key_icons(const char* const labels[RAC4_ICONS]);

/* Draws the key over `rect` when `cell` is a whole button on the current font's `texture`.
 * A printed key lines up with the font's capitals. Both rectangles are left, top, right, bottom.
 * Returns 0 to keep the game's picture. */
int rac4_key_cap(
    uint64_t texture, const float cell[4], const float rect[4], uint32_t alpha, int printed
);

#ifdef __cplusplus
}
#endif
