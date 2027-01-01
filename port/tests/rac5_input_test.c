/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Size Matters' cameras under the mouse, its menus under the pointer and its remembered options
 * (game/rac5-ntsc/host: camera_look.c, camera_distance.c, menu_mouse.c, menu_grids.c, options.c) on
 * made-up records in game memory. The game's own functions, which those pieces wrap, are stand-ins
 * here. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game/rac5-ntsc/host/draw.h"
#include "game/rac5-ntsc/host/game_state.h"
#include "game/rac5-ntsc/host/look.h"
#include "game/rac5-ntsc/host/menu_mouse.h"
#include "game_protos.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #c);                         \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

/* LEVEL_01's data, where camera_look.c looks for it. */
#define LEVEL 0x00D4B380u
#define FRAME_COUNT (LEVEL + 0x001F3FB8u)
#define CAMERA (LEVEL + 0x0022BB80u)
#define CAMERA_NOW (LEVEL + 0x001EF254u)
#define HERO (LEVEL + 0x00235140u)
#define PLAY_OPTIONS (RAC5_SETTINGS + 0x1940u)

/* A place for the lists of the menus. */
#define LIST 0x00300000u
#define ROWS 0x00300100u
#define ROW(i) (0x00300200u + 0x100u * (uint32_t)(i))

/* 65536ths of a whole turn in radians. */
#define RADIANS(parts) ((float)(parts) * 6.28318531f / 65536.0f)
#define NEAR(a, b) (fabsf((a) - (b)) < 0.0001f)

/* ---- The program's side ---- */

/* The game's memory, whose stack is in the middle of it here. */
static uint8_t memory[GUEST_RAM_SIZE];
uint8_t* openrac_guest_base = memory;
gaddr openrac_guest_sp = 0x00500000u;

gaddr openrac_guest_frame(uint32_t size) {
    openrac_guest_sp -= (size + 15u) & ~15u;
    return openrac_guest_sp;
}

/* LEVEL_01 is loaded: its addresses are its own. */
gaddr openrac_relocate_level_data(int from, gaddr address) {
    CHECK(from == 1);
    return address;
}

/* No weapon slows the view here. */
openrac_host_fn openrac_guest_function(gaddr address) {
    (void)address;
    CHECK(0);
    return NULL;
}

float openrac_game_camera_speed = 1.0f;

/* The player's Camera distance, as the port gives it. */
static float distance_now = 1.0f;

float openrac_game_camera_distance(void) {
    return distance_now;
}

int openrac_game_language = 1;
unsigned openrac_game_languages;
void (*openrac_game_on_frame)(unsigned frame);

/* The options remembered, by key; as many as options.c has. */
static struct {
    char key[40];
    int value;
} kept[20];

static int kept_count;

/* The place of `key`, or -1. */
static int kept_at(const char* key) {
    /* In the order they were set. */
    for (int i = 0; i < kept_count; ++i) {
        /* This one. */
        if (strcmp(kept[i].key, key) == 0) {
            return i;
        }
    }

    return -1;
}

int openrac_game_option(const char* key, int fallback) {
    const int at = kept_at(key);

    return at >= 0 ? kept[at].value : fallback;
}

void openrac_game_set_option(const char* key, int value) {
    int at = kept_at(key);

    /* A new one. */
    if (at < 0) {
        CHECK(kept_count < 20 && strlen(key) < sizeof(kept[0].key));
        at = kept_count++;
        strcpy(kept[at].key, key);
    }

    kept[at].value = value;
}

/* The module that is loaded, which is LEVEL_01 but where a test says something else, in the mode
 * the test says. */
static int module_now = 1;

int openrac_game_loaded_overlay(void) {
    return module_now;
}

int rac5_in_level(void) {
    return 1;
}

int rac5_level_for_two(void) {
    return module_now >= RAC5_MODULE_TWO_FIRST && module_now <= RAC5_MODULE_TWO_LAST;
}

static uint32_t mode_now = RAC5_MODE_PLAY;

int rac5_mode(uint32_t* mode) {
    *mode = mode_now;

    return 1;
}

/* Whether the game goes over a network. */
static int in_coop;

int rac5_coop_on(void) {
    return in_coop;
}

/* ---- The game's own functions ---- */

