/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * How the pages for a match with another computer look (room_menu.h). The game draws its menus from
 * a bank of numbered parts: rows, boxes and bars, and rectangles that say where a text goes. Every
 * module has the same bank, and with it the parts of the PSP game's online pages, which the disc's
 * modules for two players still draw some of: "Staging Room" (LEVEL_20 0x0F5898), "Create Game"
 * (0x0F3FA8), "Size Matters - Ad Hoc" (0x0F1200). The bars and the background here are theirs
 * (0x0EFD90, 0x0F54B8), the rows' list is the one that draws every menu.
 *
 * The front end's functions that are called here, by the names in Secret Agent Clank's symbols:
 * func_L01_00DFA780 HUD_DrawWidget3d, 00DF9A88 HUD_GetBoundingBox, 00DF78C0 HUD_DrawRectangleArea,
 * 00DF4ED8 HUD_FontPrintLeftScaled and 00DF5DC8 its fellow for a middle, 00DF4020
 * HUD_FontSetColor, 00E057E0 PAUSEMENU_Render, 00E7D830 GetStr. */
#include <stdio.h>
#include <string.h>

#include "game_protos.h"
#include "key_caps.h"
#include "openrac/guest.h"
#include "room_menu.h"
#include "room_texts.h"

/* The bars above and below a page, and the rectangles of the title and of the buttons' texts. */
#define PART_TITLE_BAR 0x34Eu
#define PART_BUTTON_BAR 0x341u
#define BOX_TITLE 0xC5u
#define BUTTONS 4
static const unsigned int BOX_BUTTONS[BUTTONS] = {0xCDu, 0x9Cu, 0xA8u, 0xC6u};
#define BUTTON_SCALE 0.75f

/* The second to the fourth row of a menu page, with the rows' glows and the texts' rectangles. */
#define PART_ROW 0x343u
#define PART_ROW_GLOW 0x349u
#define BOX_ROW 0xC8u

/* The wide box of the staging room, and the two halves with the players of "Configure Game". */
#define PART_WIDE_BOX 0x509u
#define PART_HALVES 0x4D7u
#define PART_HALF_GLOW 0x4D8u /* the left one's; the right one's is the next */
#define LEFT_HALF 152
#define RIGHT_HALF 326

/* A cell of "Configure Weapons" and what lights it up. */
#define PART_CELL 0x34Fu
#define PART_CELL_GLOW 0x4EFu

/* How a part is drawn: at a place that is not its own, and in the colour of glow_colour. */
#define PART_AT 1
#define PART_IN_COLOUR 4

/* A list and a row of it, by their bytes (menu_mouse.c has others). */
#define LIST_ROWS 0x00u
#define LIST_COUNT 0x04u
#define LIST_TEXT_SCALE 0x0Cu
#define LIST_SELECTED_SCALE 0x10u
#define LIST_FRAME_COLOUR 0x18u
#define LIST_GLOW_COLOUR 0x1Cu
#define LIST_TEXT_COLOUR 0x20u
#define LIST_BYTES 0xB0u
#define ROW_TEXT 0x00u
#define ROW_PART 0x04u
#define ROW_BOX 0x08u
#define ROW_SECOND 0x30u /* the row's other texts: none */
#define ROW_SCALE_X 0xC0u
#define ROW_SCALE_Y 0xC4u
#define ROW_GLOW 0xC8u
#define ROW_ACTIVE 0xCCu
#define ROW_VISIBLE 0xCDu
#define ROW_BYTES 0xE8u
#define NO_PART 0xFFFFFFFFu

/* Colours: blue, green and red after the alpha. */
#define WHITE 0xFFFFFFFFu
#define PALE 0xFFB0B0B0u
#define GOLD 0xFF60FFFFu
#define FRAME_COLOUR 0xFF09A5D0u
#define TOP_COLOUR 0xFF000000u
#define BOTTOM_COLOUR 0xFF4D422Eu
#define THERE_COLOUR 0x9080A000u /* the green of a player who is ready in "Configure Game" */

/* The screen in the pixels of the game's 2D. */
#define SCREEN_WIDTH 480
#define SCREEN_HEIGHT 272
#define MIDDLE (SCREEN_WIDTH / 2)

/* The code's cells: how far apart, and the middle of their row. */
#define CELL_STEP 46
#define CELL_Y 140
#define CELL_HALF 21
/* Bytes of game memory for a line of the port's. */
#define OWN_TEXT_BYTES 0x40u
/* The bytes of one of a code's letters there, with its zero. */
#define LETTER_BYTES 2u

