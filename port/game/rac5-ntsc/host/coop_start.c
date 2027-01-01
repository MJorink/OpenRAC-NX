/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See coop_start.h. */
#include "coop_start.h"

#include <stdio.h>
#include <string.h>

#include "openrac/coop_state.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/host_env.h"
#include "room_menu.h"

/* The modules: the front end, and the menu before the levels for two players. */
#define MODULE_MENU 0
#define MODULE_LOBBY 20

/* The front end's step and its main menu, with a list of its items, their number and the
 * selected one; and an item's number (seen in game code: FRONTEND 0x019860). */
#define FRONT_STEP RAC5_FRONT_END(0x30574u)
#define FRONT_MENU RAC5_FRONT_END(0x309F0u)
#define MENU_ITEMS 0u
#define MENU_COUNT 4u
#define MENU_SELECTED 8u
#define ITEM_NUMBER 0xD0u

/* The step of the main menu, and those of the films before it and after half a minute without a
 * button (seen in a run). */
enum {
    STEP_FILM_NEXT = 6,
    STEP_FILM_FIRST = 7,
    STEP_FILM_LAST = 10,
    STEP_MENU = 12
};

/* The item for two players. */
#define ITEM_TWO_PLAYERS 0x5E

/* The buttons, as bits of the pad's report. */
#define PAD_START 0x0008u
#define PAD_CROSS 0x4000u

/* The port presses for so many of the game's readings out of so many. */
#define PRESSED 3u
#define PRESS_EVERY 20u

/* The sum of the game's memory before its first step. */
static uint32_t disc;

static struct {
    struct rac5_coop_hello ours, theirs;
    int host; /* this program's are the values that count */
    int met;  /* rac5_coop_met */
    const char* why;
    uint32_t readings; /* of the pads in the front end */
} s;

/* A number for the program's commit. */
static uint32_t build_number(void) {
    uint32_t sum = 2166136261u; /* FNV-1a's start */

    /* Each letter of it. */
    for (const char* p = openrac_build_commit(); *p != 0; p++) {
        sum = (sum ^ (uint8_t)*p) * 16777619u; /* its prime */
    }

    return sum;
}

void rac5_coop_note_disc(void) {
    disc = coop_state_check(0, COOP_PAGES);
}

struct rac5_coop_hello rac5_coop_hello_here(int host) {
    const time_t now = time(NULL);
    struct tm date;

#ifdef _WIN32
    localtime_s(&date, &now);
#else
    localtime_r(&now, &date);
#endif
    memset(&s, 0, sizeof s);
    s.host = host;
    s.ours = (struct rac5_coop_hello){
        .protocol = RAC5_COOP_PROTOCOL,
        .build = build_number(),
        .memory = disc,
        .language = openrac_game_language,
        .date = {date.tm_sec, date.tm_min, date.tm_hour, date.tm_mday, date.tm_mon, date.tm_year}
    };

    return s.ours;
}

void rac5_coop_take_hello(const uint8_t* bytes) {
    /* The first one counts. */
    if (s.met != 0) {
        return;
    }

    memcpy(&s.theirs, bytes, sizeof s.theirs);
    s.met = 1;

    /* Two builds, or two discs, compute differently. */
    if (s.theirs.protocol != s.ours.protocol || s.theirs.build != s.ours.build) {
        s.why = "they are two builds";
        s.met = -1;
    } else if (s.theirs.memory != s.ours.memory) {
        s.why = "their discs differ";
        s.met = -1;
    } else if (!s.host) {
        openrac_game_language = s.theirs.language;
    }
}

void rac5_coop_forget_hello(void) {
    /* The other player's was in use. */
    if (s.met > 0 && !s.host) {
        openrac_game_language = s.ours.language;
    }

    memset(&s, 0, sizeof s);
}

int rac5_coop_met(void) {
    return s.met;
}

const char* rac5_coop_why(void) {
    return s.why != NULL ? s.why : "the other player is not there";
}

const char* rac5_coop_build(void) {
    static char build[33]; /* as much as a server takes */

    snprintf(build, sizeof build, "%s", openrac_build_commit());

    return build;
}

struct tm rac5_coop_date(void) {
    const int32_t* date = s.host ? s.ours.date : s.theirs.date;

    return (struct tm){.tm_sec = date[0],
                       .tm_min = date[1],
                       .tm_hour = date[2],
                       .tm_mday = date[3],
                       .tm_mon = date[4],
                       .tm_year = date[5]};
}

int rac5_coop_menu_is_there(void) {
    return openrac_game_loaded_overlay() == MODULE_LOBBY;
}

int rac5_coop_in_front_end(void) {
    return openrac_game_loaded_overlay() == MODULE_MENU;
}

int rac5_coop_at_title(void) {
    /* The step is another module's elsewhere. */
    if (!rac5_coop_in_front_end()) {
        return 0;
    }

    const int step = GREF(int32_t, FRONT_STEP);

    return step == STEP_MENU || (step >= STEP_FILM_NEXT && step <= STEP_FILM_LAST);
}

/* Whether item `i` of the main menu is the one for two players: each item says its number. */
static int is_two_players(int i) {
    const gaddr items = GREF(gaddr, FRONT_MENU + MENU_ITEMS);
    const gaddr item = GREF(gaddr, items + (gaddr)i * 4u);

    return GREF(int32_t, item + ITEM_NUMBER) == ITEM_TWO_PLAYERS;
}

int rac5_coop_two_players_selected(void) {
    return rac5_coop_in_front_end() && GREF(int32_t, FRONT_STEP) == STEP_MENU
           && is_two_players(GREF(int32_t, FRONT_MENU + MENU_SELECTED));
}

/* Puts the main menu's selection on the item for two players. */
static void select_two_players(void) {
    const int count = GREF(int32_t, FRONT_MENU + MENU_COUNT);

    /* Item after item. */
    for (int i = 0; i < count; i++) {
        /* The one for two players. */
        if (is_two_players(i)) {
            GREF(int32_t, FRONT_MENU + MENU_SELECTED) = i;
        }
    }
}

struct coop_pad rac5_coop_pilot(void) {
    struct coop_pad pad = coop_pad_rest();

    /* Between two modules there is nothing to answer. */
    if (openrac_game_loaded_overlay() != MODULE_MENU || s.readings++ % PRESS_EVERY >= PRESSED) {
        return pad;
    }

    const int step = GREF(int32_t, FRONT_STEP);

    /* A film ends at Start; the notices about the card and the controllers take Cross. */
    if (step >= STEP_FILM_FIRST && step <= STEP_FILM_LAST) {
        pad.buttons &= (uint16_t)~PAD_START;
        return pad;
    }

    /* The menu begins on another item. */
    if (step == STEP_MENU) {
        select_two_players();
    }

    pad.buttons &= (uint16_t)~PAD_CROSS;

    return pad;
}
