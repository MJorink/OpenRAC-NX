/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The skins' models on the port's pages (host/skin_model.c) and a change of level: the change begins
 * the pool of the models' joints anew, and the loading screen after it throws away what the window
 * still holds. A model from before the change would be looked for in the new pool for good. */
#include <stdio.h>
#include <stdlib.h>

#include "../game/rac4-ntsc/host/mp_match.h"
#include "../game/rac4-ntsc/host/rac4_game.h"
#include "../game/rac4-ntsc/host/skin_model.h"
#include "openrac/guest.h"

#define SKINS 0x00223240u
#define MODELS 0x00266A88u
#define FRAMES 0x0022218Cu
#define SLOTS 8

uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = 0x02000000u;
gaddr openrac_relocate_low, openrac_relocate_high;

static uint32_t program = 1;
static int pool, pool_of[SLOTS], drawn, lost;

#define CHECK(value) check((value), __LINE__)

static void check(int ok, int line) {
    if (!ok) {
        fprintf(stderr, "rac4 skin model check failed at line %d\n", line);
        exit(1);
    }
}

gaddr openrac_relocate_data(gaddr address) {
    return address;
}

uint32_t rac4_program_loads(void) {
    return program;
}

enum mp_match_phase rac4_mp_match_phase(void) {
    return MATCH_NONE;
}

/* func_0046D668: the window's models go, each out of the pool it is in. */
static void empty_window(void) {
    for (int i = 0; i < SLOTS; ++i) {
        lost += GREF(gaddr, MODELS + 4u * i) != 0 && pool_of[i] != pool;
        GREF(gaddr, MODELS + 4u * i) = 0;
    }
}

void func_L00_00717E48(int slot) {
    (void)slot;
}

void func_L00_00717C68(void) {
    empty_window();
}

void func_L00_00717EC8(void) {
    for (int i = 0; i < 4; ++i) {
        if (GREF(int32_t, SKINS + 4u * i) >= 0) {
            GREF(gaddr, MODELS + 4u * i) = 0x00900000u + 0x100u * (gaddr)i;
            pool_of[i] = pool;
        }
    }
}

void func_L00_007180A0(int team, int slot) {
    (void)team, (void)slot;
}

void func_L00_007180F8(void) {}

void func_0046D6A8(int left, int right, int top, int bottom) {
    (void)left, (void)right, (void)top, (void)bottom;
}

void func_0046D860(void) {
    ++drawn;
}

static int held(void) {
    int n = 0;

    for (int i = 0; i < SLOTS; ++i) {
        n += GREF(gaddr, MODELS + 4u * i) != 0;
    }

    return n;
}

/* A frame of a page with one skin. */
static void frame(void) {
    static const float area[4] = {100.0f, 50.0f, 300.0f, 350.0f};

    ++GREF(int32_t, FRAMES);
    const int before = drawn;
    const int shown = rac4_skin_draw(0, 3, 1, area);

    CHECK(shown == (drawn > before));
}

/* The change of level: a new pool, then the loading screen's own model in an empty window. */
static void change_level(void) {
    ++pool;
    empty_window();
}

int main(void) {
    openrac_guest_base = calloc(1, openrac_guest_ram_size);
    CHECK(openrac_guest_base != NULL);

    frame();
    CHECK(held() == 1 && drawn == 1);

    /* Between the pages. */
    rac4_skin_close();
    CHECK(held() == 0);
    frame();
    frame();
    CHECK(held() == 1 && drawn == 3);

    /* The page stays up for some frames after the level is asked for. */
    rac4_skin_leave();
    CHECK(held() == 0);
    frame();
    frame();
    CHECK(held() == 0 && drawn == 3);
    change_level();
    CHECK(lost == 0);

    /* Back in the menus: another program, and the models are there again. */
    ++program;
    frame();
    CHECK(held() == 1 && drawn == 4);

    /* A page of the disc's holds one, and the port's never opened. */
    rac4_skin_close();
    GREF(gaddr, MODELS) = 0x00900000u;
    GREF(int32_t, SKINS) = 5;
    pool_of[0] = pool;
    rac4_skin_leave();
    CHECK(held() == 0 && GREF(int32_t, SKINS) == -1);
    change_level();
    CHECK(lost == 0);

    /* The way it went wrong: nobody lets go before the change. */
    ++program;
    frame();
    change_level();
    CHECK(lost == 1);

    free(openrac_guest_base);

    return 0;
}