/* The rows' texts. */
static const int ROW_TEXTS[RAC5_ROOM_ROWS] =
    {[RAC5_ROOM_ROW_OFFLINE] = RAC5_TEXT_OFFLINE,
     [RAC5_ROOM_ROW_CREATE] = RAC5_TEXT_CREATE_GAME,
     [RAC5_ROOM_ROW_JOIN] = RAC5_TEXT_JOIN_GAME};

/* A rectangle as the bank gives it. */
struct box {
    int32_t left, top, right, bottom;
};

gaddr rac5_room_disc_text(int number) {
    return func_L01_00E7D830(number);
}

/* Where the text rectangle `id` is. */
static struct box box_of(unsigned int id) {
    GFRAME(place, sizeof(struct box));

    memset(G(place), 0, sizeof(struct box));
    (void)func_L01_00DF9A88(id, place, 0.0f);

    return GREF(struct box, place);
}

/* Draws part `id` at its place. */
static void draw_part(unsigned int id) {
    func_L01_00DFA780(id, 0, 0, 0, 1.0f, 1.0f, 0.0f, WHITE, 0.0f);
}

/* Draws part `id` in one colour, with its middle at `x`, `y`, or at its place where x is 0. */
static void draw_glow(unsigned int id, int x, int y, unsigned int colour) {
    const unsigned char how = PART_IN_COLOUR | (x != 0 ? PART_AT : 0);

    func_L01_00DF4010(colour);
    func_L01_00DFA780(id, how, x, y, 1.0f, 1.0f, 0.0f, WHITE, 0.0f);
}

/* Draws `text` around `x`, on the line `bottom`. */
static void draw_text(gaddr text, int x, int bottom, float scale, unsigned int colour) {
    func_L01_00DF4020((int)colour);
    func_L01_00DF5DC8((short)x, (short)bottom, text, scale, scale);
}

static void draw_disc_text(int number, int x, int bottom, float scale, unsigned int colour) {
    draw_text(rac5_room_disc_text(number), x, bottom, scale, colour);
}

/* The background and the two bars, with the page's title. */
static void draw_frame(int title) {
    const struct box at = box_of(BOX_TITLE);

    func_L00_00FA3650(0, 0);
    func_L01_00DF78C0(
        1.0f,
        1.0f,
        0.0f,
        0,
        0,
        SCREEN_WIDTH,
        SCREEN_HEIGHT,
        TOP_COLOUR,
        TOP_COLOUR,
        BOTTOM_COLOUR,
        BOTTOM_COLOUR
    );
    draw_part(PART_TITLE_BAR);
    draw_disc_text(title, (at.left + at.right) / 2, at.bottom, 1.0f, WHITE);
    draw_part(PART_BUTTON_BAR);
}

/* The text of a button in place `place` of the lower bar. */
static void draw_button(int place, gaddr text) {
    const struct box at = box_of(BOX_BUTTONS[place]);

    func_L01_00DF4020((int)WHITE);
    func_L01_00DF4ED8((short)at.left, (short)at.bottom, text, BUTTON_SCALE, BUTTON_SCALE);
}

void rac5_room_make_list(gaddr at, int row) {
    const gaddr pointers = at + LIST_BYTES;
    const gaddr rows = pointers + 4u * (RAC5_ROOM_ROWS + 1);

    _Static_assert(
        LIST_BYTES + 4u * (RAC5_ROOM_ROWS + 1) + ROW_BYTES * RAC5_ROOM_ROWS <= RAC5_ROOM_LIST_BYTES,
        "the list has room"
    );
    memset(G(at), 0, RAC5_ROOM_LIST_BYTES);
    GREF(gaddr, at + LIST_ROWS) = pointers;
    GREF(int32_t, at + LIST_COUNT) = RAC5_ROOM_ROWS;
    GREF(int32_t, at + RAC5_ROOM_LIST_SELECTED) = row;
    GREF(float, at + LIST_TEXT_SCALE) = 1.0f;
    GREF(float, at + LIST_SELECTED_SCALE) = 1.0f;
    GREF(uint32_t, at + LIST_FRAME_COLOUR) = FRAME_COLOUR;
    GREF(uint32_t, at + LIST_GLOW_COLOUR) = func_L01_00DFDE38(RAC5_FRONT_GLOW);
    GREF(uint32_t, at + LIST_TEXT_COLOUR) = WHITE;

    /* A row has one text, in the middle. */
    for (uint32_t i = 0; i < RAC5_ROOM_ROWS; ++i) {
        const gaddr r = rows + i * ROW_BYTES;

        GREF(gaddr, pointers + 4u * i) = r;
        GREF(int32_t, r + ROW_TEXT) = ROW_TEXTS[i];
        GREF(uint32_t, r + ROW_PART) = PART_ROW + i;
        GREF(uint32_t, r + ROW_BOX) = BOX_ROW + i;
        GREF(uint32_t, r + ROW_SECOND + ROW_PART) = NO_PART;
        GREF(uint32_t, r + ROW_SECOND + ROW_BOX) = NO_PART;
        GREF(float, r + ROW_SCALE_X) = 1.0f;
        GREF(float, r + ROW_SCALE_Y) = 1.0f;
        GREF(uint32_t, r + ROW_GLOW) = PART_ROW_GLOW + i;
        GREF(uint8_t, r + ROW_ACTIVE) = 1;
        GREF(uint8_t, r + ROW_VISIBLE) = 1;
    }
}

