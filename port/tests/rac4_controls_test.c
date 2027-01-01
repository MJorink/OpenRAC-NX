/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's on-screen pad contexts, late camera latch and mouse hooks with no disc: the hero, his
 * camera entry and a vehicle laid out here as the game's code reads them. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../game/rac4-ntsc/host/mouse_cameras.h"
#include "../game/rac4-ntsc/host/rac4_game.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

int rac4_touch(const char** context, const char* hints[OPENRAC_TOUCH_HINTS_MAX]);
void rac4_camera_latch_install(void);
void func_L00_0058E6A8(gaddr camera, gaddr x, gaddr y);
void func_L00_005C2100(gaddr, gaddr, gaddr, gaddr, gaddr, int, int, float);
gaddr func_L05_00468760(gaddr, gaddr, gaddr, gaddr, gaddr, gaddr, gaddr);

float openrac_game_camera_speed = 1.0f;
int (*openrac_game_camera_turn)(uint8_t, float, float*, float[3], unsigned*);

#define HERO 0x00B00000u
#define VEHICLE 0x00B10000u
#define VEHICLE_MOBY_AT 0x00B20000u
#define CAMERA 0x00B30000u
#define CAMERA_DATA 0x00B31000u
#define STICKS 0x00B40000u
#define FREE_LOOK 0x00B50000u

static int in_level, movie;
static int follow_calls, look_calls;

static void check(int ok, int line) {
    if (!ok) {
        fprintf(stderr, "rac4 controls check failed at line %d\n", line);
        exit(1);
    }
}

#define CHECK(value) check((value), __LINE__)

int rac4_in_level(void) {
    return in_level;
}
int rac4_movie_plays(void) {
    return movie;
}
gaddr rac4_hero(void) {
    return in_level ? HERO : 0;
}

/* The game's cosine and sine, for a campaign online's mouse. */
float func_00453928(float angle) {
    return cosf(angle);
}
float func_00453940(float angle) {
    return sinf(angle);
}

/* The game's own reads and turns: a stick at 0.5, and nothing. */
void func_L00_0058E6A8__hooked(gaddr camera, gaddr x, gaddr y) {
    (void)camera;
    GREF(float, x) = 0.5f;
    GREF(float, y) = 0.0f;
}
void func_L00_005C2100__game(gaddr a, gaddr b, gaddr c, gaddr d, gaddr e, int f, int g, float h) {
    (void)a, (void)b, (void)c, (void)d, (void)e, (void)f, (void)g, (void)h;
}
gaddr func_L01_004E8DB0__game(gaddr a, gaddr b, gaddr c, gaddr d, gaddr e, gaddr f, gaddr g, int h) {
    (void)a, (void)b, (void)c, (void)d, (void)e, (void)f, (void)g, (void)h;
    return 7;
}
gaddr func_L05_00468760__game(gaddr a, gaddr b, gaddr c, gaddr d, gaddr e, gaddr f, gaddr g) {
    (void)a, (void)b, (void)c, (void)d, (void)e, (void)f, (void)g;
    return 8;
}
int func_00548DA0(gaddr inventory, int item) {
    (void)inventory;
    return item == 3 || item == 15;
}

static const char* context(void) {
    const char* name = NULL;
    const char* hints[OPENRAC_TOUCH_HINTS_MAX];

    CHECK(rac4_touch(&name, hints) == 0 && hints[0] == NULL);
    return name;
}

#define IS(name) CHECK(strcmp(context(), (name)) == 0)

