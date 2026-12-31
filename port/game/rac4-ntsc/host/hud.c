/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked's HUD in a picture wider than the game's, as Up Your Arsenal's (rac3-pal/host/hud.c,
 * func_L01_00478B10 and draw_element) and Going Commando's: with "HUD: Edges" the parts that stand in
 * the screen's corners go out to the picture's sides; nothing is written into the game's elements.
 *
 * Which way a part goes is decided here, once for a whole element (openrac_ui_place_whole), by its
 * slot in the interface's page. The layer's own rule (openrac_ui_place_begin) asks each group of
 * overlapping quads for its middle, and one message is no such group: its box is in slot 0x13 and its
 * text in slot 0x16, whose words touch nothing. With that rule on the text's slot, "Use" and "Left." of
 * the help "Use Right (stick) to look Left." went to the picture's sides, out of the box.
 *
 * One page holds everything, in 0x23 slots (+0x58):
 *   0x05 the bolts, and the arena's and the vehicles' counters       right (between views: middle)
 *   0x06 the directional pad                                         left
 *   0x07 the radar, and the map it opens into                        right, the open map middle
 *   0x08 the health, the experience, a vehicle's health              middle (in a quarter of the
 *                                                                    screen: right)
 *   0x0A the meter                                                   right (between views: middle)
 *   0x0B the weapon in hand and the quick select                     left
 *   0x0D a mission's title: bars over the text from the screen's     to both sides (title_part)
 *        left edge, and below from its right one
 *   0x0F, 0x11 the pause menu's pages, vendor                        middle
 *   0x0C a challenge's results: its groups wait beside the screen    middle; from as far beside the
 *        and slide in                                                picture as beside the screen
 *   0x0E, 0x15 the windows' panels and the selected row's frame      middle, with the pages
 *   0x12, 0x14 the list and the question over the game               middle
 *   0x13 the messages' box                                           middle, with their text
 *   0x16 the messages: help, prompts, subtitles                      middle; its parts at an edge
 *                                                                    (speakers, score) go to it
 *   0x17 made empty; the other slots are not used                    middle
 *
 * In a split screen each player's page is drawn in his view, and its parts go to the view's edges
 * (split_view, below).
 */
#include <math.h>

#include "coop.h"
#include "draw_state.h"
#include "mp_chat.h"
#include "openrac/frame.h"
#include "openrac/game_host.h"
#include "openrac/ui.h"
#include "views.h"

/* The interface's pages, one a player and the one over them all, and whose is the current. */
#define INTERFACE_PAGES 0x0022203Cu
#define CURRENT_PLAYER 0x14u
#define EVERY_PLAYER 4
/* The maps' records, one a player: how far the radar has opened into the map, 0 to 1. */
#define MAPS 0x00308B80u
#define MAP_BYTES 0x170u
#define MAP_OPEN 0x10u
/* How the screen is split: 0 one view, 1 two, 2 three, 3 four. */
#define SPLIT_SCREEN 0x0021EDC8u

#define PAGE_SLOTS 0x58u
#define SLOTS 0x23u
/* An element's place across, in parts of the screen. */
#define ELEMENT_X 0x14u
#define ELEMENT_Y 0x18u

/* Half the height of the score's bar between the views, with some room, in the game's pixels. */
#define SCORE_BAR_HALF 14.0f

/* Half the health bar's width in co-op, where the column of weapons ends, and how high the corners are
 * with the weapon's name. */
#define HEALTH_HALF 107.0f
#define WEAPONS_RIGHT 58.0f
#define CORNER_HEIGHT 50.0f
/* In a quarter the weapon's name ends over the bar's left part and he aims just below it: between them. */
#define QUARTER_LOWER 3.0f
/* A prompt or a help text stands at 0.2 of a player's page, just under co-op's bar. In a quarter the bar comes
 * down over it, so it goes under the bar again. What stands from 0.34 on (the clock of a hero who is down, the
 * second line) is free of both. */
#define PROMPT_LOWER 34.0f
#define PROMPT_ABOVE 0.3f

/* The slots of the parts that leave the middle (func_00505B70's first argument at each part's
 * set-up). */
