/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * host/coop_banks.c: three and four heroes' weapons have their sounds, whoever holds what. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coop_heroes.h"
#include "coop_store.h"
#include "rac4_game.h"

#define CHECK(x) \
    do { \
        if (!(x)) { \
            fprintf(stderr, "coop_banks:%d: %s\n", __LINE__, #x); \
            exit(1); \
        } \
    } while (0)

#define LOADER 0x0020B9C0u
#define PLACE(i) ((i) < 3 ? LOADER + 0x14u + 0x10u * (gaddr)(i) : 0x01800000u + 0x10u * (gaddr)((i) - 3))
#define HERO(i) (0x01900000u + 0x4000u * (gaddr)(i))
#define SOUNDS(c) (0x01A00000u + 0x1000u * (gaddr)(c))
#define ITEM_CLASS(item) (0x100 + (item))

uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = GUEST_RAM_SIZE;
gaddr openrac_relocate_low = 0x21E180, openrac_relocate_high = 0x780000;

static int heroes, loads, bank[16], next_bank;
static struct { gaddr place; int number; } coming[8];
static int waiting;

gaddr openrac_relocate_data(gaddr at) { return at; }
gaddr openrac_relocate_code(gaddr at) { return at; }
gaddr rac4_coop_banks(void) { return 0x01800000u; }
int rac4_coop_heroes(void) { return heroes; }
int rac4_coop_wide(void) { return heroes > 2; }
gaddr rac4_coop_hero(int slot) { return HERO(slot); }

gaddr func_00548D28(int item, int which) {
    (void)which;
    return 0x01B00000u + 0x40u * (gaddr)item;
}

static uint32_t* word(int i) { return &GREF(uint32_t, PLACE(i)); }

/* The library: a bank comes at the next look, and a class's sounds become its own. */
int func_001598F8(int a, int b, int number, int id, int c, int d, int e, int f, long long at) {
    (void)a, (void)b, (void)id, (void)c, (void)d, (void)e, (void)f;
    CHECK(waiting < 8);
    coming[waiting].place = (gaddr)at;
    coming[waiting++].number = number;
    loads++;
    return 0;
}

int func_00157F98(void) {
    for (int k = 0; k < waiting; k++) {
        const gaddr at = coming[k].place;
        const int id = GREF(uint32_t, at) >> 8 & 15, c = coming[k].number - 0x100;

        bank[id] = ++next_bank;
        GREF(uint8_t, at) = 5;

        for (int sound = 0; sound < 2; sound++) {
            GREF(int32_t, SOUNDS(c) + 0x40u + 0x20u * (gaddr)sound + 0x1Cu) = id;
        }
    }
    waiting = 0;
    return 0;
}

void func_004395C0(gaddr at) {
    if (GREF(uint8_t, at) == 1 || GREF(uint8_t, at) == 2) {
        bank[GREF(uint32_t, at) >> 8 & 15] = 0;
        GREF(uint32_t, at) = 0xFFFFF000u | (GREF(uint32_t, at) & 0xF00u);
    }
}

/* The disc's loader, for its two. */
void func_00439B28__game(void) {
    func_00157F98();

    for (int user = 0; user < 2; user++) {
        int16_t* const asked = &GREF(int16_t, LOADER + 4u + 2u * (gaddr)user);
        int empty = -1, old = -1;

        for (int i = 0; i < 3 && *asked != -1; i++) {
            if (empty < 0 && (uint8_t)*word(i) == 0) {
                empty = i;
            } else if (old < 0 && (uint8_t)*word(i) == 5 && (int)(*word(i) >> 28) == user) {
                old = i;
            }
        }
        if (empty >= 0) {
            const int number = *asked;

            *word(empty) = 4u | (uint32_t)empty << 8 | (uint32_t)number << 12 | (uint32_t)user << 28;
            func_001598F8(0, 0, number, empty, 0, 0, 0, 0, PLACE(empty));
            *asked = -1;
        }
        if (old >= 0) {
            GREF(uint8_t, PLACE(old)) = 1;
        }
    }
    for (int i = 0; i < 3; i++) {
        func_004395C0(PLACE(i));
    }
}

int func_00439D28__game(int number) {
    for (int i = 0; i < 3; i++) {
        const int state = (uint8_t)*word(i);

        if ((int32_t)(*word(i) << 4) >> 16 == number && (state == 4 || state == 5)) {
            return 1;
        }
    }
    return 0;
}

void func_00439B28(void);
int func_00439D28(int number);
void func_004399A0(void);

void func_004399A0__game(void) {
    GREF(int16_t, LOADER + 4u) = GREF(int16_t, LOADER + 6u) = -1;
    for (int k = 0; k < 4; k++) {
        for (int i = 0; i < 3; i++) {
            if ((uint8_t)*word(i)) {
                GREF(uint8_t, PLACE(i)) = 1;
            }
        }
        func_00439B28();
    }
}

static int held(int slot) { return GREF(int32_t, HERO(slot) + 0x2318u); }

/* A tick: who waits asks, and has his weapon a tick after its sounds are there. */
static void tick(void) {
    func_00439B28();

    for (int slot = 0; slot < heroes; slot++) {
        int32_t* const wants = &GREF(int32_t, HERO(slot) + 0x26D4u);
        int32_t* const next = &GREF(int32_t, HERO(slot) + 0x268Cu);

        if (*next && *next != held(slot)) {
            GREF(int32_t, HERO(slot) + 0x2318u) = *next;
        }
        if (*wants) {
            if (func_00439D28(ITEM_CLASS(*wants))) {
                *next = *wants;
                *wants = 0;
            } else {
                GREF(int16_t, LOADER + 4u + 2u * (gaddr)slot) = (int16_t)ITEM_CLASS(*wants);
            }
        }
    }
}

static void take(int slot, int item) { GREF(int32_t, HERO(slot) + 0x26D4u) = item; }

/* All have what they asked for, and each weapon's sounds are in a bank that is there. */
static void settled(const int* items) {
    for (int t = 0; t < 30; t++) {
        tick();
    }
    for (int slot = 0; slot < heroes; slot++) {
        CHECK(held(slot) == items[slot]);
        for (int sound = 0; sound < 2; sound++) {
            const int id =
                GREF(int32_t, SOUNDS(items[slot]) + 0x40u + 0x20u * (gaddr)sound + 0x1Cu);

            CHECK(id >= 0 && id < 8 && id != 3 && bank[id]);
        }
    }
}

static void start(int count) {
    heroes = count;
    waiting = 0;
    memset(G(LOADER), 0, 0x44);
    memset(G(PLACE(3)), 0, 0x40);
    memset(G(HERO(0)), 0, 0x10000);
    memset(bank, 0, sizeof bank);
    GREF(uint32_t, LOADER) = 1;
    GREF(int16_t, LOADER + 4u) = GREF(int16_t, LOADER + 6u) = -1;

    for (int i = 0; i < 3; i++) {
        *word(i) = (uint32_t)i << 8;
    }
    for (int item = 1; item < 12; item++) {
        GREF(int16_t, func_00548D28(item, 0) + 0x20u) = (int16_t)ITEM_CLASS(item);
        GREF(int32_t, 0x0020BA10u + 0xCu * (gaddr)item + 8u) = ITEM_CLASS(item);
        GREF(uint8_t, 0x00243750u + (gaddr)ITEM_CLASS(item)) = (uint8_t)item;
        GREF(gaddr, 0x00242C00u + 4u * (gaddr)item) = SOUNDS(item);
        GREF(uint8_t, SOUNDS(item) + 0xDu) = 2;
        GREF(gaddr, SOUNDS(item) + 0x28u) = SOUNDS(item) + 0x40u;
    }
}

int main(void) {
    openrac_guest_base = calloc(1, GUEST_RAM_SIZE);
    CHECK(openrac_guest_base);

    /* Each his own; the same for all; and one after the other through all of them. */
    for (int count = 3; count <= 4; count++) {
        start(count);
        int items[4] = {1, 2, 3, 4};

        for (int slot = 0; slot < count; slot++) {
            take(slot, items[slot]);
        }
        settled(items);

        for (int slot = 0; slot < count; slot++) {
            take(slot, items[slot] = 5);
        }
        settled(items);

        unsigned seed = 7;

        for (int round = 0; round < 3000; round++) {
            for (int slot = 0; slot < count; slot++) {
                seed = seed * 1103515245u + 12345u;
                if (seed >> 16 & 1) {
                    take(slot, items[slot] = 1 + (int)(seed >> 18) % 11);
                }
            }
            if (round & 1) {
                settled(items);
            }
            tick();
        }

        /* Another level: everything is let go, and nothing is loaded again meanwhile. */
        settled(items);
        const int before = loads;

        func_004399A0();
        CHECK(loads == before);
        for (int id = 0; id < 8; id++) {
            CHECK(!bank[id]);
        }
    }

    /* Two are the disc's: the port's places stay empty. */
    start(2);
    const int two[2] = {1, 2};

    take(0, 1);
    take(1, 2);
    settled(two);
    for (int i = 3; i < 7; i++) {
        CHECK(*word(i) == 0);
    }
    CHECK(func_00439D28(ITEM_CLASS(9)) == 0);

    free(openrac_guest_base);
    puts("rac4 coop banks: each hero's weapon has its sounds, and they go with the level");
    return 0;
}
