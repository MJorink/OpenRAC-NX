/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The sounds of the weapons with three and four heroes. The campaign loads a weapon's sounds when a hero
 * takes it up, and he has it in his hands only once they are there. The disc loads for two heroes, into
 * three places, and its two never hold the same weapon. A third hero's wish was noted and never served: he
 * stood with empty hands unless one of the first two had his weapon.
 *
 * Here the third and fourth have four more places, and heroes share the sounds of a weapon. The disc's
 * code goes on for the first two. When the sounds a hero needs went with another who changed his weapon,
 * they are loaded again. Everything is in the game's memory, so that computers in step do the same. */
#include "coop_heroes.h"
#include "coop_store.h"
#include "rac4_game.h"

/* The loader (0x0020B9C0): whether it runs, a wish per hero from +4, and at +0x14 the three places. */
#define LOADER 0x0020B9C0u
#define WISHES (LOADER + 4u)
#define PLACES (LOADER + 0x14u)
#define DISC_PLACES 3
/* The classes that have a bank, 48 of 0xC bytes with the class at +8. */
#define BANK_TABLE 0x0020BA10u
#define BANK_TABLE_ROWS 48

/* A place: a word of what it is doing (8 bits), its number among the banks (4), the class (16) and for
 * whom (4), then for how long its last sound may go on. */
#define PLACE_BYTES 0x10u
#define PLACE_PATIENCE 4u
#define FREE 0
#define GOING 1
#define LOADING 4
#define HERE 5
/* The banks' numbers: the disc's places have 0 to 2, the level 3; a place's four bits end at 7. */
#define FIRST_BANK 4u

#define NO_WISH (-1)

/* The hero's weapon in hand, the one he is to have, and the one that waits for its sounds. */
#define HERO_ITEM 0x2318u
#define HERO_ITEM_WANTED 0x268Cu
#define HERO_ITEM_WAITING 0x26D4u
#define ITEM_CLASS 0x20u

/* A class's sounds: how many at +0xD, and at +0x28 the list of 0x20 bytes, with each its number in the
 * bank at +0x1A and the bank's at +0x1C. */
#define CLASS_SLOTS 0x00243750u
#define CLASS_RECORDS 0x00242C00u

#define SOUND_PLUGIN 0xBFE87362u
#define PLUGIN_LOAD 0xC
#define LOADED 0x004396F0u

void func_00439B28__game(void);
int func_00439D28__game(int number);
void func_004399A0__game(void);
void func_004395C0(gaddr place);
int func_001598F8(int, int, int, int, int, int, int, int, long long);
int func_00157F98(void);
gaddr func_00548D28(int item, int which);

/* While the places are emptied for another level nothing is loaded again. */
static int s_emptying;

static gaddr place(int i) {
    return i < DISC_PLACES ? PLACES + PLACE_BYTES * (gaddr)i
                           : rac4_coop_banks() + PLACE_BYTES * (gaddr)(i - DISC_PLACES);
}

static int doing(int i) {
    return GREF(int8_t, place(i));
}

static int number(int i) {
    return (int32_t)(GREF(uint32_t, place(i)) << 4) >> 16;
}

/* The place where a class's sounds are, or are about to be: the disc's first; -1 for none. */
static int place_of(int class_number, int state) {
    for (int i = 0; i < DISC_PLACES + COOP_BANKS; i++) {
        if (doing(i) == state && number(i) == class_number) {
            return i;
        }
    }

    return -1;
}

static int has_bank(int class_number) {
    for (int row = 0; row < BANK_TABLE_ROWS; row++) {
        if (GREF(int32_t, BANK_TABLE + 0xCu * (gaddr)row + 8u) == class_number) {
            return 1;
        }
    }

    return 0;
}

/* The class of one of a hero's three weapons above; 0 for one without a bank. */
static int class_of(int slot, uint32_t which) {
    const gaddr hero = rac4_coop_hero(slot);
    const int item = hero ? GREF(int32_t, hero + which) : 0;

    if (item <= 0) {
        return 0;
    }

    const int class_number = GREF(int16_t, func_00548D28(item, 0) + ITEM_CLASS);

    return class_number > 0 && has_bank(class_number) ? class_number : 0;
}

/* Whether one of the heroes from `first` up to `end` uses a class. */
static int used(int class_number, int first, int end) {
    for (int slot = first; slot < end; slot++) {
        if (class_of(slot, HERO_ITEM) == class_number
            || class_of(slot, HERO_ITEM_WANTED) == class_number
            || class_of(slot, HERO_ITEM_WAITING) == class_number) {
            return 1;
        }
    }

    return 0;
}

static int wish(int slot) {
    const int asked = GREF(int16_t, WISHES + 2u * (gaddr)slot);

    /* The game clears only the first two. */
    return slot >= 2 && asked == 0 ? NO_WISH : asked;
}

static void set_wish(int slot, int class_number) {
    GREF(int16_t, WISHES + 2u * (gaddr)slot) = (int16_t)class_number;
}

