/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Which of Size Matters' 2D belongs to its HUD, for a picture wider than the game's (hud.c). */
#ifndef OPENRAC_RAC5_HUD_H
#define OPENRAC_RAC5_HUD_H

#include "openrac/ui_item.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Gives `item`, which the game draws now, the HUD's placement when it is part of the HUD. */
void rac5_hud_place(openrac_game_ui_item* item);

#ifdef __cplusplus
}
#endif

#endif /* OPENRAC_RAC5_HUD_H */