void func_L01_00D4FEA8__game(void) {
    /* A full push of the right stick. */
    GREF(float, CAMERA + 0x274u) = 0.05f;
}

void func_L01_00D514E0__game(void) {}

void func_L01_00D51268__game(void) {}

void func_L01_00DB4538__game(gaddr hero) {
    (void)hero;
}

/* The follow camera's distance and height, each a track: a value, its rate and its target. */
#define RADIUS 0x78u
#define HEIGHT 0x8Cu

/* One of them eases to its target, by no more than its rate. */
static void step_track(gaddr track) {
    const float left = GREF(float, track + 8u) - GREF(float, track);
    const float rate = GREF(float, track + 4u);

    GREF(float, track) =
        fabsf(left) <= rate ? GREF(float, track + 8u) : GREF(float, track) + copysignf(rate, left);
}

void func_L01_00D4F968__game(void) {
    step_track(GREF(gaddr, CAMERA_NOW) + RADIUS);
    step_track(GREF(gaddr, CAMERA_NOW) + HEIGHT);
}

/* One of them is where it should be, and rests. */
static void reset_track(gaddr track) {
    GREF(float, track) = GREF(float, track + 8u);
    GREF(float, track + 4u) = 0.0f;
}

void func_L01_00D4DA68__game(void) {
    reset_track(GREF(gaddr, CAMERA_NOW) + RADIUS);
    reset_track(GREF(gaddr, CAMERA_NOW) + HEIGHT);
}

int func_L01_00E04A28__game(gaddr list, int pressed) {
    (void)list;
    return pressed;
}

/* The pictures of a page are from this element on, side by side here. */
#define PICTURE_FIRST 0x1D8u
#define PICTURE_STEP 45u
#define PICTURE_SIZE 32
#define PICTURE_LEFT(element) ((int32_t)(PICTURE_STEP * ((element) - PICTURE_FIRST)))
#define PICTURE_X(element) ((float)PICTURE_LEFT(element) + 16.0f)
#define PICTURE_Y 110.0f

/* An element's box: a row of a list is `element` pixels down, in the middle of the screen. */
int func_L01_00DF9A88(unsigned int element, gaddr box, float time) {
    (void)time;

    /* A picture. */
    if (element >= PICTURE_FIRST) {
        GREF(int32_t, box) = PICTURE_LEFT(element);
        GREF(int32_t, box + 4u) = 100;
        GREF(int32_t, box + 8u) = PICTURE_LEFT(element) + PICTURE_SIZE;
        GREF(int32_t, box + 12u) = 100 + PICTURE_SIZE;
        return 1;
    }

    GREF(int32_t, box) = 200;
    GREF(int32_t, box + 4u) = (int32_t)element;
    GREF(int32_t, box + 8u) = 280;
    GREF(int32_t, box + 12u) = (int32_t)element + 16;

    return 1;
}

static int sounds;
static int refreshed;

/* The texts of the weapons and the gadgets begin again; so does a glow. */
void func_L01_00E1E520(void) {
    ++refreshed;
}

void func_L01_00E0CAA0(void) {
    ++refreshed;
}

void func_L01_00DFDF60(gaddr glow) {
    (void)glow;
}

/* The page for another player's code: what of it is under the pointer (room_menu.c). */
static int room_answers = RAC5_MENU_NO_LIST;

int rac5_menu_room(int moved, int clicked, float x, float y) {
    (void)moved;
    (void)clicked;
    (void)x;
    (void)y;

    return room_answers;
}

int func_L01_00E013A0(int sound) {
    (void)sound;
    return ++sounds;
}

/* As the game: nothing when they are there and nobody asks for new ones. */
void func_L01_00D72448__game(gaddr settings, int anew) {
    /* Already there. */
    if (GREF(uint8_t, settings) != 0 && !anew) {
        return;
    }

    memset(G(settings + 8u), 0, 0x50);
    GREF(int32_t, settings + 0x18u) = 200;
    GREF(int32_t, settings + 0x1Cu) = 255;
    GREF(float, settings + 0x28u) = 1.0f;
    GREF(float, settings + 0x2Cu) = -1.0f;
    GREF(float, settings + 0x30u) = 1.0f;
    GREF(float, settings + 0x34u) = 1.0f;
    GREF(uint8_t, settings) = 1;
}

