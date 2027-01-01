/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Size Matters' HUD in a picture wider than 4:3: with the player's "HUD: Edges" what is at a side of
 * the game's picture goes out to that side of the window's.
 *
 * Every part of the HUD loads the matrix of its 2D first, moved by the part's own offset
 * (LEVEL_01:0x0A8E80 with HUDOFFSET_GetOffset's answer). Menus, messages of the game itself and the
 * fades load it without one (seen in game code). So what follows a load with an offset is one part,
 * until the next load. The other parts have no offset and are marked by their own functions.
 *
 * The bars over the enemies are at places that the game has projected itself, in pixels of the whole
 * picture (wide_view.c), while its 2D keeps its shape in the middle. They are moved to where they belong. */
#include "hud.h"

#include "coop_view.h"
#include "draw.h"
#include "library.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

/* The originals (libraries.tsv). */
void func_L01_00DF4200__game(int player, gaddr offset);
void func_L16_00F228C0__game(int player, gaddr offset);
void func_L01_00DFC310__game(void);
void func_L01_00DFCB98__game(void);
void func_L01_00DFDFD0__game(int bar);
void func_L01_00DFFD60__game(int player);
void func_L01_00E00A40__game(int player);
void func_L01_00E01068__game(int player);
void func_L16_00F30090__game(int player);
void func_L01_00E01598__game(void);
void func_L16_00FA7760__game(void);
void func_L16_00FA7C00__game(void);
void func_L16_00FA8100__game(void);
void func_L16_00FA8360__game(void);

/* What the game may draw. */
enum {
    PART_NONE,  /* nothing of the HUD */
    PART_HUD,   /* a part that keeps together */
    PART_SIDES, /* two parts drawn as one, for the left and for the right of the screen */
    PART_SCOPE, /* the scope's frame: a piece for each side of the picture, whatever the setting */
    PART_WORLD  /* something over a thing in the world */
};

/* Which of them it draws now. */
static int s_part;

/* Far more parts than one picture has. */
#define MOST_LINES 0xFFFFFu

/* A number for each part in turn, by which its items keep together. */
static uint32_t s_line;

/* The display list that the part was drawn into: a part ends with its picture at the latest. */
static gaddr s_list;

/* The function that runs draws a part whose matrix has no offset. */
static int s_marked;

/* How far to the right a part over a thing in the world is moved, in the picture's pixels. */
static float s_shift;

/* The bars over the enemies (LEVEL_01:0x327A18): where the middle of each is, in the 480 pixels that
 * the game's 2D has across. */
#define BARS RAC5_LEVEL_DATA(0x00327A18u)
#define BAR_BYTES 0x20u
#define BAR_MIDDLE 0x18u

/* Notes that what is drawn next is a part of the HUD, or nothing of it. */
static void begin_part(int part) {
    s_part = part;
    s_list = GREF(gaddr, RAC5_CURRENT_LIST);
    /* Never 0, which stands for no part, and small enough to be doubled. */
    s_line = s_line % MOST_LINES + 1;
}

/* Whatever is drawn with the matrices loaded from here on is `part`, up to unmark. */
static void mark(int part) {
    s_marked = part;
}

/* Ends that, and the part. */
static void unmark(void) {
    s_marked = PART_NONE;
    s_part = PART_NONE;
}

/* How far the picture goes past the game's at each side, in the picture's pixels. */
static float gained_side(void) {
    return 0.5f * RAC5_SCREEN_WIDTH * (openrac_game_picture_wider() - 1.0f);
}

/* The number that `item` shares with what it keeps together with, 0 for nothing but what it touches. */
static uint32_t line_of(const openrac_game_ui_item* item) {
    /* The scope's pieces are apart from each other on purpose. */
    if (s_part == PART_SCOPE) {
        return 0;
    }

    return 2 * s_line + (s_part == PART_SIDES && item->x[0] >= RAC5_SCREEN_WIDTH / 2.0f ? 1u : 0u);
}

void rac5_hud_place(openrac_game_ui_item* item) {
    /* Menus, films and effects keep their place. */
    if (s_part == PART_NONE || s_list != GREF(gaddr, RAC5_CURRENT_LIST)) {
        return;
    }

    /* Out of the middle by as much as the picture is wider. */
    if (s_part == PART_WORLD) {
        for (int i = 0; i < 4; ++i) {
            item->x[i] += s_shift;
        }

        return;
    }

    /* One placement; its elements go out by where their middles are. */
    item->place = 1;
    item->side = s_part == PART_SCOPE ? gained_side() : (float)openrac_game_hud_side();
    item->line = line_of(item);
}

/* The 2D matrix of player `player`, moved by the two numbers at `offset` (0: not moved). */
void func_L01_00DF4200(int player, gaddr offset) {
    begin_part(s_marked != PART_NONE ? s_marked : offset != 0 ? PART_HUD : PART_NONE);
    func_L01_00DF4200__game(player, offset);
}

/* The copy of the levels for two players. */
void func_L16_00F228C0(int player, gaddr offset) {
    /* A player at a computer of his own sees his part on the whole picture. */
    rac5_coop_view_part(player);
    begin_part(s_marked != PART_NONE ? s_marked : offset != 0 ? PART_HUD : PART_NONE);
    func_L16_00F228C0__game(player, offset);
}

/* The gauge that blinks when it is full (LEVEL_01:0x0B1818), drawn with the matrix that is loaded. */
void func_L01_00DFCB98(void) {
    begin_part(PART_HUD);
    func_L01_00DFCB98__game();
    s_part = PART_NONE;
}

/* One of the bars over the enemies (LEVEL_01:0x0B2C50), drawn with the matrix that is loaded. */
void func_L01_00DFDFD0(int bar) {
    const float middle = (float)GREF(int, BARS + (gaddr)bar * BAR_BYTES + BAR_MIDDLE);
    /* The game's 2D has its middle where the picture has it. */
    const float across = middle * rac5_draw.screen[0][0] + rac5_draw.screen[3][0] - 2048.0f;

    begin_part(PART_WORLD);
    s_shift = across * (openrac_game_picture_wider() - 1.0f);
    func_L01_00DFDFD0__game(bar);
    s_part = PART_NONE;
}

/* A race's map, place and speed (LEVEL_01:0x0B0F90), drawn with the matrix that is loaded. */
void func_L01_00DFC310(void) {
    begin_part(PART_SIDES);
    func_L01_00DFC310__game();
    s_part = PART_NONE;
}

/* The gauge at the right edge (LEVEL_01:0x0B49E0). */
void func_L01_00DFFD60(int player) {
    mark(PART_HUD);
    func_L01_00DFFD60__game(player);
    unmark();
}

/* The radar (LEVEL_01:0x0B56C0). */
void func_L01_00E00A40(int player) {
    mark(PART_HUD);
    func_L01_00E00A40__game(player);
    unmark();
}

/* The overlay of a weapon's scope (LEVEL_01:0x0B5CE8). */
void func_L01_00E01068(int player) {
    mark(PART_SCOPE);
    func_L01_00E01068__game(player);
    unmark();
}

/* The copy of the levels for two players (LEVEL_16:0x0A4D10). */
void func_L16_00F30090(int player) {
    mark(PART_SCOPE);
    func_L16_00F30090__game(player);
    unmark();
}

/* The clock (LEVEL_01:0x0B6218). */
void func_L01_00E01598(void) {
    mark(PART_HUD);
    func_L01_00E01598__game();
    unmark();
}

/* A match's gauge (LEVEL_16:0x11C3E0). */
void func_L16_00FA7760(void) {
    mark(PART_HUD);
    func_L16_00FA7760__game();
    unmark();
}

/* A match's gauge of two halves (LEVEL_16:0x11C880). */
void func_L16_00FA7C00(void) {
    mark(PART_HUD);
    func_L16_00FA7C00__game();
    unmark();
}

/* A match's counter beside its picture (LEVEL_16:0x11CD80). */
void func_L16_00FA8100(void) {
    mark(PART_HUD);
    func_L16_00FA8100__game();
    unmark();
}

/* A match's state of the player (LEVEL_16:0x11CFE0). */
void func_L16_00FA8360(void) {
    mark(PART_HUD);
    func_L16_00FA8360__game();
    unmark();
}
