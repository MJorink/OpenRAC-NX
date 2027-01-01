/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked: the free-look camera (first person and lock-strafe) and the vehicles' guns turned by
 * the mouse, and the quick select the number keys go by (mouse_cameras.h), as Up Your Arsenal's
 * (rac3-pal/host/fps_mouse.c, vehicle_mouse.c).
 *
 * The free-look camera is the same routine with the same state (func_L00_005C2100; rac3
 * func_L01_00413138). The guns are simpler here: the two routines that read the sticks for a seat's
 * gun (func_L01_004E8DB0 on the ground, func_L05_00468760 in the air) are handed its yaw and its
 * pitch, so the mouse turns those right before, and the routine clamps the pitch and builds on them
 * as after a stick's turn. */
#include <stddef.h>
#include <stdint.h>

#include "coop.h"
#include "coop_mouse.h"
#include "game/common/lib/ee_number.h"
#include "mouse_cameras.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "rac4_game.h"

void func_L00_005C2100__game(gaddr, gaddr, gaddr, gaddr, gaddr, int, int, float);
gaddr func_L01_004E8DB0__game(gaddr, gaddr, gaddr, gaddr, gaddr, gaddr, gaddr, int);
gaddr func_L05_00468760__game(gaddr, gaddr, gaddr, gaddr, gaddr, gaddr, gaddr);
int func_00548DA0(gaddr inventory, int item);

/* The free-look camera's player. */
#define LOOK_PLAYER 0x138u
/* The quick select's pages, eight items each (func_004A90E8). The first has the eight guns. */
#define QUICK_ROWS 0x003D17A0u
/* How many frames the gun hook's last run counts for. */
#define GUN_FRAMES 3u

static openrac_rac4_free_look_fn s_free_look;
static openrac_rac4_gun_mouse_fn s_gun_mouse;
static unsigned s_gun_run; /* frames the last gun turned still counts for */

void openrac_rac4_set_free_look(openrac_rac4_free_look_fn fn) {
    s_free_look = fn;
}

void openrac_rac4_set_gun_mouse(openrac_rac4_gun_mouse_fn fn) {
    s_gun_mouse = fn;
}

/* The first player's free-look camera turned by the mouse, then by the game. */
void func_L00_005C2100(
    gaddr camera,
    gaddr pad,
    gaddr eye,
    gaddr velocity,
    gaddr up,
    int setting,
    int stopped,
    float rate
) {
    /* The hook set, and the camera the first player's and not held still. */
    if (rac4_coop_on()) {
        if (stopped == 0) {
            rac4_coop_mouse_free_look(GREF(uint32_t, camera + LOOK_PLAYER), camera);
        }
    } else if (s_free_look != NULL && stopped == 0 && GREF(int32_t, camera + LOOK_PLAYER) == 0) {
        s_free_look(camera);
    }

    func_L00_005C2100__game(camera, pad, eye, velocity, up, setting, stopped, rate);
}

/* Turns the gun whose yaw and pitch are at `yaw` and `pitch` for the hero at `hero`. */
static void turn_gun(gaddr hero, gaddr yaw, gaddr pitch) {
    if (rac4_coop_on() && GREF(int16_t, hero + HERO_STUNNED) == 0) {
        rac4_coop_mouse_gun(GREF(uint32_t, hero + HERO_PLAYER), yaw, pitch);
        return;
    }
    /* Only the first player's gun, while he can act. */
    if (s_gun_mouse == NULL || hero != rac4_hero() || GREF(int16_t, hero + HERO_STUNNED) != 0) {
        return;
    }

    float left = 0.0f;
    float down = 0.0f;

    s_gun_run = GUN_FRAMES;

    /* No motion this tick: the angles stand. */
    if (!s_gun_mouse(&left, &down)) {
        return;
    }

    /* (A NaN of the host's would stay in the gun's yaw.) */
    GREF(float, yaw) = __builtin_remainderf(openrac_ee_number(GREF(float, yaw)) + left, 6.2831855f);
    GREF(float, pitch) = openrac_ee_number(GREF(float, pitch)) + down;
}

/* A seat's gun on the ground: the mouse, then the sticks. */
gaddr func_L01_004E8DB0(
    gaddr moby,
    gaddr vehicle,
    gaddr hero,
    gaddr yaw,
    gaddr yaw_speed,
    gaddr pitch,
    gaddr pitch_speed,
    int flag
) {
    turn_gun(hero, yaw, pitch);

    return func_L01_004E8DB0__game(moby, vehicle, hero, yaw, yaw_speed, pitch, pitch_speed, flag);
}

/* A flying vehicle's gun: the mouse, then the sticks. */
gaddr func_L05_00468760(
    gaddr moby,
    gaddr vehicle,
    gaddr hero,
    gaddr yaw,
    gaddr yaw_speed,
    gaddr pitch,
    gaddr pitch_speed
) {
    turn_gun(hero, yaw, pitch);

    return func_L05_00468760__game(moby, vehicle, hero, yaw, yaw_speed, pitch, pitch_speed);
}

int openrac_rac4_gun_turned(void) {
    /* Counted down once a tick, by the keyboard and mouse's own step. */
    if (s_gun_run == 0) {
        return 0;
    }

    --s_gun_run;

    return 1;
}

int openrac_rac4_quick_select(int32_t items[8], int32_t* held) {
    const gaddr hero = rac4_hero();
    const gaddr inventory = hero != 0 ? GREF(gaddr, hero + HERO_INVENTORY) : 0;

    /* The inventory is the hero's, in a level. */
    if (inventory == 0) {
        return 0;
    }

    /* The page's items he owns, the rest empty, as the ring draws them. */
    for (unsigned i = 0; i < 8; ++i) {
        const int32_t item = RAC4_HERE(int32_t, QUICK_ROWS + 4u * i);

        items[i] = item != 0 && func_00548DA0(inventory, item) != 0 ? item : 0;
    }

    *held = GREF(int32_t, hero + HERO_HELD);

    return 1;
}

int openrac_rac4_equip(int32_t item) {
    const gaddr hero = rac4_hero();

    /* Online he gets it in every game at once. */
    if (rac4_coop_on()) {
        rac4_coop_mouse_item(item);
        return 1;
    }
    /* The game takes only an item he owns, and one switch at a time. */
    if (hero == 0 || GREF(int32_t, hero + HERO_ASKED) != 0
        || func_00548DA0(GREF(gaddr, hero + HERO_INVENTORY), item) == 0) {
        return 0;
    }

    GREF(int32_t, hero + HERO_ASKED_ITEM) = item;
    GREF(int32_t, hero + HERO_ASKED) = 1;

    return 1;
}