/* ---- The cameras ---- */

/* What the mouse does in every frame. */
static rac5_look mouse;

static void mouse_look(int player, rac5_look* look) {
    CHECK(player == 0);
    look->left = mouse.left;
    look->down = mouse.down;
}

/* Another answer, for the second player. */
static void other_look(int player, rac5_look* look) {
    look->left = player == 1 ? 1000 : 0;
}

/* The follow camera of player `player` in the order of the game; `again` for a second try. */
static void step_follow(int player, int again) {
    GREF(int32_t, FRAME_COUNT) += again ? 0 : 1;
    GREF(gaddr, CAMERA_NOW) = CAMERA + 0x1CC0u * (uint32_t)player;
    func_L01_00D4FEA8();
    func_L01_00D514E0();
    func_L01_00D51268();
}

/* A follow camera that the player may turn and tilt. */
static void free_camera(int player) {
    const gaddr camera = CAMERA + 0x1CC0u * (uint32_t)player;

    memset(G(camera), 0, 0x1CC0);
    GREF(uint64_t, camera + 0x40u) = 0x400u | 0x800u;
    GREF(int32_t, camera + 0xB0u) = 2;
    GREF(int32_t, camera + 0xC4u) = 2;
}

static void follow_camera(void) {
    free_camera(0);
    mouse = (rac5_look){.left = 1000, .down = -500};
    rac5_look_set_source(mouse_look);
    step_follow(0, 0);
    CHECK(NEAR(GREF(float, CAMERA + 0xA0u), RADIANS(1000)));
    CHECK(NEAR(GREF(float, CAMERA + 0x354u), RADIANS(1000)));
    CHECK(NEAR(GREF(float, CAMERA + 0xB4u), RADIANS(-500)));
    CHECK(GREF(float, CAMERA + 0x14Cu) == 0.0f);
    /* The game keeps it where the player left it. */
    CHECK((GREF(uint64_t, CAMERA + 0x40u) & 0x30u) == 0x30u);
    CHECK(GREF(int32_t, CAMERA + 0x284u) == GREF(int32_t, FRAME_COUNT));

    /* The hero who strafes turns with it, and the mirrored picture turns it the other way. */
    GREF(uint64_t, CAMERA + 0x40u) |= 0x80000u;
    GREF(uint32_t, PLAY_OPTIONS) = 1u << 4;
    step_follow(0, 0);
    CHECK(NEAR(GREF(float, CAMERA + 0xA0u), 0.0f));
    CHECK(NEAR(GREF(float, CAMERA + 0x14Cu), RADIANS(-1000)));
    GREF(uint32_t, PLAY_OPTIONS) = 0;

    /* A tilt ends at the game's limit, and past half a turn the angle begins again. */
    mouse = (rac5_look){.left = 32000, .down = 32000};
    step_follow(0, 0);
    step_follow(0, 0);
    CHECK(NEAR(GREF(float, CAMERA + 0xB4u), 1.30899704f));
    CHECK(NEAR(GREF(float, CAMERA + 0xA0u), RADIANS(64000 - 65536)));

    /* A scene has it: neither may turn. */
    mouse = (rac5_look){.left = 1000, .down = 1000};
    free_camera(0);
    GREF(uint64_t, CAMERA + 0x40u) = 0;
    step_follow(0, 0);
    CHECK(GREF(float, CAMERA + 0xA0u) == 0.0f && GREF(float, CAMERA + 0xB4u) == 0.0f);
}

/* The sensitivity of the stick above 100 %. */
static void stick_speed(void) {
    free_camera(0);
    mouse = (rac5_look){0};
    step_follow(0, 0);
    CHECK(NEAR(GREF(float, CAMERA + 0x274u), 0.05f));
    openrac_game_camera_speed = 1.5f;
    step_follow(0, 0);
    CHECK(NEAR(GREF(float, CAMERA + 0x274u), 0.075f));
    openrac_game_camera_speed = 1.0f;
}

/* Whether player `player`'s camera stands so far and so high, with the game's own targets. */
static int stands_at(int player, float radius, float height) {
    const gaddr camera = CAMERA + 0x1CC0u * (uint32_t)player;

    return NEAR(GREF(float, camera + RADIUS), radius) && NEAR(GREF(float, camera + HEIGHT), height)
           && GREF(float, camera + RADIUS + 8u) == 3.0f
           && GREF(float, camera + HEIGHT + 8u) == 0.7f;
}

