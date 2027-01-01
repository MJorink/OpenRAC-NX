/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See coop_heroes.h: how many, the heroes themselves, and their views.
 *
 * What the disc has room for: a local match has up to four players on a console, so their records, pads,
 * cameras, HUDs and views are there four times. The campaign counts to two in its code. */
#include "coop_heroes.h"
#include "coop_store.h"

#include <stdint.h>

#include "coop.h"
#include "openrac/game_host.h"
#include "openrac/host_env.h"
#include "rac4_game.h"

/* The pointer to how many heroes this console plays, and how the screen is split: 0 to 3, the views less
 * one; in the other word the split asked for next, -1 for none. */
#define LOCAL_PLAYERS 0x0021DDA4u
#define SPLIT_SCREEN 0x0021EDC8u
#define SPLIT_NEXT 0x0021EDCCu

/* The co-op levels: 20 past their level for one. */
#define COOP_FIRST 21
#define COOP_LAST 35

/* The console's own heroes, and the pads' records: eight, two ports of four. */
#define HERO_RECORDS 0x00339500u
#define HERO_BYTES 0x31F0u
#define PAD_RECORDS 0x001EE600u
#define PAD_BYTES 0x5C0u
#define PAD_CALL 0x56Cu /* what the game calls when the pad was read, and its argument */
#define PAD_CALL_WITH 0x570u
/* The cameras, level 0's address. */
#define CAMERAS 0x0022CA80u
#define CAMERA_BYTES 0x470u

/* More of a hero's record than rac4_game.h has. */
#define HERO_METHODS 0x14u /* his table of functions: +0x2C starts a life */
#define HERO_CAMERA 0x2EFCu
#define HERO_TABLE 0x2EECu
#define HERO_AT 0x2F04u /* three floats */
#define HERO_COLOR 0x2F14u
#define HERO_NET 0x2F28u
#define HERO_INDEX 0x2FEAu
#define HERO_PAD_DATA 0x2FECu
#define HERO_VIEW_STATE 0x1AE0u

/* Three tables of look options by mode and hero: as the save has them, four heroes a row, and as the game
 * reads them, ten. */
#define SAVED_LOOK 0x00171D50u
#define LOOK 0x00171E00u
#define LOOK_BYTES 0x78u
/* The camera mode he chose. */
#define CHOSEN_CAMERA 0x001711D0u
/* The most health of a hero, a short in the progress block. */
#define MOST_HEALTH (PROGRESS + 0x10u)
/* The game's names for his pose: where the skin's number stands, and the texture bits the second hero has. */
#define MOBY_COLOR 0x74u
#define MOBY_TEXTURE 0x36u
#define SECOND_TEXTURE 0x8000u
#define TEXTURE_BITS 0x7800u

#define WEAPON_FIRST 2 /* what a hero past the second holds at first: nothing he must not share */

void func_004F9AC8__game(void);
void func_L00_006EAB90__game(int slot, int mode);
void func_00448960__game(void);
void func_L00_005962F8__game(void);
void func_L00_005AF630__game(void);

gaddr func_L00_006EBB80(gaddr hero);
void func_L00_006AC5B8(gaddr hero);
void func_005256E0(gaddr hero, int mode);
int func_00522868(gaddr hero, int item);
int func_0015FA68(
    int slot, gaddr place, gaddr angles, int kind, float size, int team, int skin, int pad, gaddr out
);
int func_0015C6E8(int unused);

void func_L00_00595EA8(int views, gaddr order);
void func_L00_00595F48(int player, int layout, int first, int last);
void func_L00_005AEA40(int layout);
int func_L00_005C5570(void);
void func_L00_005C4BB0(int unused);
void func_L00_005C5808(void);

static int wanted;

void rac4_coop_want(int heroes) {
    wanted = heroes;
}

/* What the player chose. */
static int chosen(void) {
    const char* const text = openrac_env_string("OPENRAC_RAC4_COOP_HEROES");
    int heroes = rac4_coop_on() ? rac4_coop_seats() : wanted;

    if (heroes == 0) {
        heroes = text != NULL && text[0] >= '2' && text[0] <= '4' && text[1] == 0
                     ? text[0] - '0'
                     : openrac_game_option("game_coop_heroes", 2);
    }

    return heroes < 2 ? 2 : heroes > COOP_HEROES_MOST ? COOP_HEROES_MOST : heroes;
}

/* Where the game keeps its number of players. */
static gaddr count_word(void) {
    const gaddr word = GREF(gaddr, LOCAL_PLAYERS);

    return word == 0 || word > GUEST_RAM_SIZE - 4u || (word & 3u) != 0 ? 0 : word;
}

