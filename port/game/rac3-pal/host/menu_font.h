/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/* Up Your Arsenal's fonts for the record of printed texts (common/lib/menu_texts.h). */
#pragma once

#include "../../common/lib/menu_texts.h"

#ifdef __cplusplus
extern "C" {
#endif

/* How this game's font reads a text. */
extern const openrac_menu_font rac3_menu_font;

/* The size, in pixels, of the screen the recorded places are on. Returns 0 while level 39's menus are
 * up: they take the mouse themselves (mp_ui_pointer.c). */
int openrac_rac3_menu_screen(float* width, float* height);

#ifdef __cplusplus
}
#endif
