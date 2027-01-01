/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The page of languages of Size Matters' PAL disc (game/rac5-ntsc/host/language_page.h): it begins
 * on the language of the last run (options.c), and the mouse selects a flag (menu_grids.c). With
 * that disc's own rac5_version.h, on made-up tables in game memory; the game's functions are
 * stand-ins. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game/rac5-ntsc/host/draw.h"
#include "game/rac5-ntsc/host/game_state.h"
#include "game/rac5-ntsc/host/language_page.h"
#include "game/rac5-ntsc/host/menu_mouse.h"
#include "game/rac5-ntsc/host/room_menu.h"
#include "game_protos.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c);                         \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

#define FRONT_STEP RAC5_FRONT_END(0x30574u)
#define LANGUAGE (RAC5_SETTINGS + 0x3Cu)
#define FRENCH 2
#define POLISH 11
#define CROATIAN 12

/* ---- The program's side ---- */

static uint8_t memory[GUEST_RAM_SIZE];
uint8_t* openrac_guest_base = memory;
gaddr openrac_guest_sp = 0x00500000u;

gaddr openrac_guest_frame(uint32_t size) {
    openrac_guest_sp -= (size + 15u) & ~15u;
    return openrac_guest_sp;
}

gaddr openrac_relocate_level_data(int from, gaddr address) {
    (void)from;
    return address;
}

int openrac_game_language = 1;
unsigned openrac_game_languages;
void (*openrac_game_on_frame)(unsigned frame);

/* The two languages that options.c remembers: the disc's number and the console's. */
static int index_kept = -1, console_kept = -1;

/* Where `key` is kept, NULL for another option. */
static int* kept(const char* key) {
    return strcmp(key, "game_language_index") == 0 ? &index_kept
           : strcmp(key, "game_language") == 0     ? &console_kept
                                                   : NULL;
}

int openrac_game_option(const char* key, int fallback) {
    const int* const at = kept(key);

    return at != NULL && *at >= 0 ? *at : fallback;
}

void openrac_game_set_option(const char* key, int value) {
    int* const at = kept(key);

    /* One of the two. */
    if (at != NULL) {
        *at = value;
    }
}

static int module_now = RAC5_MODULE_MENU;

int openrac_game_loaded_overlay(void) {
    return module_now;
}

int rac5_level_for_two(void) {
    return 0;
}

int rac5_mode(uint32_t* mode) {
    *mode = RAC5_MODE_MENU;
    return 1;
}

static int in_coop;

int rac5_coop_on(void) {
    return in_coop;
}

/* ---- The game's own functions ---- */

/* The flags are 80 by 40 pixels here, column by column from element 0x284 on. */
#define FLAG_X(column) (100 * (column))
#define FLAG_Y(row) (60 * (row))

int func_L01_00DF9A88(unsigned int element, gaddr box, float time) {
    const int32_t left = FLAG_X((int32_t)(element - 0x284u) / 4);
    const int32_t top = FLAG_Y((int32_t)(element - 0x284u) % 4);
    const int32_t at[4] = {left, top, left + 80, top + 40};

    (void)time;
    memcpy(G(box), at, sizeof at);

    return 1;
}

static int sounds;

int func_L01_00E013A0(int sound) {
    sounds += sound == 8;
    return 0;
}

void func_L01_00E1E520(void) {}

void func_L01_00E0CAA0(void) {}

void func_L01_00DFDF60(gaddr glow) {
    (void)glow;
}

/* New settings have the first language. */
void func_L01_00D72448__game(gaddr settings, int anew) {
    if (GREF(uint8_t, settings + RAC5_SETTINGS_MADE) == 0 || anew) {
        GREF(int32_t, LANGUAGE) = 0;
        GREF(uint8_t, settings + RAC5_SETTINGS_MADE) = 1;
    }
}

/* ---- The tests ---- */

/* The page as the disc has it: thirteen languages, column by column, the last in a row of its own. */
static void make_page(void) {
    for (int cell = 0; cell < RAC5_LANGUAGE_SIDE * RAC5_LANGUAGE_SIDE; ++cell) {
        const int column = cell % RAC5_LANGUAGE_SIDE, row = cell / RAC5_LANGUAGE_SIDE;
        const int there = row < 3 || column == 0;

        GREF(int32_t, RAC5_LANGUAGE_FLAG(cell)) = there;
        GREF(int32_t, RAC5_LANGUAGE_AT(cell)) = row < 3 ? 3 * column + row : there ? CROATIAN : 0;
    }

    GREF(int32_t, FRONT_STEP) = 4;
}