/* The class's sounds are those of place `i`. */
static void point(int class_number, int i) {
    const gaddr sounds = RAC4_HERE(
        gaddr, CLASS_RECORDS + 4u * RAC4_HERE(uint8_t, CLASS_SLOTS + (gaddr)class_number)
    );
    const int32_t bank = i < DISC_PLACES ? i : (int32_t)FIRST_BANK + i - DISC_PLACES;

    if (!sounds) {
        return;
    }

    const int count = GREF(uint8_t, sounds + 0xDu);
    const gaddr list = GREF(gaddr, sounds + 0x28u);

    if (!count || GREF(int32_t, list + 0x1Cu) == bank) {
        return;
    }

    for (int sound = 0; sound < count; sound++) {
        GREF(int16_t, list + 0x20u * (gaddr)sound + 0x1Au) = (int16_t)sound;
        GREF(int32_t, list + 0x20u * (gaddr)sound + 0x1Cu) = bank;
    }
}

/* Every hero's weapon in hand has its sounds. */
static void keep(int heroes) {
    for (int slot = 0; slot < heroes; slot++) {
        const int class_number = class_of(slot, HERO_ITEM);

        if (!class_number) {
            continue;
        }

        const int i = place_of(class_number, HERE);

        if (i >= 0) {
            point(class_number, i);
        } else if (place_of(class_number, LOADING) < 0 && wish(slot) == NO_WISH) {
            set_wish(slot, class_number);
        }
    }
}

/* Lets go of what nobody uses, or what a place of the disc's has too. */
static void let_go(int heroes) {
    for (int i = DISC_PLACES; i < DISC_PLACES + COOP_BANKS; i++) {
        if (doing(i) == HERE
            && (!used(number(i), 0, heroes) || place_of(number(i), HERE) < DISC_PLACES)) {
            GREF(uint8_t, place(i)) = GOING;
            GREF(int32_t, place(i) + PLACE_PATIENCE) = 30;
        }
    }
}

static void serve(int slot) {
    const int class_number = wish(slot);

    if (class_number == NO_WISH) {
        return;
    }

    if (place_of(class_number, HERE) >= 0 || place_of(class_number, LOADING) >= 0) {
        set_wish(slot, NO_WISH);
        return;
    }

    for (int i = DISC_PLACES; i < DISC_PLACES + COOP_BANKS; i++) {
        if (doing(i) == FREE) {
            const int bank = (int)FIRST_BANK + i - DISC_PLACES;

            GREF(uint32_t, place(i)) = LOADING | (uint32_t)bank << 8
                                       | (uint32_t)(class_number & 0xFFFF) << 12
                                       | (uint32_t)slot << 28;
            set_wish(slot, NO_WISH);
            func_001598F8(
                (int)SOUND_PLUGIN, PLUGIN_LOAD, class_number, bank, 0, 0, 0, (int)OPENRAC_CODE(LOADED),
                (long long)(int32_t)place(i)
            );
            return;
        }
    }

    /* All are taken. What only the first two use goes to the disc's places, and leaves one free. */
    for (int i = DISC_PLACES; i < DISC_PLACES + COOP_BANKS; i++) {
        for (int first = 0; first < 2; first++) {
            if (doing(i) == HERE && class_of(first, HERO_ITEM) == number(i)
                && !used(number(i), 2, rac4_coop_heroes()) && wish(first) == NO_WISH) {
                set_wish(first, number(i));
                return;
            }
        }
    }
}

static void unload(void) {
    for (int i = DISC_PLACES; i < DISC_PLACES + COOP_BANKS; i++) {
        func_004395C0(place(i));
    }
}

/* 0x00439B28: each tick the places empty and fill. */
void func_00439B28(void) {
    func_00439B28__game();

    if (!rac4_coop_wide() || !(GREF(uint32_t, LOADER) & 1u)) {
        return;
    }

    if (!s_emptying) {
        const int heroes = rac4_coop_heroes();

        keep(heroes);
        let_go(heroes);
        unload();

        for (int slot = 2; slot < heroes; slot++) {
            serve(slot);
        }
    }

    unload();
}

/* 0x00439D28: whether a class's sounds are here or loading; 1 too for a class without a bank. */
int func_00439D28(int class_number) {
    const int here = func_00439D28__game(class_number);

    if (here || !rac4_coop_wide()) {
        return here;
    }

    return place_of(class_number, HERE) >= 0 || place_of(class_number, LOADING) >= 0;
}

/* 0x004399A0: all places are emptied, before a level loads. */
void func_004399A0(void) {
    if (!rac4_coop_wide() || !(GREF(uint32_t, LOADER) & 1u)) {
        func_004399A0__game();
        return;
    }

    s_emptying = 1;
    set_wish(2, NO_WISH);
    set_wish(3, NO_WISH);

    /* As long as the disc waits for its own. */
    for (int left = 120, busy = 1; busy && left > 0; left--) {
        busy = 0;
        func_00157F98();

        for (int i = DISC_PLACES; i < DISC_PLACES + COOP_BANKS; i++) {
            if (doing(i) == HERE) {
                GREF(uint8_t, place(i)) = GOING;
                GREF(int32_t, place(i) + PLACE_PATIENCE) = 1;
            }

            busy |= doing(i) != FREE;
        }

        unload();
    }

    func_004399A0__game();
    s_emptying = 0;
}
