/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Names over 24 players' heads (mp_names.c): kept apart, the nearest first, all put back. */
#include <stdio.h>
#include <stdlib.h>

#include "../game/rac3-pal/host/mp_names.c"

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "%d: %s\n", __LINE__, #condition);                                     \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

#define HEROES 0x100000u
#define MOBYS 0x200000u
#define NAMES 0x300000u

static _Alignas(16) uint8_t memory[0x400000];
uint8_t* openrac_guest_base = memory;
static gaddr table[24];
static int slots = 24, calls, drawn;
static float room;
static float highest;

int rac3_mp_wide_slots(void) {
    return slots;
}

gaddr rac3_mp_wide_player(int slot) {
    return table[slot];
}

void rac3_mp_wide_set_player(int slot, gaddr hero) {
    table[slot] = hero;
}

int rac3_mp_wide_in_sight(int view, int slot) {
    return view == 0 && slot != 5;
}

gaddr rac3_mp_wide_settings(uint32_t offset, int slot) {
    return NAMES + offset + 16u * (uint32_t)slot;
}

/* Looking along x from the origin of the players' square. */
int mp_ping_camera(PingCamera* c) {
    *c = (PingCamera){.eye = {100, 100, 100},
                      .forward = {1, 0, 0},
                      .left = {0, 1, 0},
                      .up = {0, 0, 1}};
    c->tx = 0.8f;
    c->ty = 0.6f;
    c->width = 512;
    c->height = 448;
    c->out = 85;

    return 1;
}

void openrac_ui_room(float side) {
    room = side;
}

static void draw(gaddr moby) {
    CHECK(moby == MOBYS);
    CHECK(room == 85); /* No name may lose its ends at a wide picture's sides. */
    calls++;
    drawn = 0;
    highest = 0.0f;

    for (int i = 1; i < 24; i++) {
        if (table[i] != 0) {
            const float z = GREF(float, table[i] + HERO_POSITION + 8);

            drawn++;
            highest = z > highest ? z : highest;
        }
    }
}

static void check_places(void) {
    /* Four in one spot: the one aimed at keeps its place, the nearest two go up, the last goes. */
    MpName names[4] = {
        {200, 100, 30, 9, 0, 0, 0},
        {202, 100, 30, 5, 0, 0, 0},
        {198, 100, 30, 20, 1, 0, 0},
        {200, 100, 30, 7, 0, 0, 0},
    };

    mp_names_place(names, 4);
    CHECK(names[2].shown && names[2].up == 0);
    CHECK(names[1].shown && names[1].up == NAME_STEP);
    CHECK(names[3].shown && names[3].up == NAME_STEP * 2);
    CHECK(!names[0].shown);

    /* Side by side: none moves. */
    MpName apart[2] = {{100, 100, 30, 5, 0, 0, 0}, {161, 100, 30, 6, 0, 0, 0}};

    mp_names_place(apart, 2);
    CHECK(apart[0].shown && apart[1].shown && !apart[0].up && !apart[1].up);

    /* A name on screen stays before one a little nearer. */
    MpName kept[2] = {{100, 100, 30, 10, 0, 1, 0}, {100, 100, 30, 9.5f, 0, 0, 0}};

    mp_names_place(kept, 2);
    CHECK(kept[0].up == 0 && kept[1].up == NAME_STEP);
}

int main(void) {
    check_places();

    for (int i = 0; i < 24; i++) {
        table[i] = HEROES + 0x4000u * (uint32_t)i;
        GREF(gaddr, table[i] + HERO_MOBY) = MOBYS + 0x100u * (uint32_t)i;
        GREF(float, MOBYS + 0x100u * (uint32_t)i + MOBY_UP + 8) = 1.0f;
        /* All in one heap, ten units ahead. */
        GREF(float, table[i] + HERO_POSITION) = 110.0f + 0.1f * (float)i;
        GREF(float, table[i] + HERO_POSITION + 4) = 100.0f;
        GREF(float, table[i] + HERO_POSITION + 8) = 99.0f;
        snprintf((char*)G(NAMES + 16u * (uint32_t)i), 16, "Player %d", i);
    }

    mp_names_draw(MOBYS, draw);
    /* Slot 5 was out of sight, so the game looks for itself. */
    CHECK(calls == 1 && drawn == 4 && highest > 99.5f && highest < 101.0f);

    for (int i = 0; i < 24; i++) {
        CHECK(table[i] == HEROES + 0x4000u * (uint32_t)i);
        CHECK(GREF(float, table[i] + HERO_POSITION + 8) == 99.0f);
    }

    slots = 8;
    mp_names_draw(MOBYS, draw);
    CHECK(calls == 2 && drawn == 23 && highest == 99.0f && room == 0);

    return 0;
}