/* The player's Camera distance. */
static void camera_distance(void) {
    /* Both players' cameras as the game starts them. */
    for (int player = 0; player < 2; ++player) {
        const gaddr camera = CAMERA + 0x1CC0u * (uint32_t)player;

        free_camera(player);
        GREF(float, camera + RADIUS + 8u) = 3.0f;
        GREF(float, camera + HEIGHT + 8u) = 0.7f;
        GREF(gaddr, CAMERA_NOW) = camera;
        func_L01_00D4DA68();
        CHECK(stands_at(player, 3.0f, 0.7f));
    }

    /* A camera at rest follows the slider in its next step, by the angle it had. */
    GREF(gaddr, CAMERA_NOW) = CAMERA;
    distance_now = 1.5f;
    func_L01_00D4F968();
    CHECK(stands_at(0, 4.5f, 0.9f));
    CHECK(stands_at(1, 3.0f, 0.7f));
    func_L01_00D4F968();
    CHECK(stands_at(0, 4.5f, 0.9f));

    /* One that moves gets there at its own speed. */
    GREF(float, CAMERA + RADIUS + 4u) = 1.0f;
    distance_now = 2.0f;
    func_L01_00D4F968();
    CHECK(stands_at(0, 5.5f, 1.1f));
    func_L01_00D4F968();
    CHECK(stands_at(0, 6.0f, 1.1f));

    /* A reset puts it there at once, nearer too. */
    distance_now = 0.5f;
    func_L01_00D4DA68();
    CHECK(stands_at(0, 1.5f, 0.5f));
    distance_now = 2.0f;
    func_L01_00D4F968();
    CHECK(stands_at(0, 6.0f, 1.1f));

    /* Two computers in one game have the game's own. */
    in_coop = 1;
    func_L01_00D4F968();
    CHECK(GREF(float, CAMERA + RADIUS) == 3.0f && GREF(float, CAMERA + HEIGHT) == 0.7f);
    in_coop = 0;
    func_L01_00D4F968();
    CHECK(stands_at(0, 6.0f, 1.1f));

    /* And so does 100 %, to the last bit. */
    distance_now = 1.0f;
    func_L01_00D4F968();
    CHECK(GREF(float, CAMERA + RADIUS) == 3.0f && GREF(float, CAMERA + HEIGHT) == 0.7f);
}

/* The hero's own view has the angles while it is up, and the camera behind him none. */
static void own_view(void) {
    free_camera(0);
    mouse = (rac5_look){.left = 1000, .down = 1000};
    CHECK(!rac5_looks_around(0));
    GREF(int32_t, FRAME_COUNT) += 1;
    func_L01_00DB4538(HERO);
    CHECK(rac5_looks_around(0));
    CHECK(NEAR(GREF(float, HERO + 0xF2Cu), RADIANS(1000)));
    CHECK(NEAR(GREF(float, HERO + 0xF3Cu), RADIANS(1000)));
    step_follow(0, 1);
    CHECK(GREF(float, CAMERA + 0xA0u) == 0.0f);

    /* Up to its limit. */
    for (int i = 0; i < 40; ++i) {
        GREF(int32_t, FRAME_COUNT) += 1;
        func_L01_00DB4538(HERO);
    }

    CHECK(NEAR(GREF(float, HERO + 0xF3Cu), 0.95993108f));
    step_follow(0, 0);
    step_follow(0, 0);
    CHECK(!rac5_looks_around(0));
    CHECK(GREF(float, CAMERA + 0xA0u) != 0.0f);
}

/* Somebody else answers for both players. */
static void answered_elsewhere(void) {
    free_camera(0);
    free_camera(1);
    rac5_look_set_override(other_look);
    step_follow(0, 0);
    step_follow(1, 1);
    CHECK(GREF(float, CAMERA + 0xA0u) == 0.0f);
    CHECK(NEAR(GREF(float, CAMERA + 0x1CC0u + 0xA0u), RADIANS(1000)));
    rac5_look_set_override(NULL);
    rac5_look_set_source(NULL);
}