static void draw_choice(const struct rac5_room_page* page) {
    GFRAME(list, RAC5_ROOM_LIST_BYTES);

    draw_frame(RAC5_TEXT_MULTIPLAYER);
    rac5_room_make_list(list, page->row);
    func_L01_00E057E0(list);
    draw_button(0, rac5_room_disc_text(RAC5_TEXT_SELECT));
    draw_button(3, rac5_room_disc_text(RAC5_TEXT_BACK));
}

/* The code of the room, large, with its letters apart. */
static void draw_code(const char* code) {
    GFRAME(text, 2u * RAC5_ROOM_PLACES);
    char* out = G(text);

    out[0] = 0;

    /* A blank between two letters. */
    for (int i = 0; i < RAC5_ROOM_PLACES && code[i] != 0; ++i) {
        out[2 * i] = code[i];
        out[2 * i + 1] = i + 1 < RAC5_ROOM_PLACES && code[i + 1] != 0 ? ' ' : 0;
    }

    draw_text(text, MIDDLE, 65, 2.0f, GOLD);
}

/* Draws a text of the port's around `x`, on the line `bottom`. */
static void draw_own_text(enum rac5_room_own_text own, int x, int bottom, float scale) {
    GFRAME(text, OWN_TEXT_BYTES);

    rac5_room_own_text(own, rac5_room_language(), G(text), OWN_TEXT_BYTES);
    draw_text(text, x, bottom, scale, WHITE);
}

/* A player's place in the staging room. The one that is still awaited glows as a selected row does:
 * it is what the page is about. A player who is there has the calm green of "Configure Game". */
static void draw_player(int player, int here, int own) {
    const int x = player == 0 ? LEFT_HALF : RIGHT_HALF;
    const unsigned int glow = here ? THERE_COLOUR : func_L01_00DFDE38(RAC5_FRONT_GLOW);

    draw_glow(PART_HALF_GLOW + (unsigned int)player, 0, 0, glow);
    draw_disc_text(player == 0 ? RAC5_TEXT_PLAYER_1 : RAC5_TEXT_PLAYER_2, x, 172, 1.0f, WHITE);

    /* Which of the two he is. */
    if (own) {
        draw_own_text(RAC5_ROOM_OWN_YOU, x, 191, 0.8f);
    }

    draw_disc_text(here ? RAC5_TEXT_READY : RAC5_TEXT_WAITING, x, 217, 0.8f, here ? GOLD : WHITE);
}

/* The texts stand in and between the parts, by eye. */
static void draw_staging(const struct rac5_room_page* page) {
    const int own = page->room.first ? 0 : 1;
    const int other = page->room.other || page->kind == RAC5_ROOM_PAGE_STARTING;

    draw_frame(RAC5_TEXT_STAGING_ROOM);
    draw_part(PART_WIDE_BOX);
    draw_disc_text(RAC5_TEXT_PASSWORD, 64, 61, 0.8f, WHITE);
    draw_code(page->room.code);

    /* The first player passes the code on; the second has it already. */
    if (page->room.first && !other) {
        draw_own_text(RAC5_ROOM_OWN_GIVE_CODE, MIDDLE, 113, 0.9f);
    }

    draw_part(PART_HALVES);
    draw_player(0, own == 0 || other, own == 0);
    draw_player(1, own == 1 || other, own == 1);
    draw_button(3, rac5_room_disc_text(RAC5_TEXT_BACK));
}

void rac5_room_draw_names(void) {
    draw_disc_text(RAC5_TEXT_PLAYER_1, LEFT_HALF, 152, 0.7f, WHITE);
    draw_disc_text(RAC5_TEXT_PLAYER_2, RIGHT_HALF, 152, 0.7f, WHITE);
}