static void test_contexts(void) {
    IS("front_end");
    /* The title's movie takes Start alone, which a menu's keys never press. */
    movie = 1;
    IS("cutscene");
    movie = 0;
    in_level = 1;
    GREF(float, HERO + HERO_HEALTH) = 50.0f;
    IS("foot");
    GREF(uint8_t, CAMERA_SETTINGS) = 1;
    IS("foot_strafe");
    GREF(float, HERO + HERO_HEALTH) = 0.0f;
    IS("default");
    GREF(int32_t, HERO + HERO_STATE) = 0x33;
    IS("swim");
    GREF(int32_t, HERO + HERO_STATE) = 0x27;
    IS("grind");
    GREF(int32_t, HERO + HERO_STATE) = STATE_VEHICLE;
    GREF(gaddr, HERO + HERO_VEHICLE) = VEHICLE;
    IS("gunner");
    GREF(gaddr, VEHICLE + VEHICLE_DRIVER) = HERO;
    GREF(gaddr, VEHICLE + VEHICLE_MOBY) = VEHICLE_MOBY_AT;
    IS("vehicle");
    GREF(int16_t, VEHICLE_MOBY_AT + MOBY_OCLASS) = CLASS_HOVERBIKE;
    IS("hoverbike");
    GREF(int32_t, GAME_MODE) = MODE_PAUSE;
    IS("menu");
    GREF(int32_t, GAME_MODE) = MODE_OVERLAY;
    IS("dialog");
    GREF(int32_t, GAME_MODE) = MODE_SCENE;
    IS("cutscene");
    GREF(int32_t, GAME_MODE) = MODE_PLAY;
    GREF(int32_t, HERO + HERO_STATE) = 0;
    GREF(uint8_t, CAMERA_SETTINGS) = 0;
}

/* Checks that freezing play for the ring keeps the player's bindings through a page turn. */
static void test_quick_select_context(void) {
    /* Player one's weapon panel and its states (seen in game code: func_004A6AD8). */
    const gaddr panel = 0x00308108u;

    GREF(float, HERO + HERO_HEALTH) = 50.0f;
    GREF(int32_t, GAME_MODE) = MODE_OVERLAY;
    GREF(int32_t, OVERLAY_KIND) = 13;
    GREF(int32_t, panel) = 5;
    IS("foot");
    GREF(uint8_t, CAMERA_SETTINGS) = 1;

    /* The ring opens at 4, turns at 6 and 7 and closes at 8. */
    for (int state = 4; state <= 8; ++state) {
        GREF(int32_t, panel) = state;
        IS("foot_strafe");
    }

    /* Mission results use the same overlay (seen in game code: func_L01_003CB160). */
    GREF(int32_t, panel) = 2;
    IS("dialog");
    GREF(int32_t, panel) = 5;
    GREF(int32_t, OVERLAY_KIND) = 1;
    IS("dialog");
    GREF(int32_t, panel) = 0;
    GREF(int32_t, GAME_MODE) = MODE_PLAY;
    GREF(uint8_t, CAMERA_SETTINGS) = 0;
}

static void follow(uint32_t camera, uint32_t turn, uint32_t tilt, const float up[3]) {
    CHECK(camera == CAMERA && turn == STICKS && tilt == STICKS + 4u && up[2] == 1.0f);
    ++follow_calls;
}

