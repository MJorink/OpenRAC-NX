/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * In a game for two players at two computers (coop.h) each sees his own view on the whole picture.
 * The game still draws both, one above the other, in both computers alike: only what the window
 * gets of them differs. */
#ifndef OPENRAC_RAC5_COOP_VIEW_H
#define OPENRAC_RAC5_COOP_VIEW_H

#include "openrac/ui_item.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The player whose view fills the picture when the game draws one for each: 0 or 1, and -1 when
 * both are shown as the game draws them. */
int rac5_coop_view_player(void);

/* The game loads the matrix of its 2D for another part of the HUD: `place` is the view that the
 * part is for, 0 or 1, or 2 for the whole screen (LEVEL_16:0x097540). */
void rac5_coop_view_part(int place);

/* Moves `item`, which the game draws now, from its view to the whole picture. Returns 0 when it is
 * the other player's and not to be shown. */
int rac5_coop_view_item(openrac_game_ui_item* item);

#ifdef __cplusplus
}
#endif

#endif /* OPENRAC_RAC5_COOP_VIEW_H */
