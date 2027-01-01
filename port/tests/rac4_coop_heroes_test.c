/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Three and four heroes in Deadlocked's campaign, with stand-ins for the game's functions: how many a level
 * starts with, whom a fallen hero comes back to, when the level is lost, and whose button works the menus,
 * and the colours.
 * With two, every one of them must call the game's own with the list of heroes as it was. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coop_heroes.h"
#include "coop_store.h"
#include "rac4_game.h"

uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = GUEST_RAM_SIZE;
gaddr openrac_relocate_low, openrac_relocate_high;

#define CHECK(x) \
    do { \
        if (!(x)) { \
            fprintf(stderr, "rac4 coop heroes:%d: %s\n", __LINE__, #x); \
            exit(1); \
        } \
    } while (0)

#define COUNT 0x210000u
#define SPLIT 0x0021EDC8u
#define SPLIT_NEXT 0x0021EDCCu
#define WAIT 0x3B2u
#define FALLEN 0x99

gaddr openrac_relocate_data(gaddr address) {
    return address;
}

const char* openrac_env_string(const char* name) {
    (void)name;
    return NULL;
}

static int option = 2;

int openrac_game_option(const char* key, int fallback) {
    CHECK(!strcmp(key, "game_coop_heroes") && fallback == 2);
    return option;
}

/* A campaign online has as many heroes as players. */
static int online;

int rac4_coop_on(void) {
    return online != 0;
}

int rac4_coop_seats(void) {
    return online;
}

OPENRAC_GUEST_GLOBAL gaddr openrac_guest_sp = 0x300000;

gaddr openrac_guest_frame(uint32_t size) {
    return openrac_guest_sp -= size;
}

/* The places kept for each hero. */
gaddr rac4_coop_history(int slot) {
    return 0x400000u + 0x110u * (gaddr)slot;
}

static int calls;

void func_004F9AC8__game(void) {
    ++calls;
}

void func_00448960__game(void) {}

int func_0053F550(gaddr hero) {
    (void)hero;
    return 0;
}

/* Who has a free place, a bit each; the order in which they were asked. */
static unsigned has_place;
static int asked[8], asks;

int func_0046B5B8(gaddr out, gaddr hero, gaddr history) {
    const int slot = (int)((history - 0x400000u) / 0x110u);

    CHECK(hero == 0 || hero == rac4_coop_hero(slot));
    asked[asks++] = hero == 0 ? 10 + slot : slot;

    if (!(has_place >> slot & 1u)) {
        return 0;
    }

    GREF(gaddr, out) = history;
    return 1;
}

gaddr func_0046B4E0__game(gaddr hero) {
    (void)hero;
    ++calls;
    return 0x1234;
}

/* The game's: another of the list is down too, once for each. */
static int lost;

void func_00534D70__game(gaddr hero) {
    ++calls;

    for (int i = 0; i < 10; i++) {
        const gaddr other = GREF(gaddr, HERO_POINTERS + 4u * (gaddr)i);

        lost += other != 0 && other != hero && GREF(int32_t, other + HERO_STATE) == FALLEN;
    }
}

int func_0047F568__game(int mode, int push, int with, int more, gaddr done) {
    int down = 0;

    CHECK(mode == 1 && push == 2 && with == 3 && more == 4 && done == 5);

    for (int i = 0; i < 10; i++) {
        const gaddr hero = GREF(gaddr, HERO_POINTERS + 4u * (gaddr)i);

        down += hero != 0 && GREF(float, hero + HERO_HEALTH) == 0.0f;
    }

    return down < 2;
}

static int button[4];

int func_00498368(int player, unsigned before) {
    CHECK(before == 7);
    return button[player];
}

int func_004983E8__game(int before) {
    CHECK(before == 7);
    return 99;
}

static int suit[2];

int func_00498950__game(int player) {
    return player < 2 ? suit[player] : 0;
}

int func_00498950(int player);
int func_004983E8(int before);
int func_0047F568(int mode, int push, int with, int more, gaddr done);
void func_004F9AC8(void);
void func_00448960(void);
gaddr func_0046B4E0(gaddr hero);
void func_00534D70(gaddr hero);

static void start(int level, int heroes) {
    memset(openrac_guest_base, 0, GUEST_RAM_SIZE);
    GREF(gaddr, 0x0021DDA4u) = COUNT;
    GREF(int32_t, COUNT) = level > 20 ? 2 : 1;
    GREF(int32_t, COOPERATIVE) = level > 20;
    GREF(int32_t, CURRENT_LEVEL) = level;
    GREF(int32_t, SPLIT) = level > 20;
    GREF(int32_t, SPLIT_NEXT) = -1;
    rac4_coop_want(heroes);
    func_004F9AC8();

    for (int slot = 0; slot < rac4_coop_heroes(); slot++) {
        const gaddr hero = rac4_coop_hero(slot);

        GREF(gaddr, HERO_POINTERS + 4u * (gaddr)slot) = hero;
        GREF(int32_t, hero + HERO_PLAYER) = slot;
        GREF(float, hero + HERO_HEALTH) = 50.0f;
        GREF(float, hero + HERO_POSITION) = 10.0f * (float)slot;
    }
}

static void numbers(void) {
    start(22, 0);
    CHECK(rac4_coop_heroes() == 2 && !rac4_coop_wide() && GREF(int32_t, SPLIT) == 1);
    option = 3;
    start(22, 0);
    CHECK(rac4_coop_heroes() == 3 && rac4_coop_wide() && GREF(int32_t, SPLIT) == 2);
    start(22, 4);
    CHECK(rac4_coop_heroes() == 4 && GREF(int32_t, SPLIT) == 3);

    /* It stays for the level, whatever is chosen meanwhile. */
    rac4_coop_want(3);
    func_004F9AC8();
    CHECK(rac4_coop_heroes() == 4);
    GREF(int32_t, SPLIT_NEXT) = 1;
    func_00448960();
    CHECK(GREF(int32_t, SPLIT_NEXT) == 3);
    GREF(int32_t, SPLIT_NEXT) = 0;
    func_00448960();
    CHECK(GREF(int32_t, SPLIT_NEXT) == 0);

    /* A level for one, one past the last, and a match. */
    start(2, 4);
    CHECK(rac4_coop_heroes() == 1 && GREF(int32_t, SPLIT) == 0);
    start(41, 4);
    CHECK(rac4_coop_heroes() == 2);
    start(22, 4);
    GREF(int32_t, MULTIPLAYER) = 1;
    CHECK(rac4_coop_heroes() == 0 && !rac4_coop_wide());

    /* Online the room's number goes before the setting. */
    online = 2;
    start(22, 4);
    CHECK(rac4_coop_heroes() == 2);
    online = 4;
    start(22, 0);
    CHECK(rac4_coop_heroes() == 4);
    online = 0;
    option = 2;
}

static void places(void) {
    start(22, 2);
    CHECK(func_0046B4E0(rac4_coop_hero(0)) == 0x1234 && asks == 0);

    /* The nearest who is up, then the next, then his own. */
    start(22, 4);
    has_place = 0xF;
    CHECK(func_0046B4E0(rac4_coop_hero(0)) == rac4_coop_history(1) && asks == 1);
    asks = 0;
    GREF(int32_t, rac4_coop_hero(1) + HERO_STATE) = FALLEN;
    has_place = 1u << 0 | 1u << 1 | 1u << 3;
    CHECK(func_0046B4E0(rac4_coop_hero(0)) == rac4_coop_history(3));
    CHECK(asks == 2 && asked[0] == 2 && asked[1] == 3);
    asks = 0;
    has_place = 1;
    CHECK(func_0046B4E0(rac4_coop_hero(0)) == rac4_coop_history(0));
    CHECK(asks == 3 && asked[2] == 10);

    /* No place is free: the last he had, and none at all. */
    has_place = 0;
    CHECK(func_0046B4E0(rac4_coop_hero(0)) == 0);
    GREF(int32_t, rac4_coop_history(0) + 0x104u) = 3;
    GREF(int32_t, rac4_coop_history(0) + 0x100u) = 2;
    asks = 0;
    CHECK(func_0046B4E0(rac4_coop_hero(0)) == rac4_coop_history(0) + 0x40u);
    asks = 0;
}

static void lose(void) {
    for (int heroes = 2; heroes <= 4; heroes++) {
        for (unsigned down = 1; down < 1u << heroes; down++) {
            unsigned char list[40];
            int others = 0;

            start(22, heroes);
            for (int slot = 0; slot < heroes; slot++) {
                if (down >> slot & 1u) {
                    GREF(int32_t, rac4_coop_hero(slot) + HERO_STATE) = FALLEN;
                    GREF(int16_t, rac4_coop_hero(slot) + WAIT) = 60;
                    GREF(float, rac4_coop_hero(slot) + HERO_HEALTH) = 0.0f;
                    ++others;
                }
            }

            memcpy(list, G(HERO_POINTERS), sizeof list);
            for (int slot = 0; slot < heroes; slot++) {
                if (down >> slot & 1u) {
                    lost = 0;
                    func_00534D70(rac4_coop_hero(slot));
                    CHECK(lost == (others == heroes));
                    CHECK(!memcmp(list, G(HERO_POINTERS), sizeof list));
                }
            }

            /* The pause and the menus open while one is up. */
            CHECK(func_0047F568(1, 2, 3, 4, 5) == (others < heroes));
            CHECK(!memcmp(list, G(HERO_POINTERS), sizeof list));
        }
    }
}

/* The first lesson, by the player who is still on his pad. */
static int lesson[2];

int64_t func_L01_004563B8(int player) {
    return lesson[player];
}

/* The added heroes wait in the first lesson as long as the second hero, and nobody else is touched. */
static void waits(void) {
    for (int heroes = 2; heroes <= 4; heroes++) {
        for (int on = 0; on < 2; on++) {
            start(on ? 21 : 22, heroes);
            lesson[0] = 1;
            GREF(int32_t, 0x0021EBD8u) = 8;

            for (int slot = 0; slot < 4; slot++) {
                GREF(uint32_t, 0x00306D24u + 0x10u * (gaddr)slot) = slot < 2 ? 0x27 : 0x3F;
            }

            for (lesson[1] = 1; lesson[1] >= 0; lesson[1]--) {
                for (int slot = 0; slot < heroes; slot++) {
                    GREF(int16_t, rac4_coop_hero(slot) + HERO_STUNNED) = 0;
                    func_00534D70(rac4_coop_hero(slot));
                    CHECK(
                        GREF(int16_t, rac4_coop_hero(slot) + HERO_STUNNED)
                        == (slot >= 2 && on && lesson[1] ? 2 : 0)
                    );
                    CHECK(
                        GREF(uint32_t, 0x00306D24u + 0x10u * (gaddr)slot)
                        == (slot < 2 || on ? 0x27 : 0x3F)
                    );
                }
            }
        }
    }

    lesson[0] = lesson[1] = 0;
}

static void menus(void) {
    start(22, 2);
    CHECK(func_004983E8(7) == 99);
    start(22, 4);
    CHECK(func_004983E8(7) == 0 && GREF(int32_t, 0x0021F598u) == 0);
    button[2] = 5;
    CHECK(func_004983E8(7) == 5 && GREF(int32_t, 0x0021F598u) == 2);
    button[3] = 5;
    CHECK(func_004983E8(7) == 5 && GREF(int32_t, 0x0021F598u) == 2);
    CHECK(game_coop_page_hero(1) == 0 && game_coop_page_hero(2) == 2);
    button[1] = 3;
    CHECK(func_004983E8(7) == 3 && GREF(int32_t, 0x0021F598u) == 1);
    CHECK(game_coop_page_hero(1) == 0 && game_coop_page_hero(2) == 1);
}

static void colors(void) {
    start(22, 2);
    suit[0] = 0;
    suit[1] = 1;
    CHECK(func_00498950(1) == 1 && func_00498950(2) == 0);
    start(22, 4);
    CHECK(func_00498950(0) == 0 && func_00498950(1) == 1);
    CHECK(func_00498950(2) == 2 && func_00498950(3) == 4);
    suit[0] = 2;
    suit[1] = 7;
    CHECK(func_00498950(2) == 0 && func_00498950(3) == 1);
}

/* The levels' rules for the second hero. */
static void rules(void) {
    const gaddr vars = 0x500000, moby = 0x510000;

    start(35, 2);
    CHECK(!game_coop_extra_up() && game_coop_slot_of(0x600200) == 1 && game_coop_hunted() == 1);
    CHECK(!game_coop_boss(vars) && GREF(gaddr, vars + 0x280u) == 0);

    start(35, 4);
    for (int slot = 0; slot < 4; slot++) {
        const gaddr his = 0x600000u + 0x100u * (gaddr)slot;

        GREF(gaddr, rac4_coop_hero(slot) + HERO_MOBY) = his;
        GREF(float, his + 0x10u) = 10.0f * (float)slot;
    }

    CHECK(game_coop_slot_of(0x600200) == 2 && game_coop_slot_of(0x600300) == 3);
    CHECK(game_coop_slot_of(0x600100) == 1 && game_coop_slot_of(0x700000) == 1);
    CHECK(game_coop_slot_in(1, 0) == 1 && game_coop_slot_in(2, 0) == 0 && game_coop_slot_in(8, 1) == 3);

    /* One of two as near: the later. */
    GREF(float, moby + 0x10u) = 15.0f;
    CHECK(game_coop_nearest(moby) == 2);

    /* The boss: in turn, and past those who are down. */
    CHECK(game_coop_boss(vars) && GREF(gaddr, vars + 0x280u) == rac4_coop_hero(0));
    CHECK(GREF(gaddr, vars + 0x284u) == rac4_coop_hero(1) && GREF(gaddr, vars + 0x1C8u) == 0x600100);
    GREF(float, rac4_coop_hero(1) + HERO_HEALTH) = 0.0f;
    CHECK(game_coop_boss(vars) && GREF(gaddr, vars + 0x280u) == rac4_coop_hero(2));
    CHECK(game_coop_nearest(moby) == 2 && game_coop_extra_up());
    GREF(float, rac4_coop_hero(2) + HERO_HEALTH) = GREF(float, rac4_coop_hero(3) + HERO_HEALTH) = 0.0f;
    CHECK(!game_coop_extra_up() && game_coop_boss(vars));
    CHECK(GREF(gaddr, vars + 0x280u) == rac4_coop_hero(0) && GREF(gaddr, vars + 0x284u) == 0);
    GREF(float, rac4_coop_hero(3) + HERO_HEALTH) = 5.0f;
    CHECK(game_coop_hunted() == 3);
}

int main(void) {
    openrac_guest_base = calloc(1, GUEST_RAM_SIZE);
    CHECK(openrac_guest_base);
    numbers();
    places();
    lose();
    waits();
    menus();
    colors();
    rules();
    free(openrac_guest_base);
    puts("rac4 coop heroes: how many, the places, the level's loss and the menus");
    return 0;
}
