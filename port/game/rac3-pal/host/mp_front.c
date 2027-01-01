/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The online front end on Up Your Arsenal: the disc's fonts and pictures it draws with, its place
 * in level 39's 2D pass, and the pad, keyboard, mouse and touch it reads.
 *
 * The game's font tables (seen in game code: func_0038E150 to func_0038E7E8, FontSelect, the text's
 * width and its print): a glyph is two words, its page and kerning, then its cell's place, size and
 * bearings in quarter pixels. */
#include "mp_front.h"

#include <rac3_version.h>
#include <stdint.h>
#include <string.h>

#include "exec.h"
#include "mp/game_protos.h"
#include "mp_backdrop.h"
#include "mp_bot.h"
#include "mp_front_live.h"
#include "mp_front_local.h"
#include "mp_front_parts.h"
#include "mp_hud_panel.h"
#include "mp_menus.h"
#include "mp_net_internal.h"
#include "mpui/edit.h"
#include "openrac/frame.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/mp_front.h"
#include "openrac/mp_front_input.h"
#include "ui2d.h"
#include "ui_adapter.h"

/* The program with the multiplayer menus. */
#define LOBBY_OVERLAY 39

/* ---- The game's fonts ---- */

/* Level 39's copies of the font tables: per font its glyphs and its kerning pairs. */
#define FONT_GLYPHS RAC3_MADDR(0x00241460u)
#define FONT_KERNING RAC3_MADDR(0x00241468u)

/* The first glyph of the characters the game writes in two bytes. */
#define TWO_BYTE_GLYPHS 0x7Fu
/* The French joined oe, which the lobby's keyboard does not type: Unicode's codes and the game's. */
#define UNICODE_CAPITAL_OE 0x152u
#define UNICODE_OE 0x153u
#define GAME_CAPITAL_OE 0x8037u
#define GAME_OE 0x8038u
/* A font's kerning list ends well before this many pairs. */
#define KERNING_MOST 64

const uint16_t* rac3_front_letters(void) {
    static uint16_t latin[256];

    /* The alphabet the lobby's own keyboard types with (func_L39_006DA090), read once. */
    if (latin[0] == 0) {
        latin[0] = 1;
        mp_func_L39_00595020();

        for (int c = 0xA1; c < 256; c++) {
            const int found = mp_func_L39_00595430(c);

            latin[c] = found > 32 && (found < 127 || (found & 0x8000)) ? (uint16_t)found : 0;
        }
    }

    return latin;
}

/* Returns the game's code of the Unicode character `code`, 0 when its fonts do not have it. */
static unsigned game_code(uint32_t code) {
    if (code > 32 && code < 127) {
        return code;
    }

    if (code == UNICODE_CAPITAL_OE || code == UNICODE_OE) {
        return code == UNICODE_OE ? GAME_OE : GAME_CAPITAL_OE;
    }

    if (code < 0xA1 || code > 0xFF) {
        return 0;
    }

    /* A map has its own text table. The lobby's keyboard code is no longer loaded there. */
    if (openrac_game_loaded_overlay() != LOBBY_OVERLAY) {
        return openrac_online.hud.glyphs[code];
    }

    return rac3_front_letters()[code];
}

/* Returns the place of `code` in `font`'s glyph table, 0 for none. */
static gaddr glyph_record(int font, uint32_t code) {
    const gaddr table = GREF(gaddr, FONT_GLYPHS + 4u * (gaddr)font);
    const unsigned game = code == ' ' ? ' ' : game_code(code);

    if (table == 0 || table >= GUEST_RAM_SIZE || game == 0) {
        return 0;
    }

    const unsigned index =
        game < 0x80 ? game : (((game >> 8 & 0x7Fu) << 8) | (game & 0xFFu)) + TWO_BYTE_GLYPHS;
    const gaddr record = table + 8u * index;

    return record <= GUEST_RAM_SIZE - 8u ? record : 0;
}

static int front_glyph(int font, uint32_t code, openrac_front_glyph* out) {
    const gaddr record = glyph_record(font, code);

    if (record == 0) {
        return 0;
    }

    const uint32_t place = GREF(uint32_t, record);
    const uint32_t shape = GREF(uint32_t, record + 4u);

    memset(out, 0, sizeof *out);
    out->page = (int)(place & 0xFu);
    out->u = (float)(place >> 16 & 0x1FFu);
    out->v = (float)(shape & 0x1FFu);
    out->w = (float)(shape >> 23 & 0x3Fu);
    out->h = (float)(shape >> 17 & 0x3Fu);
    out->bearing = (float)(((place >> 25) + 2u) & 0xFCu) / 4.0f;
    out->rise = (float)(int8_t)(shape >> 9 & 0xFFu) / 4.0f;
    out->advance = (float)(((shape >> 29) + 2u) & 0xFCu) / 4.0f;

    /* An empty record is a character the font leaves out; a space has a width only. */
    return out->w > 0.0f;
}

