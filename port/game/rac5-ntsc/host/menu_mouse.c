/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The mouse over Size Matters' lists of menu rows (menu_mouse.h). Every list of the game, in the
 * front end, the pause menu and the vendor, is one record that one function steps and one draws
 * (seen in game code: LEVEL_01 0x0B96A8, 0x0BA460). The row under a pointer that moves becomes the
 * selected one there, with the list's own sound, as the directions do it. */
#include "menu_mouse.h"

#include <stdint.h>

#include "game_protos.h"
#include "openrac/guest.h"

/* The original (libraries.tsv). */
int func_L01_00E04A28__game(gaddr list, int pressed);

/* A list: its rows, how many, the selected one, its flags, and where they are when they scroll. */
#define LIST_ROWS 0x00u
#define LIST_COUNT 0x04u
#define LIST_SELECTED 0x08u
#define LIST_FLAGS 0x14u
#define LIST_ROW_HEIGHT 0x48u
#define LIST_TOP 0x50u
#define LIST_BOTTOM 0x54u
#define LIST_LEFT 0x58u
#define LIST_RIGHT 0x5Cu
#define LIST_SCROLLED 0x68u
#define FLAG_SCROLLS 2u
/* What the game adds to the height of a row that scrolls: its text. */
#define TEXT_HEIGHT 16

/* A row: four parts with a text and the element that says where the text is, and whether the
 * directions stop at it. */
#define ROW_PARTS 4
#define PART_BYTES 0x30u
#define PART_TEXT 0x00u
#define PART_BOX 0x08u
#define ROW_ACTIVE 0xCCu
#define ROW_VISIBLE 0xCDu
#define NO_BOX 0xFFFFFFFFu

/* The least width in which a row takes the pointer: a text is often wider than its box. */
#define LEAST_WIDTH 120
/* How far the frame of a row reaches over and under its text. */
#define FRAME 4
/* The sound of another row (seen in game code: LEVEL_01 0x0B9728). */
#define SOUND_ROW 8
/* A list that was not stepped for this many calls of the pad is not up any more. */
#define CALLS_UP 4

/* A box in 2D pixels, in the order of the game's. */
typedef struct box {
    int left, top, right, bottom;
} box;

/* The pointer, whether it moved since the last list took it, and what was under it. */
static struct {
    int inside, moved;
    float x, y;
    int under; /* in the list */
    int calls; /* since a list was stepped */
    int grid;  /* under it on a page of pictures */
} mouse = {.calls = CALLS_UP};

void rac5_menu_pointer(int inside, int moved, int clicked, float x, float y) {
    mouse.inside = inside;
    mouse.moved = inside && (mouse.moved || moved);
    mouse.x = x;
    mouse.y = y;

    /* The lists step once for each read of the pad. */
    if (mouse.calls < CALLS_UP) {
        ++mouse.calls;
    }

    mouse.grid = inside ? rac5_menu_room(moved, clicked, x, y) : RAC5_MENU_NO_LIST;

    /* A level's page of pictures. */
    if (inside && mouse.grid == RAC5_MENU_NO_LIST) {
        mouse.grid = rac5_menu_grid(moved, clicked, x, y);
    }
}

int rac5_menu_under_pointer(void) {
    /* A list lies over a page of pictures: a question. */
    return mouse.inside && mouse.calls < CALLS_UP ? mouse.under : mouse.grid;
}

/* Whether the pointer is in `b`. */
static int pointer_in(const box* b) {
    return mouse.x >= (float)b->left && mouse.x < (float)b->right && mouse.y >= (float)b->top
           && mouse.y < (float)b->bottom;
}