int rac4_coop_heroes(void) {
    if (RAC4_HERE(int32_t, MULTIPLAYER) != 0) {
        return 0;
    }

    const gaddr word = count_word();
    const int count = word != 0 ? GREF(int32_t, word) : 1;

    if (RAC4_HERE(int32_t, COOPERATIVE) != 1 || count < 2) {
        return 1;
    }

    return count > COOP_HEROES_MOST ? COOP_HEROES_MOST : count;
}

int rac4_coop_wide(void) {
    return rac4_coop_heroes() > 2;
}

gaddr rac4_coop_hero(int slot) {
    return OPENRAC_DATA(HERO_RECORDS) + HERO_BYTES * (gaddr)slot;
}

int rac4_coop_up(gaddr hero) {
    return GREF(float, hero + HERO_HEALTH) > 0.0f && GREF(int32_t, hero + HERO_STATE) != 0x99;
}

gaddr rac4_coop_pad_record(int slot) {
    return PAD_RECORDS + PAD_BYTES * (gaddr)(slot == 0 ? 0 : 3 + slot);
}

void rac4_coop_roster_take(struct coop_roster* kept) {
    for (int i = 0; i < COOP_HEROES_MOST; i++) {
        kept->kept[i] = RAC4_HERE(gaddr, HERO_POINTERS + 4u * (gaddr)i);
    }
}

void rac4_coop_roster_set(int place, gaddr hero) {
    RAC4_HERE(gaddr, HERO_POINTERS + 4u * (gaddr)place) = hero;
}

void rac4_coop_roster_give(const struct coop_roster* kept) {
    for (int i = 0; i < COOP_HEROES_MOST; i++) {
        rac4_coop_roster_set(i, kept->kept[i]);
    }
}

/* 0x004F9AC8: the level's loop calls it when it has written that two play, before anything is made for
 * them (0x00594458 of level 0), and again when the television's shape changes. */
void func_004F9AC8(void) {
    const int level = GREF(int32_t, CURRENT_LEVEL);
    const gaddr word = count_word();

    if (level >= COOP_FIRST && level <= COOP_LAST && rac4_coop_heroes() == 2) {
        const int heroes = chosen();

        if (heroes > 2) {
            GREF(int32_t, word) = heroes;
            RAC4_HERE(int32_t, SPLIT_SCREEN) = heroes - 1;
        }
    }

    func_004F9AC8__game();
}

/* A scene or a menu puts the screen in two again: in as many as play. */
static void split_all(void) {
    if (RAC4_HERE(int32_t, SPLIT_NEXT) == 1 && rac4_coop_wide()) {
        RAC4_HERE(int32_t, SPLIT_NEXT) = rac4_coop_heroes() - 1;
    }
}

/* 0x00448960: the loop's last call before it takes the split asked for. */
void func_00448960(void) {
    func_00448960__game();
    split_all();
}

/* 0x005962F8 of level 0, the split screen's loop: it ends when another split is asked for. */
void func_L00_005962F8(void) {
    func_L00_005962F8__game();
    split_all();
}