enum {
    SLOT_COUNTERS = 0x05, /* the bolts, and the arena's and the vehicles' counters */
    SLOT_DPAD = 0x06,
    SLOT_RADAR = 0x07,
    SLOT_HEALTH = 0x08, /* with the experience and a vehicle's health */
    SLOT_METER = 0x0A,
    SLOT_QUICK_SELECT = 0x0B, /* with the weapon in hand and its ammunition */
    SLOT_RESULTS = 0x0C,
    SLOT_TITLE = 0x0D, /* a mission's name and task, as it begins */
    SLOT_BOX = 0x13,   /* the messages' */
    SLOT_MESSAGES = 0x16
};

/* Which way an element goes: -1 to the left edge, 1 to the right one. */
#define LEFT (-1.0f)
#define MIDDLE 0.0f
#define RIGHT 1.0f

/* The messages' parts that belong to an edge begin this near to it: the speakers' icons at 0.04 to
 * 0.055 and the score's lines at 0.97; its count stands left of the most, by that one's width: at about
 * 0.79 beside "/48750". The rest stands at 0.25 to 0.555. */
#define NEAR_LEFT 0.2f
#define NEAR_RIGHT 0.65f

void func_005002A8__game(gaddr page);
void func_0050C2B0__game(gaddr element, gaddr rect, int arg, float opacity);

void func_L00_005940A0__game(void);
/* The view layout of player `player`, and a layout's place on the screen. */
int func_00448A68(int player);
gaddr func_00448A20(int layout);
/* A player's HUD layout (views.c); 4 is that of a quarter of the screen. */
int func_00497810(unsigned player);
#define LAYOUT_QUARTER 4

/* The page being drawn, 0 for none. */
static gaddr s_page;
/* The split screen's own frame is being drawn. */
static int s_frame;
/* The slot whose parts are drawn next, each an element of its own (the messages, the results, the
 * title), 0 for none. */
static int s_parts_of;

/* The slot of the page being drawn that holds `element`, -1 for a part of one. */
static int slot_of(gaddr element) {
    for (unsigned i = 0; s_page != 0 && i < SLOTS; ++i) {
        if (GREF(gaddr, s_page + PAGE_SLOTS + 4u * i) == element) {
            return (int)i;
        }
    }

    return -1;
}

/* The player whose page is being drawn, EVERY_PLAYER for the one over all views. */
static int page_player(void) {
    const gaddr manager = RAC4_WORD(gaddr, INTERFACE_PAGES);

    return manager != 0 ? GREF(int32_t, manager + CURRENT_PLAYER) : EVERY_PLAYER;
}

int rac4_picture_beside(void) {
    int width, height;

    rac4_screen_size(&width, &height);

    const float out = 0.5f * (float)width * (openrac_game_picture_wider() - 1.0f);

    return out > 0.0f ? (int)out : 0;
}

/* Which way the element in `slot` goes. */
static float slot_toward(int slot) {
    const int player = page_player();
    const int shared = player < 0 || player >= EVERY_PLAYER;

    switch (slot) {
        case SLOT_COUNTERS:
        case SLOT_METER:
            /* Between two or more views these are bars across the screen, from 0.0 to 1.0. Online co-op
             * has as many heroes, but each player the whole picture, and with it their usual shape. */
            return shared && RAC4_WORD(int32_t, SPLIT_SCREEN) != 0 && !rac4_coop_on() ? MIDDLE
                                                                                      : RIGHT;

        case SLOT_RADAR: {
            /* The radar grows into the map, which stands at 0.29 to 0.95 with its texts: it comes in from
         * the edge as it opens. */
            const float open =
                shared ? 0.0f : RAC4_WORD(float, MAPS + MAP_BYTES * (gaddr)player + MAP_OPEN);

            return RIGHT * (1.0f - (open < 0.0f ? 0.0f : open > 1.0f ? 1.0f : open));
        }

        case SLOT_HEALTH:
            /* In a quarter's layout it is the right corner's, from where the weapon's line ends. */
            return !shared && func_00497810((unsigned)player) == LAYOUT_QUARTER ? RIGHT : MIDDLE;

        case SLOT_DPAD:
        case SLOT_QUICK_SELECT:
            return LEFT;

        default:
            return MIDDLE;
    }
}