static float front_kerning(int font, uint32_t code, uint32_t next) {
    const gaddr record = glyph_record(font, code);
    const gaddr after = glyph_record(font, next);
    const gaddr table = GREF(gaddr, FONT_KERNING + 4u * (gaddr)font);

    if (record == 0 || after == 0 || table == 0 || table >= GUEST_RAM_SIZE) {
        return 0.0f;
    }

    const uint32_t place = GREF(uint32_t, record);

    if ((place & 0xFFF0u) == 0) {
        return 0.0f;
    }

    const int wanted = (int)((after - GREF(gaddr, FONT_GLYPHS + 4u * (gaddr)font)) / 8u);
    gaddr pair = table + (place >> 2 & 0x3FFCu);

    for (int n = 0; n < KERNING_MOST && pair <= GUEST_RAM_SIZE - 4u; n++, pair += 4u) {
        if (GREF(int16_t, pair) == wanted) {
            return (float)GREF(int8_t, pair + 2u) / 4.0f;
        }

        if (GREF(uint8_t, pair + 3u) != 0) {
            break;
        }
    }

    return 0.0f;
}

/* ---- Its place in the frame ---- */

void rac3_front_spread(int on) {
    openrac_frame_anchor_at(rac3_ui2d_mp_level().cursor);
    openrac_frame_unclipped(on);
}

static const openrac_front_host FRONT_HOST = {
    .glyph = front_glyph,
    .kerning = front_kerning,
    .page = rac3_ui_font_page,
    .picture = rac3_front_picture,
    .shape = rac3_front_shape,
    .spread = rac3_front_spread,
    .look = OPENRAC_FRONT_LOOK_UP_YOUR_ARSENAL,
};

/* ---- The input ---- */

/* The lobby's menu events, 1 to 16 (func_L39_00686138), as the front end's presses. */
static const uint32_t EVENT_PRESSES[17] = {
    0,
    OPENRAC_FRONT_PRESS_UP,
    OPENRAC_FRONT_PRESS_DOWN,
    OPENRAC_FRONT_PRESS_LEFT,
    OPENRAC_FRONT_PRESS_RIGHT,
    OPENRAC_FRONT_PRESS_BACK,
    OPENRAC_FRONT_PRESS_CIRCLE,
    OPENRAC_FRONT_PRESS_ACCEPT,
    OPENRAC_FRONT_PRESS_SQUARE,
    OPENRAC_FRONT_PRESS_SELECT,
    OPENRAC_FRONT_PRESS_START,
    OPENRAC_FRONT_PRESS_L1,
    OPENRAC_FRONT_PRESS_L2,
    0,
    OPENRAC_FRONT_PRESS_R1,
    OPENRAC_FRONT_PRESS_R2,
    0,
};

/* A pad record's held buttons (host/pad.c), and L2 among them. */
#define PAD_HELD 0x1A0u
#define PAD_L2 1u
/* What the menus read of it: the buttons and the stick's directions held, and those that went down. */
#define PAD_MENU_HELD 0x1C0u
#define PAD_MENU_PRESSED 0x1C4u

static int g_shown;
static int g_tour;    /* Keep a running map tour through later changes of city. */
static int g_loading; /* LOADING is up */
static openrac_front_state g_state;

/* Reads the pad the menus follow. The lobby does it with its events, but not before its first
 * screen: a server's rules may show then. */
static int read_pad(openrac_front_pad* out) {
    const gaddr pad = GREF(gaddr, ACTIVE_PAD);

    if (pad == 0 || pad > GUEST_RAM_SIZE - PAD_MENU_PRESSED - 4u) {
        return 0;
    }

    out->pressed = GREF(uint32_t, pad + PAD_MENU_PRESSED);
    out->held = GREF(uint32_t, pad + PAD_MENU_HELD);

    return 1;
}

/* ---- The frame ---- */

/* Plays the menu sounds the front end asks for (level_sound_play_now, func_L39_00688340). */
void rac3_front_play_sounds(uint32_t sounds) {
    static const struct {
        uint32_t bit;
        int sound;
    } SOUNDS[] = {
        {OPENRAC_FRONT_SOUND_DENIED, 5},
        {OPENRAC_FRONT_SOUND_BACK, 0x17},
        {OPENRAC_FRONT_SOUND_SELECT, 4},
        {OPENRAC_FRONT_SOUND_MOVE, 3},
    };

    /* One a frame, the one that says most. */
    for (unsigned n = 0; n < sizeof SOUNDS / sizeof SOUNDS[0]; n++) {
        if (sounds & SOUNDS[n].bit) {
            /* The lobby's sound routine is not loaded on a map. */
            if (openrac_game_loaded_overlay() == LOBBY_OVERLAY) {
                mp_func_L39_00688340(SOUNDS[n].sound, 0, 0);
            } else {
                mp_panel_sound(SOUNDS[n].sound);
            }

            return;
        }
    }
}

