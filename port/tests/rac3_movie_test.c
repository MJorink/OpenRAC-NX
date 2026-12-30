/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Up Your Arsenal's movie entries (host/movie.c) and the on-screen pad's context while one plays
 * (host/touch.c), with a stand-in for the native player. Only Start ends a movie, the title's loop
 * too, so its context has to be the one whose keys and buttons press Start. No disc.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openrac/game_host.h"
#include "openrac/guest.h"

int func_003AFC48(int a, int b, gaddr alloc, int channel, int flag);
int func_003AF890__frontbin(int a, int b, gaddr alloc, int channel, int flag);
int func_L01_004D28B0(int a, int b, gaddr alloc, int channel, int flag);
int rac3_touch(const char** context, const char* hints[OPENRAC_TOUCH_HINTS_MAX]);

static void check(int ok, int line) {
    if (!ok) {
        fprintf(stderr, "rac3 movie check failed at line %d\n", line);
        exit(1);
    }
}

#define CHECK(value) check((value), __LINE__)

static uint8_t memory[0x02000000];
uint8_t* openrac_guest_base = memory;
gaddr openrac_guest_sp = sizeof memory;

gaddr openrac_relocate_level_data(int from, gaddr address) {
    (void)from;
    return address;
}

/* The program loaded, and the mode word of a story level. */
static int overlay;
static uint32_t mode;

int openrac_game_loaded_overlay(void) {
    return overlay;
}

int rac3_level_mode(uint32_t* to) {
    *to = mode;
    return 1;
}

/* Returns the context the on-screen pad has now. */
static const char* context(void) {
    const char* name = NULL;
    const char* hints[OPENRAC_TOUCH_HINTS_MAX];

    CHECK(rac3_touch(&name, hints) >= 0 && name != NULL);

    return name;
}

/* What the movies' lists and the multiplayer maps call, which no movie or place here reaches. */
#define UNUSED(name)                                                                               \
    void name(void) {                                                                              \
        CHECK(0);                                                                                  \
    }
#define UNUSED_RESULT(type, name, ...)                                                             \
    type name(__VA_ARGS__) {                                                                       \
        CHECK(0);                                                                                  \
        return 0;                                                                                  \
    }
UNUSED(func_003A9AF8)
UNUSED(func_0038A8F8)
UNUSED(func_0038A798)
UNUSED(func_0038A3B8__frontbin)
UNUSED_RESULT(int, func_003A9740__frontbin, void)
UNUSED_RESULT(int, func_0038A518__frontbin, void)
UNUSED_RESULT(int, func_L01_004C5E90, void)
UNUSED_RESULT(int, func_L01_004050C0, void)
UNUSED_RESULT(int, func_L01_00404F60, void)
UNUSED_RESULT(float, openrac_game_picture_wider, void)
UNUSED_RESULT(gaddr, rac3_mp_touch_player, void)

int rac3_mp_player_dead(gaddr player) {
    (void)player;
    CHECK(0);
    return 0;
}

void func_0012D938(gaddr channel, gaddr tag) {
    (void)channel, (void)tag;
    CHECK(0);
}

void openrac_frame_list_begin(gaddr root) {
    (void)root;
    CHECK(0);
}

void openrac_frame_anchor(gaddr list_cursor) {
    (void)list_cursor;
    CHECK(0);
}

void openrac_frame_picture(uint32_t id, const float* rect, uint32_t rgba, int blend) {
    (void)id, (void)rect, (void)rgba, (void)blend;
    CHECK(0);
}

void openrac_frame_picture_set(uint32_t id, const uint8_t* rgba, int width, int height) {
    (void)id, (void)rgba, (void)width, (void)height;
    CHECK(0);
}

static int played, skipped;

int openrac_game_play_movie_over(
    uint32_t sector,
    uint32_t bytes,
    int channel,
    int start_skips,
    void (*overlay_list)(const uint8_t* rgba, int width, int height, int blanks)
) {
    CHECK(sector == 11 && bytes == 55 && channel == 3 && start_skips && overlay_list != NULL);
    CHECK(strcmp(context(), "cutscene") == 0);
    ++played;

    return skipped;
}

/* The hero's health on the PAL disc: he is alive. */
#define HERO_HEALTH 0x001A7430u

int main(void) {
    static int (*const ENTRIES[3])(int, int, gaddr, int, int) =
        {func_003AFC48, func_003AF890__frontbin, func_L01_004D28B0};

    /* The title and its menus, a story level in play, and the online menus' program. */
    static const struct {
        int overlay;
        const char* around;
    } PLACES[3] = {{0, "front_end"}, {4, "foot"}, {39, "front_end"}};

    GREF(int32_t, HERO_HEALTH) = 10;

    for (int place = 0; place < 3; ++place) {
        overlay = PLACES[place].overlay;

        for (int entry = 0; entry < 3; ++entry) {
            for (skipped = 0; skipped < 2; ++skipped) {
                CHECK(strcmp(context(), PLACES[place].around) == 0);
                CHECK(ENTRIES[entry](11, 55, 0, 3, 0) == skipped);
                CHECK(strcmp(context(), PLACES[place].around) == 0);
            }
        }
    }

    CHECK(played == 18);

    return 0;
}