/* The view of the player whose page is drawn in a split screen, as rac3_split_part gives the HUD's
 * (rac3-pal/host/mp_maps.c). The game lays the page out in its view's part of a 4:3 screen; in a wider
 * picture each view is as much wider as the picture is, about its middle, and the HUD's parts go out
 * to the view's own edges. 0 outside a split screen, and for the page over all views. */
static int split_view(openrac_ui_split_view* view) {
    rac4_hud_beside beside;

    if (page_player() < EVERY_PLAYER && rac4_beside_hud(&beside)) {
        *view = beside.view;
        return 1;
    }

    const int player = page_player();
    const float wider = openrac_game_picture_wider();

    if (RAC4_WORD(int32_t, SPLIT_SCREEN) == 0 || player < 0 || player >= EVERY_PLAYER
        || wider <= 1.001f) {
        return 0;
    }

    /* The view's place, in parts of the screen: left, right, top, bottom. */
    const gaddr place = func_00448A20(func_00448A68(player));
    int width, height;

    rac4_screen_size(&width, &height);

    const float w = (float)width, h = (float)height;
    const float left = GREF(float, place) * w, right = GREF(float, place + 4u) * w;
    const float bottom = GREF(float, place + 12u) * h;

    *view = (openrac_ui_split_view){
        .rect =
            {0.5f * w + (left - 0.5f * w) * wider,
             GREF(float, place + 8u) * h,
             0.5f * w + (right - 0.5f * w) * wider,
             bottom},
        .canvas = {left, GREF(float, place + 8u) * h, right, bottom},
        .scale = 1.0f,
        /* The way out for a view's share of the picture. The player's setting is in what moves. */
        .side = (float)rac4_picture_beside() * (right - left) / w,
    };

    return 1;
}

/* What an element that is moved belongs to. */
enum {
    OF_A_VIEW = 1,
    OF_ALL_VIEWS
};

/* With two views side by side, where the parts go that stand at the foot of a view or between two lying
 * ones: the radar to the foot of its view, the score's bar to that of the screen, below the radar. `view`
 * is what holds without, `moved` what the element is drawn with. `prompt` is set for a message's part under the
 * health bar. Returns 0 for one that stays. */
static int beside_place(int slot, int prompt, openrac_ui_split_view* view, openrac_ui_split_view* moved) {
    const int player = page_player();
    rac4_hud_beside beside;

    if (player < EVERY_PLAYER && rac4_beside_hud(&beside)) {
        const float* rect = beside.view.rect;
        const float below = rect[3] - rect[1], across = rect[2] - rect[0];
        float right = 0.0f, down = 0.0f;

        /* Scaling is about the centre. Keep the upper row against the top and
         * the radar against the bottom. An opening map still grows to the centre. */
        const float inset = beside.quarter ? below * (1.0f - beside.view.scale) * 0.5f : 0.0f;
        if (slot == SLOT_RADAR) {
            down = beside.quarter ? inset * slot_toward(slot) : below - 2.0f * SCORE_BAR_HALF;
        } else if (slot == SLOT_HEALTH && beside.narrow) {
            /* Under the corners, in the view's middle as in co-op's own, or as near to it as the weapons on
             * the left let it. */
            right = fmaxf(0.0f, (WEAPONS_RIGHT + HEALTH_HALF) * beside.view.scale - 0.5f * across);
            down = (CORNER_HEIGHT + (beside.quarter ? QUARTER_LOWER : 0.0f)) * beside.view.scale - inset;
        } else if (prompt && beside.quarter) {
            down = (beside.narrow ? PROMPT_LOWER * beside.view.scale : 0.0f) - inset;
        } else if (beside.quarter && (slot == SLOT_COUNTERS || slot == SLOT_QUICK_SELECT
                                     || slot == SLOT_HEALTH || slot == SLOT_METER)) {
            down = -inset;
        } else if (beside.quarter && slot == SLOT_DPAD) {
            down = inset;
        } else {
            return 0;
        }

        *view = *moved = beside.view;
        if (beside.quarter) {
            /* Move the canvas inside the view: a bar outside one
             * player's view must not become visible in the next view. */
            for (int i = 0; i < 4; i += 2) {
                moved->canvas[i] -= right / moved->scale;
                moved->canvas[i + 1] -= down / moved->scale;
            }
            /* A narrow view puts health on a second row. Clip that row at
             * its own top so bars hidden above the canvas stay hidden. */
            if (slot == SLOT_HEALTH && beside.narrow) {
                const float row = down + inset;
                moved->rect[1] += row;
                moved->canvas[1] += row / moved->scale;
            }
            return OF_A_VIEW;
        }
        moved->rect[0] += right;
        moved->rect[2] += right;
        moved->rect[1] += down;
        moved->rect[3] += down;
        return OF_A_VIEW;
    }

    if ((slot == SLOT_COUNTERS || slot == SLOT_METER) && rac4_views_beside()
        && (player < 0 || player >= EVERY_PLAYER)) {
        int width, height;

        rac4_screen_size(&width, &height);

        const float w = (float)width, h = (float)height;
        const float more = 0.5f * w * (openrac_game_picture_wider() - 1.0f);
        const float down = 0.5f * h - SCORE_BAR_HALF;

        *moved = (openrac_ui_split_view){
            .rect = {-more, down, w + more, h + down},
            .canvas = {-more, 0.0f, w + more, h},
            .scale = 1.0f,
        };
        return OF_ALL_VIEWS;
    }

    return 0;
}

