/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The mouse over the pause menu's pages of pictures (menu_mouse.h): the weapons, the Quick Select
 * and the gadgets. Each page has a grid of cells, a row and a column that the directions change,
 * and an element of the screen for each picture (seen in game code: LEVEL_01 0x0D3260, 0x0C17E0,
 * 0x0CB350, and what draws them: 0x0D35D8, 0x0C1AA8, 0x0CB688). The cell under a pointer that moves
 * becomes the selected one, with the sound and the rest that the directions do. PAL's front end has
 * one such page too, with the languages. */
#include <stddef.h>

#include "draw.h"
#include "game_protos.h"
#include "game_state.h"
#include "language_page.h"
#include "menu_mouse.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "room_menu.h"

/* A page: its number, the element of its first picture, its columns and cells, the variables of the
 * selected row and column, the one that says that a text lies over the grid (0: none), what is
 * done for another cell, and the glow that begins again there (0: none). */
typedef struct grid {
    int page;
    unsigned int element;
    int columns, cells;
    uint32_t row, column, covered;
    void (*changed)(void);
    uint32_t glow;
} grid;

static const grid grids[] = {
    {RAC5_PAGE_WEAPONS,
     0x2D5u,
     5,
     13,
     RAC5_AT(01, 0x002049A8u),
     RAC5_AT(01, 0x002049A4u),
     RAC5_AT(01, 0x002049B8u),
     func_L01_00E1E520,
     RAC5_AT(01, 0x002049C8u)},
    {RAC5_PAGE_GADGETS,
     0x1D8u,
     4,
     8,
     RAC5_AT(01, 0x001FEE5Cu),
     RAC5_AT(01, 0x001FEE58u),
     RAC5_AT(01, 0x001FEE6Cu),
     func_L01_00E0CAA0,
     0},
    {RAC5_PAGE_QUICK_SLOTS,
     0x23Bu,
     6,
     17,
     RAC5_AT(01, 0x00201608u),
     RAC5_AT(01, 0x00201604u),
     0,
     NULL,
     0},
};
#define GRIDS (sizeof grids / sizeof grids[0])

/* The Quick Select's eight slots beside its items, and the one that is filled next. */
#define SLOTS 8
#define SLOT_ELEMENT 0x24Du
#define SLOT_ELEMENTS 3u
#define SLOT RAC5_LEVEL_DATA(0x00201614u)
/* The sound of another cell. */
#define SOUND_CELL 8

/* How far the frame of a cell reaches around its picture. */
#define FRAME 5.0f

/* Whether the cell with the picture `element` of the screen has the pixel `x`, `y`. */
static int element_has(unsigned int element, float x, float y) {
    GFRAME(place, 4 * sizeof(int32_t));

    /* One that is not there. */
    if (func_L01_00DF9A88(element, place, 0.0f) == 0) {
        return 0;
    }

    const int32_t* at = &GREF(int32_t, place);

    return x >= (float)at[0] - FRAME && y >= (float)at[1] - FRAME && x < (float)at[2] + FRAME
           && y < (float)at[3] + FRAME;
}

/* The grid of the page that is up, NULL for none. */
static const grid* grid_up(void) {
    uint32_t mode = RAC5_MODE_STARTING;

    /* The pages belong to the pause mode of the levels for one player. */
    if (!rac5_mode(&mode) || mode != RAC5_MODE_PAUSE || rac5_level_for_two()) {
        return NULL;
    }

    /* The one of this page, unless a text lies over it. */
    for (size_t i = 0; i < GRIDS; ++i) {
        /* Its grid. */
        if (GREF(int32_t, RAC5_MENU_PAGE) == grids[i].page) {
            const uint32_t covered = grids[i].covered;

            return covered != 0 && GREF(uint8_t, RAC5_LEVEL_DATA_AT(covered)) != 0 ? NULL
                                                                                   : &grids[i];
        }
    }

    return NULL;
}

/* Selects cell `cell` of `g`, as the directions do. */
static void select_cell(const grid* g, int cell) {
    GREF(int32_t, RAC5_LEVEL_DATA_AT(g->row)) = cell / g->columns;
    GREF(int32_t, RAC5_LEVEL_DATA_AT(g->column)) = cell % g->columns;
    (void)func_L01_00E013A0(SOUND_CELL);

    /* The text of the item begins again. */
    if (g->changed != NULL) {
        g->changed();
    }

    /* So does its glow. */
    if (g->glow != 0) {
        func_L01_00DFDF60(RAC5_LEVEL_DATA_AT(g->glow));
    }
}