/* ---- The menus ---- */

/* A list that is not stepped any more is not up. */
static void list_goes(void) {
    /* A few reads of the pad later. */
    for (int i = 0; i < 6; ++i) {
        rac5_menu_pointer(1, 0, 0, 240.0f, 145.0f);
    }
}

static void menu_list(void) {
    GREF(gaddr, LIST) = ROWS;
    GREF(int32_t, LIST + 4u) = 3;

    /* Three rows, twenty pixels apart; the second one cannot be selected. */
    for (int i = 0; i < 3; ++i) {
        GREF(gaddr, ROWS + 4u * (uint32_t)i) = ROW(i);
        GREF(uint32_t, ROW(i)) = 1;
        GREF(uint32_t, ROW(i) + 8u) = 100u + 20u * (uint32_t)i;
        GREF(uint8_t, ROW(i) + 0xCCu) = i != 1;
        GREF(uint8_t, ROW(i) + 0xCDu) = 1;
    }

    /* No pointer, no change. */
    CHECK(func_L01_00E04A28(LIST, 7) == 7);
    CHECK(rac5_menu_under_pointer() == RAC5_MENU_NO_LIST);

    /* Onto the third one. */
    rac5_menu_pointer(1, 1, 0, 240.0f, 145.0f);
    func_L01_00E04A28(LIST, 0);
    CHECK(GREF(int32_t, LIST + 8u) == 2 && sounds == 1);
    CHECK(rac5_menu_under_pointer() == RAC5_MENU_ROW);

    /* The directions move on from there, and a pointer at rest does not take it back. */
    GREF(int32_t, LIST + 8u) = 0;
    rac5_menu_pointer(1, 0, 0, 240.0f, 145.0f);
    func_L01_00E04A28(LIST, 0);
    CHECK(GREF(int32_t, LIST + 8u) == 0);
    CHECK(rac5_menu_under_pointer() == RAC5_MENU_BESIDE);

    /* The one that cannot be selected, and beside them all. */
    rac5_menu_pointer(1, 1, 0, 240.0f, 125.0f);
    func_L01_00E04A28(LIST, 0);
    CHECK(GREF(int32_t, LIST + 8u) == 0);
    rac5_menu_pointer(1, 1, 0, 20.0f, 105.0f);
    func_L01_00E04A28(LIST, 0);
    CHECK(rac5_menu_under_pointer() == RAC5_MENU_BESIDE);

    list_goes();
    CHECK(rac5_menu_under_pointer() == RAC5_MENU_NO_LIST);
}

/* A list that scrolls: its rows are counted from the first one shown. */
static void scrolled_list(void) {
    GREF(uint32_t, LIST + 0x14u) = 2;
    GREF(int32_t, LIST + 0x48u) = 4;
    GREF(int32_t, LIST + 0x50u) = 50;
    GREF(int32_t, LIST + 0x54u) = 250;
    GREF(int32_t, LIST + 0x58u) = 40;
    GREF(int32_t, LIST + 0x5Cu) = 440;
    GREF(int32_t, LIST + 0x68u) = 20;
    rac5_menu_pointer(1, 1, 0, 60.0f, 80.0f);
    func_L01_00E04A28(LIST, 0);
    CHECK(GREF(int32_t, LIST + 8u) == 2);
}