/* Whether the page has the cell `column`, `row` selected. */
static int selected(int column, int row) {
    return GREF(int32_t, RAC5_LANGUAGE_COLUMN) == column && GREF(int32_t, RAC5_LANGUAGE_ROW) == row;
}

/* What is under the pointer in the middle of the flag `column`, `row`. */
static int point(int moved, int clicked, int column, int row) {
    return rac5_menu_grid(
        moved, clicked, (float)FLAG_X(column) + 40.0f, (float)FLAG_Y(row) + 20.0f
    );
}

static void mouse(void) {
    /* A pointer that moves onto another flag selects it, with the directions' sound, and the page is
     * shown in that language soon. */
    CHECK(point(1, 0, 3, 2) == RAC5_MENU_ROW && selected(3, 2) && sounds == 1);
    CHECK(GREF(int32_t, RAC5_LANGUAGE_SOON) == 20);
    /* It is the selected one from then on. */
    CHECK(point(0, 1, 3, 2) == RAC5_MENU_ROW && sounds == 1);
    /* At rest it leaves the selection to the directions, but a click takes the flag. */
    CHECK(point(0, 0, 1, 1) == RAC5_MENU_BESIDE && selected(3, 2));
    CHECK(point(0, 1, 1, 1) == RAC5_MENU_ROW && selected(1, 1));
    /* No flag, and between two of them. */
    CHECK(point(1, 1, 1, 3) == RAC5_MENU_BESIDE && selected(1, 1));
    CHECK(rac5_menu_grid(1, 1, 90.0f, 50.0f) == RAC5_MENU_BESIDE && selected(1, 1));
    CHECK(point(1, 0, 0, 3) == RAC5_MENU_ROW && selected(0, 3));

    /* Another step of the front end, and another module, have no such page. */
    GREF(int32_t, FRONT_STEP) = 12;
    CHECK(point(1, 1, 0, 0) == RAC5_MENU_NO_LIST && selected(0, 3));
    GREF(int32_t, FRONT_STEP) = 4;
    module_now = 1;
    CHECK(point(1, 1, 0, 0) == RAC5_MENU_NO_LIST && selected(0, 3));
    module_now = RAC5_MODULE_MENU;
}

static void remembered(void) {
    rac5_options_install();
    /* The game asks for the language itself: the port's menu has no row for it. */
    CHECK(openrac_game_languages == 0);

    /* The first run begins with English. */
    func_L01_00D72448(RAC5_SETTINGS, 0);
    CHECK(selected(0, 0) && GREF(int32_t, LANGUAGE) == 0);

    /* The player takes French, which the port's own texts have as the console's number. */
    GREF(int32_t, LANGUAGE) = FRENCH;
    openrac_game_on_frame(0);
    CHECK(index_kept == FRENCH && console_kept == 2 && openrac_game_language == 2);

    /* Polish is none of the console's: English there. */
    GREF(int32_t, LANGUAGE) = POLISH;
    openrac_game_on_frame(0);
    CHECK(index_kept == POLISH && console_kept == 1 && openrac_game_language == 1);

    /* The next run begins on it, and so does the title after a level, whose page is a new one. */
    func_L01_00D72448(RAC5_SETTINGS, 1);
    CHECK(selected(3, 2) && GREF(int32_t, LANGUAGE) == POLISH);
    GREF(int32_t, RAC5_LANGUAGE_COLUMN) = GREF(int32_t, RAC5_LANGUAGE_ROW) = 0;
    func_L01_00D72448(RAC5_SETTINGS, 0);
    CHECK(selected(3, 2));

    /* Over a network both computers have the game's own, and nothing of it is kept. */
    in_coop = 1;
    GREF(int32_t, RAC5_LANGUAGE_COLUMN) = GREF(int32_t, RAC5_LANGUAGE_ROW) = 0;
    func_L01_00D72448(RAC5_SETTINGS, 1);
    openrac_game_on_frame(0);
    CHECK(selected(0, 0) && GREF(int32_t, LANGUAGE) == 0 && index_kept == POLISH);
}

int main(void) {
    make_page();
    mouse();
    remembered();
    puts("rac5's page of languages: all passed");

    return 0;
}