/* 0x005002A8: draws the current page, `page` the address of its place in the manager. */
void func_005002A8(gaddr page) {
    openrac_ui_split_view view;
    const int split = split_view(&view);

    /* The page over a split screen's frame is no part of it. */
    if (s_frame) {
        rac4_wide_holds(0);
    }

    rac4_view_interface(1);

    if (split) {
        openrac_ui_view(&view);
    }

    s_page = GREF(gaddr, page);
    func_005002A8__game(page);
    s_page = 0;

    if (split) {
        openrac_ui_view(NULL);
    }

    /* What the view draws next stands over the world again. */
    rac4_view_interface(0);

    if (s_frame) {
        rac4_wide_holds(1);
    }
}

/* Level 0's 0x005940A0, the same in every level: the lines between the views of a split screen and
 * the panels beside them, over the whole of a wider window as the views are. */
void func_L00_005940A0(void) {
    s_frame = 1;
    rac4_view_lines(1);
    rac4_wide_holds(1);
    func_L00_005940A0__game();
    rac4_wide_holds(0);
    rac4_view_lines(0);
    s_frame = 0;
}

/* Whether the view shows a full page of the port's instead of the element in `slot`: the online chat's
 * composer, or the scores (mp_hud.c), which also say what the game's box does. Menus stay. */
static int covered(int slot) {
    const gaddr manager = RAC4_WORD(gaddr, INTERFACE_PAGES);

    switch (slot) {
        case SLOT_COUNTERS:
        case SLOT_DPAD:
        case SLOT_RADAR:
        case SLOT_HEALTH:
        case SLOT_METER:
        case SLOT_QUICK_SELECT:
        case SLOT_BOX:
        case SLOT_MESSAGES:
            if (manager == 0) {
                return 0;
            }

            /* A single view's scores stand on the page of all views. */
            if (GREF(int32_t, manager + CURRENT_PLAYER) == EVERY_PLAYER) {
                return RAC4_WORD(int32_t, SPLIT_SCREEN) == 0 && rac4_match_hud_covered(0);
            }

            return rac4_match_hud_covered(GREF(int32_t, manager + CURRENT_PLAYER));
        default:
            return 0;
    }
}

/* The score bar over a split screen's views is being drawn. */
static int s_over_views;

int rac4_hud_over_views(void) {
    return s_over_views;
}

/* The two groups of a mission's title (layout 0x1A), in the order they are drawn: the text with its
 * bars, which slides in from the left (0x004B55B0), and the bar with the emblem, from the right. */
static int s_title_group;

/* Draws one of them, `element`, into a wider picture. Its bars run from the screen's one side to the
 * other, so they are drawn out to the picture's: what lies left of `split` goes to the left side, the
 * rest to the right one, and the bar between them grows. The text goes with its plate, the emblem to
 * the right. While a group waits it is as far beyond the picture as it is beyond the screen. */