/* The pages of pictures: what the Quick Select holds, and the weapons. */
static void picture_page(void) {
    const gaddr row = LEVEL + 0x00201608u, column = LEVEL + 0x00201604u;
    const gaddr slot = LEVEL + 0x00201614u;
    const int before = sounds;

    list_goes();

    /* In play nothing of it is up. */
    GREF(int32_t, RAC5_MENU_PAGE) = RAC5_PAGE_QUICK_SLOTS;
    rac5_menu_pointer(1, 1, 0, PICTURE_X(0x23Bu + 8u), PICTURE_Y);
    CHECK(rac5_menu_under_pointer() == RAC5_MENU_NO_LIST);

    /* The ninth item: the second row's third. */
    mode_now = RAC5_MODE_PAUSE;
    rac5_menu_pointer(1, 1, 0, PICTURE_X(0x23Bu + 8u), PICTURE_Y);
    CHECK(rac5_menu_under_pointer() == RAC5_MENU_ROW);
    CHECK(GREF(int32_t, row) == 1 && GREF(int32_t, column) == 2 && sounds == before + 1);

    /* The frame around a picture is its own, and what lies between two frames is nobody's. */
    rac5_menu_pointer(1, 1, 0, (float)PICTURE_LEFT(0x23Bu + 8u) - 4.0f, PICTURE_Y);
    CHECK(rac5_menu_under_pointer() == RAC5_MENU_ROW);
    rac5_menu_pointer(1, 1, 0, (float)PICTURE_LEFT(0x23Bu + 8u) - 7.0f, PICTURE_Y);
    CHECK(rac5_menu_under_pointer() == RAC5_MENU_BESIDE && GREF(int32_t, column) == 2);

    /* The directions moved on, and the pointer rests. */
    GREF(int32_t, column) = 3;
    rac5_menu_pointer(1, 0, 0, PICTURE_X(0x23Bu + 8u), PICTURE_Y);
    CHECK(rac5_menu_under_pointer() == RAC5_MENU_BESIDE && GREF(int32_t, column) == 3);

    /* A click on the third slot: the next item goes there, and the click is not the game's. */
    rac5_menu_pointer(1, 1, 1, PICTURE_X(0x24Du + 6u), PICTURE_Y);
    CHECK(rac5_menu_under_pointer() == RAC5_MENU_BESIDE);
    CHECK(GREF(int32_t, slot) == 2 && GREF(int32_t, row) == 1);

    /* The weapons, unless a text lies over them. */
    GREF(int32_t, RAC5_MENU_PAGE) = RAC5_PAGE_WEAPONS;
    GREF(uint8_t, LEVEL + 0x002049B8u) = 1;
    rac5_menu_pointer(1, 1, 0, PICTURE_X(0x2D5u + 7u), PICTURE_Y);
    CHECK(rac5_menu_under_pointer() == RAC5_MENU_NO_LIST && refreshed == 0);
    GREF(uint8_t, LEVEL + 0x002049B8u) = 0;
    rac5_menu_pointer(1, 1, 0, PICTURE_X(0x2D5u + 7u), PICTURE_Y);
    CHECK(GREF(int32_t, LEVEL + 0x002049A8u) == 1 && GREF(int32_t, LEVEL + 0x002049A4u) == 2);
    CHECK(refreshed == 1);
    mode_now = RAC5_MODE_PLAY;
}

/* The front end's page for another player's code answers before the levels' pages do. */
static void code_page(void) {
    room_answers = RAC5_MENU_ROW;
    rac5_menu_pointer(1, 1, 0, 10.0f, 10.0f);
    CHECK(rac5_menu_under_pointer() == RAC5_MENU_ROW);
    rac5_menu_pointer(0, 1, 0, 10.0f, 10.0f);
    CHECK(rac5_menu_under_pointer() == RAC5_MENU_NO_LIST);
    room_answers = RAC5_MENU_NO_LIST;
}

/* ---- The options ---- */