/* The box of the parts of a row that does not scroll. 0 when no part has one. */
static int row_box(gaddr row, box* out) {
    GFRAME(place, 4 * sizeof(int32_t));
    int found = 0;

    /* Each part with a text and a box. */
    for (gaddr part = row; part < row + ROW_PARTS * PART_BYTES; part += PART_BYTES) {
        const uint32_t element = GREF(uint32_t, part + PART_BOX);

        /* The game draws a text without one in the middle, for its own tests. */
        if (GREF(uint32_t, part + PART_TEXT) == 0 || element == 0 || element == NO_BOX
            || func_L01_00DF9A88(element, place, 0.0f) == 0) {
            continue;
        }

        const int32_t* at = &GREF(int32_t, place);

        out->left = found && out->left < at[0] ? out->left : at[0];
        out->top = found && out->top < at[1] ? out->top : at[1];
        out->right = found && out->right > at[2] ? out->right : at[2];
        out->bottom = found && out->bottom > at[3] ? out->bottom : at[3];
        found = 1;
    }

    /* The text stands on the box's lower edge. */
    if (found && out->bottom - out->top < TEXT_HEIGHT) {
        out->top = out->bottom - TEXT_HEIGHT;
    }

    out->top -= FRAME;
    out->bottom += FRAME;

    const int narrow = LEAST_WIDTH - (out->right - out->left);

    /* A little of the picture on both sides belongs to a short one. */
    if (found && narrow > 0) {
        out->left -= narrow / 2;
        out->right += narrow / 2;
    }

    return found;
}

/* The box of row `i` of a list that scrolls: below its upper edge by the rows shown before. */
static box scrolled_box(gaddr list, int i) {
    const int height = GREF(int32_t, list + LIST_ROW_HEIGHT);
    const int step = height + TEXT_HEIGHT;
    const int scrolled = GREF(int32_t, list + LIST_SCROLLED);
    const int first = step > 0 && scrolled > 0 ? scrolled / step : 0;
    const int top = GREF(int32_t, list + LIST_TOP) + height + (i - first) * step;

    return (
        box
    ){GREF(int32_t, list + LIST_LEFT), top, GREF(int32_t, list + LIST_RIGHT), top + TEXT_HEIGHT};
}

/* The row of `list` under the pointer that the directions stop at too, or -1. */
static int row_under(gaddr list) {
    const gaddr rows = GREF(gaddr, list + LIST_ROWS);
    const int scrolls = (GREF(uint32_t, list + LIST_FLAGS) & FLAG_SCROLLS) != 0;
    const int count = rows != 0 ? GREF(int32_t, list + LIST_COUNT) : 0;

    /* From the first, as the game draws them. */
    for (int i = 0; i < count; ++i) {
        const gaddr row = GREF(gaddr, rows + 4u * (uint32_t)i);
        box at = {0, 0, 0, 0};

        /* The list may end before its count. */
        if (row == 0) {
            break;
        }

        /* One that cannot be selected. */
        if (GREF(uint8_t, row + ROW_ACTIVE) == 0 || GREF(uint8_t, row + ROW_VISIBLE) == 0) {
            continue;
        }

        /* Where the row is, by the kind of its list. */
        if (scrolls) {
            at = scrolled_box(list, i);
            /* Rows above or below the part that is shown. */
            if (at.top < GREF(int32_t, list + LIST_TOP)
                || at.bottom > GREF(int32_t, list + LIST_BOTTOM)) {
                continue;
            }
        } else if (!row_box(row, &at)) {
            continue;
        }

        /* This one. */
        if (pointer_in(&at)) {
            return i;
        }
    }

    return -1;
}

/* rac5StepList, LEVEL_01 + 0x0B96A8: a list's step, with the buttons that went down. */
int func_L01_00E04A28(gaddr list, int pressed) {
    /* The player's pointer. */
    if (mouse.inside) {
        const int row = row_under(list);

        /* It moved onto another row. */
        if (mouse.moved && row >= 0 && row != GREF(int32_t, list + LIST_SELECTED)) {
            GREF(int32_t, list + LIST_SELECTED) = row;
            (void)func_L01_00E013A0(SOUND_ROW);
        }

        mouse.under = row >= 0 && row == GREF(int32_t, list + LIST_SELECTED) ? RAC5_MENU_ROW
                                                                             : RAC5_MENU_BESIDE;
        mouse.moved = 0;
        mouse.calls = 0;
    }

    return func_L01_00E04A28__game(list, pressed);
}