/* The latch's turn is what the camera's spring makes of the stick: stepped by hand here. */
static void test_latch(void) {
    float radians = 0.0f, axis[3] = {0};
    unsigned reads = 0;

    GREF(gaddr, CAMERA + 0x70u) = CAMERA_DATA;
    GREF(float, 0x0022CAE0u + 0x28u) = 1.0f;
    GREF(float, CAMERA_DATA + 0x1E0u + 0x14u) = 0.05f;
    rac4_camera_latch_install();
    CHECK(!openrac_game_camera_turn(0xFF, 1.0f, &radians, axis, &reads) && reads == 0);
    openrac_rac4_set_follow_mouse(follow);
    func_L00_0058E6A8(CAMERA, STICKS, STICKS + 4u);
    CHECK(follow_calls == 1);

    /* Full right, not inverted: -1. The first tick's step is held to the distance, so the value is
     * there at once; two ticks and a half turn 2.5 times the speed. */
    CHECK(openrac_game_camera_turn(0xFF, 2.5f, &radians, axis, &reads) && reads == 1);
    CHECK(axis[2] == 1.0f && fabsf(radians + 0.125f) < 1e-5f);
    GREF(int32_t, 0x00171E78u) = 1;
    CHECK(openrac_game_camera_turn(0xFF, 1.0f, &radians, axis, &reads) && radians > 0.0f);
    CHECK(!openrac_game_camera_turn(0x90, 1.0f, &radians, axis, &reads));

    /* Held still by the game, or the hero stunned. */
    GREF(int32_t, CAMERA_DATA + 0x1F0u) = 1;
    CHECK(!openrac_game_camera_turn(0xFF, 1.0f, &radians, axis, &reads));
    GREF(int32_t, CAMERA_DATA + 0x1F0u) = 0;
    GREF(int16_t, HERO + 0x402u) = 5;
    CHECK(!openrac_game_camera_turn(0xFF, 1.0f, &radians, axis, &reads));
    GREF(int16_t, HERO + 0x402u) = 0;

    /* Another player's camera is his own; the sensitivity scales a stick that moved. */
    GREF(int32_t, CAMERA + 0x94u) = 1;
    func_L00_0058E6A8(CAMERA, STICKS, STICKS + 4u);
    CHECK(follow_calls == 1);
    GREF(int32_t, CAMERA + 0x94u) = 0;
    GREF(gaddr, 0x0022CBD0u + 0x134u) = 0x00B60000u;
    GREF(float, 0x00B60100u) = 0.5f;
    openrac_game_camera_speed = 1.5f;
    func_L00_0058E6A8(CAMERA, STICKS, STICKS + 4u);
    CHECK(GREF(float, STICKS) == 0.75f);
}

static void look(uint32_t state) {
    CHECK(state == FREE_LOOK);
    ++look_calls;
}

static int gun(float* left, float* down) {
    *left = 0.5f;
    *down = 0.25f;
    return 1;
}

static void test_mouse(void) {
    int32_t items[8], held = 0;

    openrac_rac4_set_free_look(look);
    func_L00_005C2100(FREE_LOOK, 0, 0, 0, 0, -1, 0, 1.0f);
    func_L00_005C2100(FREE_LOOK, 0, 0, 0, 0, -1, 1, 1.0f); /* held still */
    GREF(int32_t, FREE_LOOK + 0x138u) = 1;
    func_L00_005C2100(FREE_LOOK, 0, 0, 0, 0, -1, 0, 1.0f); /* the second player's */
    CHECK(look_calls == 1);

    openrac_rac4_set_gun_mouse(gun);
    CHECK(!openrac_rac4_gun_turned());
    CHECK(func_L05_00468760(0, 0, HERO, STICKS, 0, STICKS + 8u, 0) == 8);
    CHECK(GREF(float, STICKS) == 1.25f && GREF(float, STICKS + 8u) == 0.25f);
    CHECK(func_L05_00468760(0, 0, VEHICLE, STICKS, 0, STICKS + 8u, 0) == 8);
    CHECK(GREF(float, STICKS) == 1.25f);
    CHECK(openrac_rac4_gun_turned() && openrac_rac4_gun_turned() && openrac_rac4_gun_turned());
    CHECK(!openrac_rac4_gun_turned());

    GREF(gaddr, HERO + HERO_INVENTORY) = 0x001D3F90u;
    GREF(int32_t, HERO + HERO_HELD) = 3;
    GREF(int32_t, 0x003D17A0u) = 2;
    GREF(int32_t, 0x003D17A4u) = 3;
    CHECK(openrac_rac4_quick_select(items, &held) && items[0] == 0 && items[1] == 3 && held == 3);
    CHECK(!openrac_rac4_equip(2) && openrac_rac4_equip(15));
    CHECK(GREF(int32_t, HERO + 0x26A4u) == 15 && GREF(int32_t, HERO + 0x26BCu) == 1);
    CHECK(!openrac_rac4_equip(3)); /* one switch at a time */
}

int main(void) {
    openrac_guest_ram_size = 0x02000000u;
    openrac_guest_base = calloc(1, openrac_guest_ram_size);
    CHECK(openrac_guest_base != NULL);
    test_contexts();
    test_quick_select_context();
    test_latch();
    test_mouse();
    free(openrac_guest_base);
    return 0;
}