static void title_part(gaddr element, gaddr rect, int arg, float opacity) {
    /* Between the plate and its line, and just past the lower line's end. */
    static const float splits[2] = {0.8f, 0.3f};
    const float away = GREF(float, element + ELEMENT_X) - 0.5f;
    const float side = (float)openrac_game_hud_side();
    int width, height;

    rac4_screen_size(&width, &height);

    /* The slide's last step of 0.02 ends a little past the middle (0x004B56F8). Only what is still to
     * come counts, or the wider picture would show that step larger than the screen does. */
    const float to_come = s_title_group & 1 ? fmaxf(away, 0.0f) : fminf(away, 0.0f);
    const float way = 2.0f * to_come * (float)rac4_picture_beside();
    /* The console's bars stand above and below it. Without them it goes to the picture's top and bottom. */
    const float open = rac4_letterbox_open();
    const rac4_spread spread = {
        .split = (splits[s_title_group & 1] + away) * (float)width,
        .left = way - side,
        .right = way + side,
        .text = way - side,
        .down = s_title_group & 1 ? open : -open,
    };

    ++s_title_group;
    rac4_spread_set(&spread);
    func_0050C2B0__game(element, rect, arg, opacity);
    rac4_spread_set(NULL);
}

/* 0x0050C2B0: draws an element of the interface, one of the page's slots or a group's part. `rect` (its
 * parent's rectangle) and `arg` are for the element's own draw function. The order is that of the game's C
 * (game_protos.h): on Windows an argument's place decides its register. */
void func_0050C2B0(gaddr element, gaddr rect, int arg, float opacity) {
    const int slot = slot_of(element);

    if (covered(slot)) {
        return;
    }

    if (slot < 0 && s_parts_of == SLOT_TITLE) {
        s_parts_of = 0;
        title_part(element, rect, arg, opacity);
        s_parts_of = SLOT_TITLE;
        return;
    }

    if (slot == SLOT_TITLE) {
        s_title_group = 0;
    }

    int side = openrac_game_hud_side();
    float toward = slot >= 0 ? slot_toward(slot) : MIDDLE;

    /* A part of the messages' slot goes by its own place: each is a box or a line of text, and those of
     * one message share it. */
    if (slot < 0 && s_parts_of == SLOT_MESSAGES) {
        const float x = GREF(float, element + ELEMENT_X);

        toward = x < NEAR_LEFT ? LEFT : x > NEAR_RIGHT ? RIGHT : MIDDLE;
    }

    /* With the HUD in the middle nothing of it goes out; but co-op's is wider than one of two views side by
     * side, and its corners come in. */
    rac4_hud_beside beside;

    if (side == 0 && !(rac4_beside_hud(&beside) && beside.view.side < 0.0f)) {
        toward = MIDDLE;
    }

    /* The results' groups stand in the middle, 0.5, and wait at -0.5 to 1.35, where a wider picture
     * would show them: they go as far beyond it as they wait beyond the screen, with any setting. */
    if (slot < 0 && s_parts_of == SLOT_RESULTS) {
        side = rac4_picture_beside();
        toward = 2.0f * GREF(float, element + ELEMENT_X) - 1.0f;
    }

    const int parts_of = s_parts_of;
    const int prompt = slot < 0 && parts_of == SLOT_MESSAGES && toward == MIDDLE
        && GREF(float, element + ELEMENT_Y) < PROMPT_ABOVE;

    s_parts_of = slot == SLOT_MESSAGES || slot == SLOT_RESULTS || slot == SLOT_TITLE ? slot : 0;

    /* What stays needs no placement; a part inside a placed element belongs to it. */
    if (toward != MIDDLE) {
        openrac_ui_place_whole(side, toward);
    }

    openrac_ui_split_view view, moved;
    const int moves = beside_place(slot, prompt, &view, &moved);

    if (moves) {
        openrac_ui_view(&moved);
    }

    const int over_views = s_over_views;

    s_over_views = over_views || (s_frame && slot == SLOT_COUNTERS);
    func_0050C2B0__game(element, rect, arg, opacity);
    s_over_views = over_views;

    if (moves) {
        openrac_ui_view(moves == OF_A_VIEW ? &view : NULL);
    }

    if (toward != MIDDLE) {
        openrac_ui_place_end();
    }

    s_parts_of = parts_of;
}
