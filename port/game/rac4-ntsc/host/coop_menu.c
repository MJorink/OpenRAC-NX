/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Three and four heroes in the campaign (coop_heroes.h): who works the menus, the weapons and the
 * colours. */
#include <stdint.h>

#include "coop_heroes.h"
#include "rac4_game.h"

/* The hero whose button the menu took last. */
#define MENU_HERO 0x0021F598u
/* Whether a menu opens although one of two heroes has no health. */
#define ONE_MAY_BE_DOWN 0x0021EEB4u
/* A hero's row of the HUD, whose page is its first word. */
#define HUD_ROWS 0x002F32B8u
/* A hero's weapon display, and its word of what is drawn anew. */
#define WEAPON_ROWS 0x00308108u
#define WEAPON_ROW_BYTES 0xB8u
#define WEAPON_ANEW 0x98u
/* The team whose colour is too close to red. */
#define ORANGE_TEAM 3

int func_004983E8__game(int before);
int func_0047F568__game(int mode, int push, int with, int more, gaddr done);
void func_00497EB8__game(int player, int page);
int func_00498158__game(int player, int item);
int func_004A7DD0__game(int player, int item, int quiet);
void func_004A90A0__game(void);
int func_00498950__game(int player);

/* 0x00498368: the menu's answer to a hero's button, 0 for none. */
int func_00498368(int player, unsigned before);
void func_00497938(int player, int page);
int func_00497958(int player);
void func_00497CB0(int player);
/* 0x004AF168: the weapons beside the pad's cross are drawn anew. */
void func_004AF168(void);

/* 0x004983E8: the menu's answer to the heroes' buttons: the lowest, the first hero's of two alike. */
int func_004983E8(int before) {
    if (!rac4_coop_wide()) {
        return func_004983E8__game(before);
    }

    int answer = 0, who = 0;

    /* Every hero is asked: that takes his button. */
    for (int player = 0; player < rac4_coop_heroes(); player++) {
        const int his = func_00498368(player, (unsigned)before);

        if (his != 0 && (answer == 0 || his < answer)) {
            answer = his;
            who = player;
        }
    }

    RAC4_HERE(int32_t, MENU_HERO) = who;
    return answer;
}

/* The hero whose controls the pause menu's page shows: `page` 1 is the first's, 2 another's: with more than
 * two his who opened the menu, or the second's when the first did. */
int game_coop_page_hero(int page) {
    const int who = RAC4_HERE(int32_t, MENU_HERO);

    return page == 1 ? 0 : rac4_coop_wide() && who > 1 && who < rac4_coop_heroes() ? who : 1;
}

/* 0x0047F568: asks for a mode of the game, a menu mostly. With both heroes of two down it refuses: of
 * more, with all of them down. */
int func_0047F568(int mode, int push, int with, int more, gaddr done) {
    if (!rac4_coop_wide()) {
        return func_0047F568__game(mode, push, with, more, done);
    }

    const int heroes = rac4_coop_heroes();
    struct coop_roster kept;
    int down = 0;

    rac4_coop_roster_take(&kept);

    for (int slot = 0; slot < heroes; slot++) {
        down += GREF(float, rac4_coop_hero(slot) + HERO_HEALTH) == 0.0f;
    }

    /* The game sees one of those who are down, and a second only when all are. */
    for (int slot = 0, left = down == heroes ? 2 : 1; slot < heroes; slot++) {
        if (GREF(float, rac4_coop_hero(slot) + HERO_HEALTH) == 0.0f && left-- <= 0) {
            rac4_coop_roster_set(slot, 0);
        }
    }

    const int answer = func_0047F568__game(mode, push, with, more, done);

    rac4_coop_roster_give(&kept);
    return answer;
}

/* 0x00497EB8: puts the HUD on a page, 2 for the pause; the second hero's follows the first's. */
void func_00497EB8(int player, int page) {
    const gaddr row = OPENRAC_DATA(HUD_ROWS);

    if (rac4_coop_wide()
        && !(GREF(int32_t, row) == page && GREF(int32_t, row + 4u) == page)) {
        for (int other = 2; other < rac4_coop_heroes(); other++) {
            if (page == 1) {
                func_00497938(other, 1);
                func_00497CB0(other);
            } else if (func_00497958(other) != 0) {
                func_00497938(other, 0);
                func_00497CB0(other);
            }
        }
    }

    func_00497EB8__game(player, page);
}

/* 0x00498950: the colour of a hero's HUD, a team's number. The first two have their suits' colours; the
 * others take the first team's colour that no hero before them has, without the orange, which is too close
 * to the first hero's red: green and yellow, their suits' (added_hero_suit in profile.cpp). */
int func_00498950(int player) {
    if (player < 2 || player >= COOP_HEROES_MOST || !rac4_coop_wide()) {
        return func_00498950__game(player);
    }

    unsigned taken = 0;
    int color = 0;

    for (int slot = 0; slot <= player; slot++) {
        color = 0;

        if (slot < 2) {
            color = func_00498950__game(slot);
        } else {
            while (color == ORANGE_TEAM || taken >> color & 1u) {
                color++;
            }
        }

        taken |= 1u << (color & 31);
    }

    return color;
}

/* 0x00498158: whether a hero may take a weapon. On the disc the two may not hold the same one. The game
 * starts with two weapons, so with three heroes each may take any. */
int func_00498158(int player, int item) {
    return rac4_coop_wide() ? 1 : func_00498158__game(player, item);
}

/* 0x004A90A0: the heroes' weapon displays are drawn anew, on the disc the two's. */
void func_004A90A0(void) {
    func_004A90A0__game();

    if (rac4_coop_wide()) {
        for (int player = 2; player < rac4_coop_heroes(); player++) {
            RAC4_HERE(int32_t, WEAPON_ROWS + WEAPON_ROW_BYTES * (gaddr)player + WEAPON_ANEW) |= 0xC;
        }
    }
}

/* 0x004A7DD0: a hero takes a weapon up. The other lets go of it when he has the same: not here. */
int func_004A7DD0(int player, int item, int quiet) {
    if (!rac4_coop_wide()) {
        return func_004A7DD0__game(player, item, quiet);
    }

    RAC4_HERE(int32_t, COOPERATIVE) = 0;

    const int taken = func_004A7DD0__game(player, item, quiet);

    RAC4_HERE(int32_t, COOPERATIVE) = 1;

    if (taken) {
        func_004A90A0();
        func_004AF168();
    }

    return taken;
}