/* The slot under the pointer beside the items, or -1. */
static int slot_at(float x, float y) {
    /* All eight. */
    for (unsigned int i = 0; i < SLOTS; ++i) {
        /* It is there. */
        if (element_has(SLOT_ELEMENT + SLOT_ELEMENTS * i, x, y)) {
            return (int)i;
        }
    }

    return -1;
}

#if RAC5_LANGUAGE_PAGE

/* The front end's step while its page of languages is up, and the element of the first flag: the
 * others follow column by column (seen in game code: FRONTEND 0x015608 of PAL). */
#define FRONT_STEP RAC5_FRONT_END(0x30574u)
#define STEP_LANGUAGES 4
#define FLAG_ELEMENT 0x284u
/* The steps after which the page is shown in the language of another flag. */
#define FLAG_STEPS 20

/* The pointer on the page of languages: what is under it. */
static int languages(int moved, int clicked, float x, float y) {
    /* It is not up. */
    if (openrac_game_loaded_overlay() != RAC5_MODULE_MENU
        || GREF(int32_t, FRONT_STEP) != STEP_LANGUAGES) {
        return RAC5_MENU_NO_LIST;
    }

    /* Each flag. */
    for (int cell = 0; cell < RAC5_LANGUAGE_SIDE * RAC5_LANGUAGE_SIDE; ++cell) {
        const int column = cell % RAC5_LANGUAGE_SIDE;
        const int row = cell / RAC5_LANGUAGE_SIDE;
        const unsigned int element = (unsigned int)(column * RAC5_LANGUAGE_SIDE + row);

        /* None, or not this one. */
        if (GREF(int32_t, RAC5_LANGUAGE_FLAG(cell)) == 0
            || !element_has(FLAG_ELEMENT + element, x, y)) {
            continue;
        }

        const int selected = column == GREF(int32_t, RAC5_LANGUAGE_COLUMN)
                             && row == GREF(int32_t, RAC5_LANGUAGE_ROW);

        /* Another one. */
        if (!selected && (moved || clicked)) {
            GREF(int32_t, RAC5_LANGUAGE_COLUMN) = column;
            GREF(int32_t, RAC5_LANGUAGE_ROW) = row;
            GREF(int32_t, RAC5_LANGUAGE_SOON) = FLAG_STEPS;
            (void)func_L01_00E013A0(SOUND_CELL);
            return RAC5_MENU_ROW;
        }

        return selected ? RAC5_MENU_ROW : RAC5_MENU_BESIDE;
    }

    return RAC5_MENU_BESIDE;
}

#endif

int rac5_menu_grid(int moved, int clicked, float x, float y) {
#if RAC5_LANGUAGE_PAGE
    const int flag = languages(moved, clicked, x, y);

    /* That page is up. */
    if (flag != RAC5_MENU_NO_LIST) {
        return flag;
    }

#endif

    const grid* g = grid_up();

    /* Another page, or none. */
    if (g == NULL) {
        return RAC5_MENU_NO_LIST;
    }

    /* Each cell; the last row is shorter. */
    for (int cell = 0; cell < g->cells; ++cell) {
        /* Not this one. */
        if (!element_has(g->element + (unsigned int)cell, x, y)) {
            continue;
        }

        const int selected = GREF(int32_t, RAC5_LEVEL_DATA_AT(g->row)) * g->columns
                             + GREF(int32_t, RAC5_LEVEL_DATA_AT(g->column));

        /* Another one. */
        if (cell != selected && (moved || clicked)) {
            select_cell(g, cell);
            return RAC5_MENU_ROW;
        }

        return cell == selected ? RAC5_MENU_ROW : RAC5_MENU_BESIDE;
    }

    const int slot = g->page == RAC5_PAGE_QUICK_SLOTS && clicked ? slot_at(x, y) : -1;

    /* A click on a slot: the next item goes there. */
    if (slot >= 0) {
        GREF(int32_t, SLOT) = slot;
        (void)func_L01_00E013A0(SOUND_CELL);
    }

    return RAC5_MENU_BESIDE;
}