/* Makes hero `slot`, the third or fourth, as 0x006EAC00 of level 0 makes the second. */
static void make_hero(int slot) {
    const gaddr hero = rac4_coop_hero(slot), second = rac4_coop_hero(1);
    const gaddr pad = rac4_coop_pad_record(slot);
    const gaddr place = hero + HERO_POSITION, angles = hero + HERO_ROTATION;
    float unused;

    func_L00_006EBB80(hero);
    GREF(uint8_t, hero + HERO_INDEX) = (uint8_t)slot;
    /* What the program's code names is the same for every hero, and the second has it. */
    GREF(gaddr, hero + HERO_METHODS) = GREF(gaddr, second + HERO_METHODS);

    openrac_guest_call_regs(
        GREF(gaddr, GREF(gaddr, hero + HERO_METHODS) + 0x2Cu),
        (const uint64_t[8]){hero, 0, place, angles, (uint64_t)slot},
        (const float[8]){0},
        &unused,
        0
    );

    GREF(uint8_t, hero + HERO_INDEX) = (uint8_t)slot;
    GREF(int32_t, hero + HERO_PLAYER) = slot;
    GREF(gaddr, hero + HERO_CAMERA) = OPENRAC_LDATA(0, CAMERAS) + CAMERA_BYTES * (gaddr)slot;
    GREF(gaddr, hero + HERO_PAD) = pad;
    GREF(gaddr, hero + HERO_TABLE) = GREF(gaddr, second + HERO_TABLE);
    GREF(gaddr, pad + PAD_CALL) = GREF(gaddr, GREF(gaddr, second + HERO_PAD) + PAD_CALL);
    GREF(gaddr, pad + PAD_CALL_WITH) = hero + HERO_PAD_DATA;

    for (gaddr axis = 0; axis < 12u; axis += 4u) {
        GREF(uint32_t, hero + HERO_AT + axis) = GREF(uint32_t, place + axis);
    }

    func_0015FA68(
        slot,
        place,
        angles,
        GREF(uint8_t, hero + 0x2EE4u),
        GREF(float, hero + HERO_HEALTH),
        GREF(int32_t, hero + HERO_COLOR),
        GREF(int32_t, hero + HERO_HELD),
        (int)((pad - PAD_RECORDS) / PAD_BYTES),
        hero + HERO_NET
    );
    GREF(int32_t, GREF(gaddr, GREF(gaddr, hero + HERO_NET) + 4u) + 0x38u) = slot;

    for (gaddr table = 0; table < 3u; table++) {
        for (gaddr mode = 0; mode < 3u; mode++) {
            GREF(int32_t, LOOK + table * LOOK_BYTES + mode * 40u + 4u * (gaddr)slot) =
                GREF(int32_t, SAVED_LOOK + table * 48u + mode * 16u + 4u * (gaddr)slot);
        }
    }

    const int camera = GREF(int32_t, CHOSEN_CAMERA + 4u * (gaddr)slot);

    if (GREF(uint8_t, CAMERA_SETTINGS + (gaddr)slot) != camera) {
        GREF(uint8_t, CAMERA_SETTINGS + (gaddr)slot) = (uint8_t)camera;
        func_005256E0(hero, camera);
        GREF(int32_t, hero + HERO_VIEW_STATE) = 0;
    }

    GREF(int32_t, hero) = func_0015C6E8(0);

    const int most = GREF(int16_t, MOST_HEALTH);

    GREF(float, hero + HERO_HEALTH) = GREF(float, hero + HERO_MAX_HEALTH) =
        most != 0 ? (float)most : 50.0f;

    const gaddr moby = GREF(gaddr, hero + HERO_MOBY);

    GREF(gaddr, GREF(gaddr, moby + 0xACu) + 0xE0u) = hero;
    func_L00_006AC5B8(hero);

    /* The second skin of the two the campaign keeps in memory. */
    GREF(int16_t, moby + MOBY_COLOR) = 1;
    GREF(int32_t, hero + HERO_COLOR) = 0;
    GREF(uint16_t, moby + MOBY_TEXTURE) =
        (uint16_t)((GREF(uint16_t, moby + MOBY_TEXTURE) | SECOND_TEXTURE) & ~TEXTURE_BITS);
    const int weapon = GREF(int32_t, game_coop_weapon(OPENRAC_LDATA(0, 0x00220690u), slot));
    func_00522868(hero, weapon ? weapon : WEAPON_FIRST);
    RAC4_HERE(gaddr, HERO_POINTERS + 4u * (gaddr)slot) = hero;
}

/* 0x006EAB90 of level 0: makes a hero (`mode` 0). The level asks for the first two (0x005D3EB0). */
void func_L00_006EAB90(int slot, int mode) {
    func_L00_006EAB90__game(slot, mode);

    if (mode == 0 && slot == 1 && rac4_coop_wide()) {
        for (int other = 2; other < rac4_coop_heroes(); other++) {
            make_hero(other);
        }
    }
}

/* 0x005AF630 of level 0: the picture while an overlay or a scene of the level is up (mode 4), which
 * draws two views. */
void func_L00_005AF630(void) {
    const int views = 1 + RAC4_HERE(int32_t, SPLIT_SCREEN);

    if (views < 3 || !rac4_coop_wide()) {
        func_L00_005AF630__game();
        return;
    }

    if (func_L00_005C5570() == 1) {
        const int first = views == 3 ? 3 : 6; /* the layouts of three and of four (0x00448A20) */
        GFRAME(order, 32);

        func_L00_005C4BB0(0);
        GREF(int32_t, OPENRAC_LDATA(0, 0x00222188u)) = 0x100FF;
        func_L00_00595EA8(views, order);

        /* What is drawn over each view when it is done. */
        if (GREF(int16_t, OPENRAC_LDATA(0, 0x0023EADEu)) == 0) {
            for (int i = 0; i < views; i++) {
                GREF(gaddr, OPENRAC_LDATA(0, 0x002221F8u) + 4u * (gaddr)i) =
                    OPENRAC_LCODE(0, 0x005AF608u);
            }
        }

        for (int i = 0; i < views; i++) {
            const int player = GREF(int32_t, order + 4u * (gaddr)i);

            func_L00_00595F48(player, first + player, i == 0, i == views - 1);
        }

        func_L00_005AEA40(0);
    }

    func_L00_005C5808();
}
