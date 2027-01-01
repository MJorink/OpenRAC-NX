/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The mouse over Size Matters' menus: the row of a list (menu_mouse.c) or the picture of a page
 * (menu_grids.c) under the pointer is the selected one, and a click beside them is not the
 * game's. */
#ifndef OPENRAC_RAC5_MENU_MOUSE_H
#define OPENRAC_RAC5_MENU_MOUSE_H

#ifdef __cplusplus
extern "C" {
#endif

/* The picture in the pixels of the game's 2D, across and down, and where 2D begins in it (the
 * matrix that LEVEL_01 0x0A8E80 loads: 1808, 1912 on the chip, whose picture begins at 1792,
 * 1840). */
#define RAC5_MENU_WIDTH 512
#define RAC5_MENU_HEIGHT 416
#define RAC5_MENU_LEFT 16
#define RAC5_MENU_TOP 72

/* What is under the pointer. */
enum {
    RAC5_MENU_NO_LIST, /* neither a list nor a page of pictures is up */
    RAC5_MENU_BESIDE,  /* one is, and nothing that can be selected is there */
    RAC5_MENU_ROW      /* the selected row or picture */
};

/* The pointer, in the game's 2D pixels, once for each read of the pad. `moved`: since the last
 * call; a pointer at rest leaves the selection to the directions. `clicked`: its button went
 * down. `inside` 0: it is not over the game, or it is not the player's now. */
void rac5_menu_pointer(int inside, int moved, int clicked, float x, float y);

/* What is under the pointer: RAC5_MENU_*. */
int rac5_menu_under_pointer(void);

/* The pointer on the page of pictures that is up, for rac5_menu_pointer: what is under it. */
int rac5_menu_grid(int moved, int clicked, float x, float y);

/* The same for the page on which the code of another player's room is entered (room_menu.c). */
int rac5_menu_room(int moved, int clicked, float x, float y);

#ifdef __cplusplus
}
#endif

#endif