static void options(void) {
    rac5_options_install();
    CHECK(openrac_game_on_frame != NULL);
    memset(G(RAC5_SETTINGS), 0, 0x60);

    /* Nothing is kept before the game has its settings. */
    openrac_game_on_frame(0);
    CHECK(kept_count == 0);

    /* The first run: the game's own, then what the player sets. */
    func_L01_00D72448(RAC5_SETTINGS, 0);
    CHECK(GREF(int32_t, RAC5_SETTINGS + 0x18u) == 200);
    GREF(int32_t, RAC5_SETTINGS + 0x18u) = 35;
    GREF(int32_t, RAC5_SETTINGS + 0x24u) = 2;
    GREF(float, RAC5_SETTINGS + 0x2Cu) = 1.0f;
    openrac_game_on_frame(1);
    CHECK(kept_count == 14);
    CHECK(openrac_game_option("game_music_volume", -1) == 35);

    /* The next run. */
    memset(G(RAC5_SETTINGS), 0, 0x60);
    func_L01_00D72448(RAC5_SETTINGS, 0);
    CHECK(GREF(int32_t, RAC5_SETTINGS + 0x18u) == 35);
    CHECK(GREF(int32_t, RAC5_SETTINGS + 0x24u) == 2);
    CHECK(GREF(float, RAC5_SETTINGS + 0x2Cu) == 1.0f && GREF(float, RAC5_SETTINGS + 0x28u) == 1.0f);

    /* Made anew while they are there. */
    func_L01_00D72448(RAC5_SETTINGS, 1);
    CHECK(GREF(int32_t, RAC5_SETTINGS + 0x18u) == 35);

    /* Over a network both computers have the game's own, and those are not kept. */
    in_coop = 1;
    memset(G(RAC5_SETTINGS), 0, 0x60);
    func_L01_00D72448(RAC5_SETTINGS, 0);
    openrac_game_on_frame(2);
    CHECK(GREF(int32_t, RAC5_SETTINGS + 0x18u) == 200);
    CHECK(openrac_game_option("game_music_volume", -1) == 35);
    in_coop = 0;

    /* After it, back in the front end, the player's own are there again. */
    const int module_before = module_now;

    module_now = RAC5_MODULE_MENU;
    openrac_game_on_frame(2);
    CHECK(GREF(int32_t, RAC5_SETTINGS + 0x18u) == 35);
    module_now = module_before;

    /* A match has the options of the players' profiles. They are not kept, and after it, in the
     * front end, the player's own are there again. */
    memset(G(RAC5_SETTINGS), 0, 0x60);
    func_L01_00D72448(RAC5_SETTINGS, 0);
    module_now = RAC5_MODULE_TWO_FIRST;
    GREF(int32_t, RAC5_SETTINGS + 0x18u) = 150;
    openrac_game_on_frame(3);
    CHECK(openrac_game_option("game_music_volume", -1) == 35);
    module_now = -1;
    openrac_game_on_frame(4);
    CHECK(GREF(int32_t, RAC5_SETTINGS + 0x18u) == 150);
    module_now = RAC5_MODULE_MENU;
    openrac_game_on_frame(5);
    CHECK(GREF(int32_t, RAC5_SETTINGS + 0x18u) == 35);
    CHECK(openrac_game_option("game_music_volume", -1) == 35);
    module_now = 1;

    /* A value the game does not have. */
    openrac_game_set_option("game_button_layout", 7);
    memset(G(RAC5_SETTINGS), 0, 0x60);
    func_L01_00D72448(RAC5_SETTINGS, 0);
    CHECK(GREF(int32_t, RAC5_SETTINGS + 0x24u) == 0);
}

/* The language that the player chose is in the settings by the disc's number. */
static void language(void) {
    /* The disc's numbers of the console's languages from 1: English, French, Spanish, German,
     * Italian. */
    static const int32_t wanted[] = {0, 2, 1, 4, 3};

    /* All five are there to choose. */
    CHECK(openrac_game_languages == 0x3Eu);

    /* Each of them, chosen while the game runs. */
    for (int i = 0; i < 5; ++i) {
        openrac_game_set_option("game_language", i + 1);
        openrac_game_on_frame(6);
        CHECK(GREF(int32_t, RAC5_SETTINGS + 0x3Cu) == wanted[i]);
        CHECK(openrac_game_language == i + 1);
    }

    /* At the next start it is there before the game reads its texts. */
    memset(G(RAC5_SETTINGS), 0, 0x60);
    func_L01_00D72448(RAC5_SETTINGS, 0);
    CHECK(GREF(int32_t, RAC5_SETTINGS + 0x3Cu) == 3);

    /* Over a network it is the first player's, which came with the game's memory. */
    in_coop = 1;
    GREF(int32_t, RAC5_SETTINGS + 0x3Cu) = 2;
    openrac_game_on_frame(7);
    CHECK(GREF(int32_t, RAC5_SETTINGS + 0x3Cu) == 2);
    in_coop = 0;

    /* A number that is none. */
    openrac_game_set_option("game_language", 6);
    openrac_game_on_frame(8);
    CHECK(GREF(int32_t, RAC5_SETTINGS + 0x3Cu) == 0);
}

int main(void) {
    follow_camera();
    stick_speed();
    camera_distance();
    own_view();
    answered_elsewhere();
    menu_list();
    scrolled_list();
    picture_page();
    code_page();
    options();
    language();
    puts("rac5 cameras, menus and options: all passed");

    return 0;
}