/* The middle of place `i` of the code. */
static int cell_x(int i) {
    return MIDDLE + CELL_STEP * i - CELL_STEP * (RAC5_ROOM_PLACES - 1) / 2;
}

int rac5_room_code_at(float x, float y) {
    const struct box join = box_of(BOX_BUTTONS[0]);

    /* The button's text, with a little around it. */
    if (x >= (float)(join.left - 4) && x < (float)(join.right + 4) && y >= (float)(join.top - 4)
        && y < (float)(join.bottom + 4)) {
        return RAC5_ROOM_AT_JOIN;
    }

    /* Above or below the cells. */
    if (y < (float)(CELL_Y - CELL_HALF) || y >= (float)(CELL_Y + CELL_HALF)) {
        return RAC5_ROOM_AT_NOTHING;
    }

    /* Each cell. */
    for (int i = 0; i < RAC5_ROOM_PLACES; ++i) {
        /* This one. */
        if (x >= (float)(cell_x(i) - CELL_HALF) && x < (float)(cell_x(i) + CELL_HALF)) {
            return i;
        }
    }

    return RAC5_ROOM_AT_NOTHING;
}

/* Draws one letter. */
static void draw_letter(char letter, int x, int bottom, float scale, unsigned int colour) {
    GFRAME(text, LETTER_BYTES);

    GREF(char, text) = letter;
    GREF(char, text + 1u) = 0;
    draw_text(text, x, bottom, scale, colour);
}

/* A place of the code, with the letters before and after it where the player is. */
static void draw_place(const struct rac5_room_code* code, int i) {
    const int x = cell_x(i);
    const char letter = code->letters[i];

    func_L01_00DFA780(PART_CELL, PART_AT, x, CELL_Y, 1.0f, 1.0f, 0.0f, WHITE, 0.0f);

    /* Up brings the one above, down the one below. */
    if (i == code->at) {
        draw_glow(PART_CELL_GLOW, x, CELL_Y, func_L01_00DFDE38(RAC5_FRONT_GLOW));
        draw_letter(rac5_room_code_near(letter, 1), x, CELL_Y - 28, 1.0f, PALE);
        draw_letter(rac5_room_code_near(letter, -1), x, CELL_Y + 37, 1.0f, PALE);
    }

    /* Nothing yet. */
    if (letter != 0) {
        draw_letter(letter, x, CELL_Y + 9, 2.0f, GOLD);
    }
}

/* "Delete" with the picture of Square: the disc's has the one of Cross. */
static void draw_delete(void) {
    GFRAME(text, 0x40u);

    snprintf(G(text), 0x40u, "\x81%s", (const char*)G(rac5_room_disc_text(RAC5_TEXT_DELETE)) + 1);
    draw_button(2, text);
}

/* While the keyboard types letters, the keys beside them do what the buttons do. The next read of
 * the pad brings the player's own keys back (key_caps.h). */
static void show_typing_keys(void) {
    static const char* const KEYS[RAC5_KEY_CAPS] = {"ENTER", "BACK\nSPACE", "ESC", NULL};

    /* On a controller the texts have their buttons. */
    if (rac5_key_labels_on()) {
        rac5_key_labels(KEYS);
    }
}

static void draw_code_page(const struct rac5_room_page* page) {
    /* Under a message nothing types. */
    if (page->message == RAC5_ROOM_MESSAGE_NONE) {
        show_typing_keys();
    }

    draw_frame(RAC5_TEXT_JOIN_GAME);
    draw_disc_text(RAC5_TEXT_ENTER_PASSWORD, MIDDLE, 72, 1.0f, WHITE);

    /* Place after place. */
    for (int i = 0; i < RAC5_ROOM_PLACES; ++i) {
        draw_place(&page->code, i);
    }

    draw_button(0, rac5_room_disc_text(RAC5_TEXT_JOIN));
    draw_delete();
    draw_button(3, rac5_room_disc_text(RAC5_TEXT_BACK));
}

void rac5_room_draw(const struct rac5_room_page* page) {
    /* Under a message the page is the one before it. */
    switch (page->kind == RAC5_ROOM_PAGE_OPENING ? page->before : page->kind) {
        case RAC5_ROOM_PAGE_CODE:
            draw_code_page(page);
            break;
        case RAC5_ROOM_PAGE_STAGING:
        case RAC5_ROOM_PAGE_STARTING:
            draw_staging(page);
            break;
        default:
            draw_choice(page);
            break;
    }

    func_L00_00FA3808();
}
