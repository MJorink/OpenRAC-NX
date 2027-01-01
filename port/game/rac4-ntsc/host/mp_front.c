/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The online screens on Deadlocked (mp_front.h): the game's fonts and texts they draw with, their
 * place in the title menu, and its sounds.
 *
 * The menu's manager (0x00220D14) turns its pages by number (func_L00_00719430: +0x118 is the page
 * asked for). ONLINE leads through 0x1A to 0xE, the disc's network setup. The port's screens open in
 * its place, over the page before it: the manager stands still while they are up, and its pages are
 * not drawn, so that what stays is the picture behind the menus. Leaving them leads back to that
 * page. */
#include "mp_front.h"

#include <string.h>

#include "../../common/lib/mp_known.h"
#include "coop_online.h"
#include "kept_picture.h"
#include "menu_backdrop.h"
#include "mp_front_live.h"
#include "mp_front_parts.h"
#include "mp_match.h"
#include "mp_steel.h"
#include "openrac/frame.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/mp_front.h"
#include "openrac/mp_front_input.h"
#include "rac4_game.h"
#include "skin_model.h"

/* The menus' manager, and what it keeps: the page asked for, -1 for none. */
#define MENU_MANAGER 0x00220D14u /* level 0's own address, not to be moved */
#define MANAGER_NEXT 0x118u
#define MANAGER_PAGE 0x108u
#define PAGE_UNDER 0x0Cu
#define PAGE_NUMBER 0x9Cu /* what 0x0071C158 returns */
#define PAGE_IS_POPUP 0xA8u
#define PAGE_NETWORK_SETUP 0xE
#define PAGE_MULTIPLAYER 0x1A
/* GAME SCORE: 0x00707C28 opens the one or the other after a match. */
#define PAGE_SCORE 0x12
#define PAGE_SCORE_AFTER 0x18
#define MENU_OVERLAY 0
/* 1 keeps the game's own interface elements, the menu's pages among them, off the picture
 * (func_00496A78). */
#define ELEMENTS_HIDDEN 0x0021F554u
/* The loading screen (0x00355320): whether it shows two players' halves, and a match's texts. */
#define LOADING_SCREEN 0x00355320u
#define LOADING_SPLIT 0xA68u
#define LOADING_MATCH 0xA69u

/* The fonts' headers, glyphs and kerning, by font (func_00454350 takes them from here). */
#define FONT_HEADERS 0x0021DE98u
#define FONT_GLYPHS 0x0021DEA8u
#define FONT_KERNING 0x0021DEB8u
/* A header: a picture and a palette for each page, then the pictures' formats, the logarithms of
 * their sides, and where both begin, from the header. */
#define HEADER_PAGES 0x10u
#define HEADER_FORMATS 0x40u
#define HEADER_SIDES 0x50u
#define HEADER_PALETTES 0x90u
#define HEADER_PICTURES 0xD0u
#define FORMAT_16_COLOURS 0x14u
#define PAGES_MOST 16
#define KERNING_MOST 64

/* The menus' sounds (func_L00_007647B0). */
enum {
    SOUND_MOVE = 3,
    SOUND_DENIED = 4,
    SOUND_SELECT = 0x1C,
    SOUND_BACK = 0x1A
};

gaddr func_0045E038(int text);
void func_L00_007647B0(int sound);
void func_L00_00719430__game(gaddr manager);
void func_L00_00718910__game(gaddr manager);
void func_L00_00707F28__game(void);
void func_00448788(void);      /* the settings a view's 2D starts with */
void func_00454338(void);      /* the font's page forgotten */
void func_00496A78(int page);  /* draws a page of the interface */
void func_0054C8C0__game(void);
void func_0054CC60__game(void);

static int g_open;    /* the online screens stand in the menu's place */
static int g_drawing; /* they drew the last frame of this program */
static int g_coop;    /* they begin with the co-op games: opened from the title's co-op */
static int g_loading; /* the frame being drawn is of LOADING */
static uint32_t g_program;
static openrac_front_state g_state;

static void draw_loading(void);

/* ---- The fonts and the texts ---- */

/* Both of the front end's fonts are the disc's first, as the disc's multiplayer menus print
 * everything in it. */
static gaddr font_word(gaddr table) {
    const gaddr at = GREF(gaddr, table);

    return at < GUEST_RAM_SIZE ? at : 0;
}

/* Returns the place of `code` in the font's glyphs, 0 for none. */
static gaddr glyph_record(uint32_t code) {
    const gaddr table = font_word(FONT_GLYPHS);
    const unsigned number = rac4_front_glyph(code);

    return table != 0 && number != 0 && table <= GUEST_RAM_SIZE - 0x1000u ? table + 8u * number : 0;
}

