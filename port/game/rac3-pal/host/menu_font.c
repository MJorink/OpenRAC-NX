/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Up Your Arsenal's fonts for the record of printed texts (menu_font.h). */
#include "menu_font.h"

#include "exec.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "ui_adapter.h"

/* The first multiplayer map; the programs before it are the menus. */
#define FIRST_MP_MAP 40

/* Whether the cell (u, v) is the current font's glyph `code`. */
static int is_glyph(int u, int v, uint32_t code) {
    const gaddr table = rac3_ui_font_table();
    const int font = rac3_ui_font_index();

    /* The game has two fonts. */
    if (table == 0 || font < 0 || font > 1) {
        return 0;
    }

    const gaddr glyphs = GREF(gaddr, table + 8u + 4u * (gaddr)font);

    /* No table yet, or a broken one. */
    if (glyphs == 0 || glyphs >= GUEST_RAM_SIZE - 0x1000u) {
        return 0;
    }

    return (int)((GREF(uint32_t, glyphs + 8u * code) >> 16) & 0x1FFu) == u
           && (int)(GREF(uint32_t, glyphs + 8u * code + 4u) & 0x1FFu) == v;
}

const openrac_menu_font rac3_menu_font = {.is_glyph = is_glyph, .two_bytes = 0};

int openrac_rac3_menu_screen(float* width, float* height) {
    rac3_ui_screen(width, height);

    return rac3_exec_program() != RAC3_EXEC_MULTIPLAYER
           || openrac_game_loaded_overlay() >= FIRST_MP_MAP;
}
