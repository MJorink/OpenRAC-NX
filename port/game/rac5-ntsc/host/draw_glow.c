/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Size Matters' glow. What glows is drawn with a mark in the picture's alpha
 * (SYSTEM_SetBloomWrite), and RENDEREFFECT_Bloom copies the marked pixels, blurs them and adds
 * them to the picture. The window has an effect that does the same (OPENRAC_SCREEN_GLOW);
 * mesh_strips.cpp makes the marks. */
#include "draw.h"
#include "game_protos.h"

/* The originals (libraries.tsv). */
void game_SYSTEM_SetBloomWrite__Fb__game(int on);
void func_L01_00DED8D8__game(int on);
void game_RENDEREFFECT_Bloom__FUcb__game(unsigned char threshold, int force);

/* The game's switches: g_bDoBloom, g_bShowBloom, and g_MaterialHasBloomedThisFrame. */
#define GLOW_ON 0x01EF10B8u
#define GLOW_SHOWN 0x01EF10CCu
#define GLOW_DRAWN 0x01EF5918u

/* SYSTEM_SetBloomWrite: what follows glows, or not. */
void game_SYSTEM_SetBloomWrite__Fb(int on) {
    rac5_draw.glows = (on & 0xFF) != 0;
    game_SYSTEM_SetBloomWrite__Fb__game(on);
}

/* The level's copy (LEVEL_01:0x0A2558). */
void func_L01_00DED8D8(int on) {
    rac5_draw.glows = (on & 0xFF) != 0;
    func_L01_00DED8D8__game(on);
}

/* RENDEREFFECT_Bloom: with `force` the whole picture glows. */
void game_RENDEREFFECT_Bloom__FUcb(unsigned char threshold, int force) {
    const int whole = (force & 0xFF) != 0;

    if (GREF(uint8_t, GLOW_ON) && GREF(uint8_t, GLOW_SHOWN) && threshold != 0
        && (whole || GREF(uint8_t, GLOW_DRAWN))) {
        rac5_draw_glow(whole);
    }

    game_RENDEREFFECT_Bloom__FUcb__game(threshold, force);
}