/* A glyph is two words, as Up Your Arsenal's: its page and kerning, then its cell's place, its size
 * and its bearings in quarter pixels. */
static int front_glyph(int font, uint32_t code, openrac_front_glyph* out) {
    (void)font;

    const gaddr record = glyph_record(code);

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
    (void)font;

    const gaddr record = glyph_record(code);
    const gaddr table = font_word(FONT_KERNING);
    const int wanted = (int)rac4_front_glyph(next);

    if (record == 0 || wanted == 0 || table == 0) {
        return 0.0f;
    }

    const uint32_t place = GREF(uint32_t, record);

    if ((place & 0xFFF0u) == 0) {
        return 0.0f;
    }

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

static int front_page(int font, int page, openrac_game_ui_image* out) {
    (void)font;

    const gaddr header = font_word(FONT_HEADERS);

    if (header == 0 || page < 0 || page >= PAGES_MOST || header > GUEST_RAM_SIZE - 0x1000u) {
        return 0;
    }

    const gaddr picture = GREF(uint8_t, header + HEADER_PAGES + 2u * (gaddr)page);
    const gaddr palette = GREF(uint8_t, header + HEADER_PAGES + 2u * (gaddr)page + 1u);
    const int wide = GREF(int16_t, header + HEADER_SIDES + 4u * picture);
    const int high = GREF(int16_t, header + HEADER_SIDES + 4u * picture + 2u);

    if (picture >= 16u || palette >= 16u || wide < 3 || wide > 9 || high < 3 || high > 9) {
        return 0;
    }

    const int small = GREF(uint8_t, header + HEADER_FORMATS + picture) == FORMAT_16_COLOURS;

    memset(out, 0, sizeof *out);
    out->pixels = header + GREF(uint32_t, header + HEADER_PICTURES + 4u * picture);
    out->palette = header + GREF(uint32_t, header + HEADER_PALETTES + 4u * palette);
    out->width = (uint16_t)(1u << wide);
    out->height = (uint16_t)(1u << high);
    out->bits = small ? 4 : 8;
    out->swizzled = (OPENRAC_UI_SWIZZLED_PIXELS | OPENRAC_UI_SWIZZLED_UPRIGHT) | (small ? 0u : OPENRAC_UI_SWIZZLED_PALETTE);

    return out->pixels < GUEST_RAM_SIZE && out->palette < GUEST_RAM_SIZE;
}

void rac4_front_text(char* out, size_t size, int id) {
    const gaddr text = func_0045E038(id);

    out[0] = 0;

    if (text != 0 && text < GUEST_RAM_SIZE) {
        rac4_front_utf8(out, size, (const uint8_t*)G(text));
    }
}

/* ---- Their place in the menu ---- */

static void spread(int on) {
    openrac_frame_unclipped(on);
}

/* The frame's shapes have one pose. */
static int front_shape(int id, float pose, openrac_front_shape* out) {
    (void)pose;

    return rac4_steel_shape(id, out);
}

static const openrac_front_host FRONT_HOST = {
    .glyph = front_glyph,
    .kerning = front_kerning,
    .page = front_page,
    .picture = rac4_front_picture,
    .shape = front_shape,
    .spread = spread,
    .look = OPENRAC_FRONT_LOOK_DEADLOCKED,
    .hero = rac4_skin_draw,
};

/* The buttons down in the frame before. */
static uint32_t g_pad_before;

/* The first player's buttons, the left stick as directions. */
static int read_pad(openrac_front_pad* out) {
    uint16_t buttons = 0xFFFF;
    uint8_t stick[4] = {0x80, 0x80, 0x80, 0x80};

    if (!openrac_game_pad_through_mods(0, &buttons, stick)) {
        g_pad_before = 0;
        return 0;
    }

    /* The report has a held button's bit clear, and its two bytes the other way round. */
    const unsigned down = ~(unsigned)buttons & 0xFFFFu;
    uint32_t held = down >> 8 | (down & 0xFFu) << 8;

    /* Right and left, then down and up: the sticks are right x, right y, left x, left y. */
    held |= stick[2] > 0xC0 ? 0x2000u : stick[2] < 0x40 ? 0x8000u : 0;
    held |= stick[3] > 0xC0 ? 0x4000u : stick[3] < 0x40 ? 0x1000u : 0;
    out->held = held;
    out->pressed = held & ~g_pad_before;
    g_pad_before = held;

    return 1;
}

static void play_sounds(uint32_t sounds) {
    /* One a frame, the one that says most. */
    if (sounds & OPENRAC_FRONT_SOUND_DENIED) {
        func_L00_007647B0(SOUND_DENIED);
    } else if (sounds & OPENRAC_FRONT_SOUND_BACK) {
        func_L00_007647B0(SOUND_BACK);
    } else if (sounds & OPENRAC_FRONT_SOUND_SELECT) {
        func_L00_007647B0(SOUND_SELECT);
    } else if (sounds & OPENRAC_FRONT_SOUND_MOVE) {
        func_L00_007647B0(SOUND_MOVE);
    }
}

int rac4_front_is_open(void) {
    return g_open;
}

static void open_front(void) {
    g_open = 1;
    g_drawing = 0;
    /* The button that opened them chooses nothing on them. */
    g_pad_before = ~0u;
    openrac_front_begin(g_coop ? OPENRAC_FRONT_COOP : OPENRAC_FRONT_ONLINE);
    mp_known_use("rac4-servers.txt");
    rac4_front_go_online();
}

void rac4_front_want_coop(void) {
    g_coop = 1;
}

static int is_score(int page) {
    return page == PAGE_SCORE || page == PAGE_SCORE_AFTER;
}

void rac4_front_close(void) {
    const gaddr manager = GREF(gaddr, MENU_MANAGER);

    /* From the title straight here no page of the menus was open yet. After a match the disc still asks
     * for its GAME SCORE, whose place the results had. */
    if (g_open && manager != 0
        && (GREF(gaddr, manager + MANAGER_PAGE) == 0
            || is_score(GREF(int32_t, manager + MANAGER_NEXT)))) {
        GREF(int32_t, manager + MANAGER_NEXT) = PAGE_MULTIPLAYER;
    }

    g_open = 0;
    g_coop = 0;
    g_drawing = 0;
    rac4_skin_close();
    openrac_front_reset();
    openrac_game_text_input(0);
}

/* A match in between has read other programs over the fonts and the pictures. */
static void follow_program(void) {
    if (!g_drawing || g_program != rac4_program_loads()) {
        g_drawing = 1;
        g_program = rac4_program_loads();
        openrac_front_install(&FRONT_HOST);
        openrac_front_program_changed();
        rac4_front_pictures_reset();
    }
}

/* Choose the backdrop and draw the page from the same state. */
static int prepare_front(void) {
    follow_program();

    const int demo = rac4_front_demo(&g_state);

    if (!demo) {
        rac4_front_live(&g_state);
    }

    return demo;
}

static void draw_front(int demo) {
    const openrac_front_input input = openrac_front_read_input(MENU_OVERLAY, read_pad, 0);

    play_sounds(openrac_front_frame(&g_state, &input));

    /* The menu can draw the first loading page before the disc starts its own. */
    if (!demo && g_state.stage == OPENRAC_FRONT_STAGE_LOADING) {
        rac4_keep_loading_page();
    }

    for (openrac_front_command command; openrac_front_take(&command) != 0;) {
        if (!demo) {
            rac4_front_command(&command);
        } else if (command.kind == OPENRAC_FRONT_DO_LEAVE_ONLINE) {
            rac4_front_close();
        } else {
            rac4_front_demo_command(&command);
        }
    }
}

/* 0x00719430, mp_menu_change_page. The disc's GAME SCORE has ten rows, so after a match online the
 * port's results come in its place. */
void func_L00_00719430(gaddr manager) {
    const int next = GREF(int32_t, manager + MANAGER_NEXT);

    if (next == PAGE_NETWORK_SETUP || (is_score(next) && rac4_front_has_results())) {
        GREF(int32_t, manager + MANAGER_NEXT) = -1;
        open_front();
        return;
    }

    func_L00_00719430__game(manager);
}

/* 0x00718910, mp_menu_manager_update. */
void func_L00_00718910(gaddr manager) {
    if (g_open) {
        rac4_front_tick();
    }

    rac4_coop_online_tick();

    /* After a campaign its room is on show again. */
    if (rac4_coop_take_return() && !g_open) {
        rac4_front_want_coop();
        open_front();
    }
    if (g_open) {
        return;
    }

    func_L00_00718910__game(manager);
}

/* Whether the menus show GAME SCORE, a pop-up over it or not. */
static int shows_score(gaddr manager) {
    if (g_open) {
        return g_state.stage == OPENRAC_FRONT_STAGE_RESULTS;
    }

    /* The page, then those a pop-up stands over. */
    for (gaddr page = manager != 0 ? GREF(gaddr, manager + MANAGER_PAGE) : 0; page != 0;
         page = GREF(gaddr, page + PAGE_UNDER)) {
        const int number = GREF(int32_t, page + PAGE_NUMBER);

        if (is_score(number)) {
            return 1;
        }

        if (GREF(uint8_t, page + PAGE_IS_POPUP) != 1) {
            break;
        }
    }

    return 0;
}

/* The frame drawn is one of 0x00707FD0, which counts itself in here: the loop a message box of the
 * menus runs until it is answered. */
#define MESSAGE_FRAMES 0x002209A4u
/* The interface's page over all players, where the message box is. */
#define MESSAGE_PAGE 4

/* The message box of the disc's menus. 0x00707FD0 draws its page after the frame's vertical blank, in
 * the list of the same frame; the window's frame ends at the blank, so the box came at the start of the
 * next one, under its clear. It is drawn here, before the blank. */
static void draw_message(void) {
    if (GREF(int32_t, MESSAGE_FRAMES) > 0) {
        func_00448788();
        func_00454338();
        func_00496A78(MESSAGE_PAGE);
    }
}

/* 0x00707F28, mp_menu_draw_frame: the frame cleared, then the manager's pages. The picture behind
 * them comes between the two (menu_backdrop.h). */
void func_L00_00707F28(void) {
    const gaddr place = MENU_MANAGER, hidden = OPENRAC_DATA(ELEMENTS_HIDDEN);
    const gaddr manager = GREF(gaddr, place);
    const int online = g_open && manager != 0;
    const int demo = online ? prepare_front() : 0;

    rac4_menu_backdrop_next(shows_score(manager));

    if (!online) {
        func_L00_00707F28__game();
        draw_message();
        return;
    }

    const uint8_t before = GREF(uint8_t, hidden);

    GREF(gaddr, place) = 0;
    GREF(uint8_t, hidden) = 1;
    func_L00_00707F28__game();
    GREF(uint8_t, hidden) = before;
    GREF(gaddr, place) = manager;
    draw_front(demo);
}

/* ---- LOADING ---- */

/* 0x0054C8C0, loading_screen_draw. A match of the port's own menus keeps the picture of its map, and
 * the port's page stands in the place of the texts. */
void func_0054C8C0(void) {
    const gaddr screen = OPENRAC_DATA(LOADING_SCREEN);
    const uint8_t split = GREF(uint8_t, screen + LOADING_SPLIT);

    if (!g_open || GREF(uint8_t, screen + LOADING_MATCH) == 0) {
        func_0054C8C0__game();

        /* A match started directly can still have the disc's loading screen. */
        if (GREF(uint8_t, screen + LOADING_MATCH) != 0) {
            rac4_keep_loading_page();
        }

        return;
    }

    g_loading = 1;
    GREF(uint8_t, screen + LOADING_MATCH) = 0;
    GREF(uint8_t, screen + LOADING_SPLIT) = 0;
    func_0054C8C0__game();
    GREF(uint8_t, screen + LOADING_MATCH) = 1;
    GREF(uint8_t, screen + LOADING_SPLIT) = split;
    g_loading = 0;
}

/* 0x0054CC60: the bars above and below the texts, drawn last. */
void func_0054CC60(void) {
    if (!g_loading) {
        func_0054CC60__game();
        return;
    }

    /* The room's last frame says who plays and where. Who was still at the last results had none. */
    if (g_state.stage == OPENRAC_FRONT_STAGE_RESULTS) {
        rac4_front_live(&g_state);
    }

    g_state.stage = OPENRAC_FRONT_STAGE_LOADING;
    draw_loading();
    rac4_keep_loading_page();
}

static void draw_loading(void) {
    static const openrac_front_input NOTHING = {.seconds = 1.0f / 60.0f};

    follow_program();
    openrac_game_text_input(0);
    openrac_front_frame(&g_state, &NOTHING);

    /* Nothing is chosen here, so nothing is carried out. */
    for (openrac_front_command command; openrac_front_take(&command) != 0;) {
    }
}

int rac4_front_waiting(void) {
    /* Leave the disc's other changes of level alone, and a match that began without the online
     * screens: its backdrop would flash up with nothing on it. */
    if (rac4_mp_match_phase() != MATCH_PLAYING || !g_open
        || g_state.stage != OPENRAC_FRONT_STAGE_LOADING) {
        return 0;
    }

    /* The room data lives on the host. The new program supplies the art and fonts. */
    rac4_menu_backdrop_draw();
    draw_loading();

    return 1;
}
