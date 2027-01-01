/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Size Matters' match between two computers: where a part of the HUD of one of the two views goes on the
 * whole picture (host/coop_view.c). */
#include <stdio.h>

#include "game/rac5-ntsc/host/coop.h"
#include "game/rac5-ntsc/host/coop_view.h"
#include "openrac/game_host.h"

/* The height of a view, of the two that the game draws. */
#define VIEW_HEIGHT 208.0f

static int failures;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                        \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

/* What the stand-ins below answer. */
static int s_player;
static int s_level;

int rac5_coop_on(void) {
    return 1;
}

int rac5_coop_own(void) {
    return s_player;
}

int openrac_game_loaded_overlay(void) {
    return s_level;
}

/* A message of the view that begins at line `view`: 20 lines high at line `line`, cut to its box. */
static openrac_game_ui_item message(float view, float line) {
    openrac_game_ui_item item = {0};

    item.flags = OPENRAC_UI_CLIP;
    item.y[0] = item.y[1] = view + line;
    item.y[2] = item.y[3] = view + line + 20.0f;
    item.clip[1] = view + line - 4.0f;
    item.clip[3] = view + line + 24.0f;

    return item;
}

/* The player's own part `at` a line of his view is shown at `shown`, with what it is cut to. */
static void check_shown(int player, float at, float shown) {
    openrac_game_ui_item item = message((float)player * VIEW_HEIGHT, at);

    s_player = player;
    rac5_coop_view_part(player);
    CHECK(rac5_coop_view_item(&item) == 1);
    CHECK(item.y[0] == shown);
    CHECK(item.y[3] == shown + 20.0f);
    CHECK(item.clip[1] == shown - 4.0f);
    CHECK(item.clip[3] == shown + 24.0f);
}

int main(void) {
    openrac_game_ui_item item = message(0.0f, 180.0f);

    s_level = 17;

    /* What is at the top of a view is at the top of the picture, the rest at its bottom. */
    check_shown(0, 10.0f, 10.0f);
    check_shown(0, 180.0f, 180.0f + VIEW_HEIGHT);
    check_shown(1, 10.0f, 10.0f);
    check_shown(1, 180.0f, 180.0f + VIEW_HEIGHT);

    /* The other player's is not shown. */
    rac5_coop_view_part(0);
    CHECK(rac5_coop_view_item(&item) == 0);

    /* What is for both stays where it is, and all of it in the menu before the match. */
    rac5_coop_view_part(2);
    CHECK(rac5_coop_view_item(&item) == 1);
    s_level = 20;
    rac5_coop_view_part(0);
    CHECK(rac5_coop_view_item(&item) == 1);
    CHECK(item.y[0] == 180.0f && item.clip[1] == 176.0f);

    return failures != 0;
}