void rac3_front_install(void) {
    /* A program change replaces the fonts and invalidates the previous measurements. */
    rac3_ui_adapter_install();
    openrac_front_install(&FRONT_HOST);
    openrac_front_program_changed();
}

int rac3_front_shown(void) {
    return g_shown;
}

int rac3_front_event(gaddr pad, int event) {
    if (!g_shown) {
        return 0;
    }

    /* The menus follow the first player's pad alone. */
    if (pad != GREF(gaddr, ACTIVE_PAD)) {
        return 1;
    }

    const int known = event > 0 && event < (int)(sizeof EVENT_PRESSES / sizeof EVENT_PRESSES[0]);

    openrac_front_input_event(
        known ? EVENT_PRESSES[event] : 0, (GREF(uint32_t, pad + PAD_HELD) & PAD_L2) != 0
    );

    return 1;
}

int rac3_front_loads(void) {
    return g_loading || g_shown;
}

void rac3_front_draw_loading(void) {
    static const openrac_front_input NOTHING = {.seconds = 1.0f / 60.0f};

    /* The room's last frame says who plays and where; the game's record says the rest. */
    if (!g_loading) {
        openrac_game_text_input(0);
    }

    g_loading = 1;
    g_shown = 0;

    /* Nobody waits in front of a bot's loading screen. */
    if (mp_bot()) {
        return;
    }

    g_state.stage = OPENRAC_FRONT_STAGE_LOADING;
    rac3_front_fill_loading(&g_state);
    rac3_front_shapes_kept(1);
    rac3_front_picture_tick();
    openrac_front_frame(&g_state, &NOTHING);
    rac3_front_shapes_kept(0);
    openrac_frame_anchor(0);

    /* Nothing is chosen here, so nothing is carried out. */
    for (openrac_front_command command; openrac_front_take(&command);) {
    }
}

int rac3_front_draw(void) {
    const int demo = rac3_front_demo(&g_state);

    g_loading = 0;

    if (!demo && !rac3_front_live(&g_state)) {
        if (g_shown) {
            openrac_front_reset();
            openrac_game_text_input(0);
        }

        g_shown = 0;
        rac3_front_opened(0);
        return 0;
    }

    /* A bot has the menus' state and no picture of them. */
    if (mp_bot()) {
        g_shown = 1;
        rac3_front_opened(1);
        return 1;
    }

    if (!g_shown) {
        g_tour = 0;
        rac3_front_install();
        rac3_front_pictures_reset();
        rac3_front_shapes_reset();
    }

    /* The map a screen shows, over the menus' own picture and under every panel. */
    const int own_map = g_state.map_picture == RAC3_FRONT_CUSTOM_PHOTO;
    const int shown_map = own_map ? g_state.match.map : g_state.map_picture - RAC3_FRONT_MAP_PHOTO;

    /* A rules panel can open and close before the menus. Keep their own world during login. */
    if (demo || g_state.local
        || (g_state.stage != OPENRAC_FRONT_STAGE_NONE && !g_state.rules.id
            && (!srv.stream || srv.login == LOGIN_READY))) {
        g_tour = 1;
    }

    /* Stopping a tour on a city change would reload the lobby scenery between maps. */
    if (g_tour) {
        rac3_backdrop_draw(g_state.map_picture ? RAC3_BACKDROP_FIRST + shown_map : -1);
    }

    const openrac_front_input input =
        openrac_front_read_input(LOBBY_OVERLAY, read_pad, rac3_front_local_keys_taken());
    rac3_front_picture_tick();
    const uint32_t sounds = openrac_front_frame(&g_state, &input);

    openrac_frame_anchor(0);
    rac3_front_play_sounds(sounds);

    for (openrac_front_command command; openrac_front_take(&command);) {
        if (demo) {
            rac3_front_demo_command(&command);
        } else {
            rac3_front_command(&command);
        }
    }

    /* A server's rules may come before the menus: nothing of theirs is open yet. */
    const int open = openrac_front_screen() != OPENRAC_FRONT_CLOSED || g_state.account.cover != 0;

    g_shown = open || g_state.rules.id != 0;
    rac3_front_opened(open && !demo);

    return g_shown;
}
