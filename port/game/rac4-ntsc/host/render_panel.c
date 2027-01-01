/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked: the off-screen panel a preview's mobys are drawn into and then shown as world quads, as a
 * panel of the frame recorder (common/lib/render_panel.h). Up Your Arsenal's routines (rac3-pal/host/
 * render_panel.c), with the depth's place chosen by a fourth argument and the clear's colour a fifth.
 * The addresses are level 0's; the game's own C runs, for the numbers it leaves (the size of the
 * picture drawn in, the quads' texture 0x0021DA58), and its packets go nowhere. gfx_put_draw_env
 * (0x00459430, ui2d.c) closes the panel.
 */
#include "../../common/lib/render_panel.h"

#include <stdint.h>

#include "openrac/guest.h"
#include "textures.h"

void func_L00_005C4E38__game(int tw, int th, int place, int depth, int colour);
void func_L00_005C5278__game(int width, int height);

/* 0x005C4E38 of level 0: draws into the panel at `place` from here, its size's log2 `tw` and `th`. */
void func_L00_005C4E38(int tw, int th, int place, int depth, int colour) {
    openrac_panel_open(0, tw, th, place);
    rac4_texture_drawn_into(place >> 8);
    func_L00_005C4E38__game(tw, th, place, depth, colour);
}

/* 0x005C5278 of level 0: strips that keep the colour and clear the depth. */
void func_L00_005C5278(int width, int height) {
    func_L00_005C5278__game(width, height);
    openrac_panel_clear_depth(0);
}
