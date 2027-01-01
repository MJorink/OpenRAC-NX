/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked: what the follow camera's right stick turn will be, for the picture's late camera latch
 * (settings responsive_controls), and the mouse's hook into that camera, as Up Your Arsenal's
 * (rac3-pal/host/camera_latch.c, which describes both).
 *
 * The camera is the same: func_L00_0058E6A8 reads the stick (rac3 func_L01_003E92F8) and
 * func_L00_0058E940 eases the turn through the shared spring (0x0043A760) and turns the arm
 * (+0x180) about the player's axis (func_L01_003E9500). What differs: a player's camera entry is
 * 0x470 bytes, each player has his own setting and invert word, and the read stops the stick while
 * the hero is stunned (a short at +0x402 there). */
#include <math.h>
#include <stdint.h>

#include "coop.h"
#include "coop_mouse.h"
#include "game/common/lib/camera_turn.h"
#include "mouse_cameras.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "rac4_game.h"

/* A word of level 0's program, in the program loaded now. */
#define LEVEL0(a) OPENRAC_LDATA(0, (gaddr)(a))

#define CAMERA_AXES 0x0022CAE0u /* +0x20 the axis the arm turns about */
#define CAMERA_PADS 0x0022CBD0u /* +0x134 the player's pad block */
#define CAMERA_ENTRY 0x470u
#define INVERT_TURN 0x00171E78u /* 3 settings x 10 players' words */
#define PLAYERS 10u

/* The camera's stick state: its data (+0x70) + 0x1E0. */
#define STATE_VALUE 0x00u
#define STATE_SPEED 0x04u
#define STATE_FLAGS 0x10u
#define STATE_TURN_SPEED 0x14u
#define STATE_SIZE 0x30u

void func_L00_0058E6A8(gaddr camera, gaddr x, gaddr y);
/* The game's read, or a mod's in its place (the hook point FollowCamera_ReadStick; hooks.c). */
void func_L00_0058E6A8__hooked(gaddr camera, gaddr x, gaddr y);

static gaddr s_state;     /* the stick state the first player's last read was for */
static unsigned s_player; /* that camera's player (+0x94) */
static unsigned s_reads;  /* how many reads so far: the frontend sees whether one ran this tick */
static openrac_rac4_follow_mouse_fn s_follow_mouse;

void openrac_rac4_set_follow_mouse(openrac_rac4_follow_mouse_fn fn) {
    s_follow_mouse = fn;
}

/* Returns whether the stick state's flags hold the camera still (bit 0). */
static int locked(gaddr state) {
    return (GREF(uint32_t, state + STATE_FLAGS) & 1u) != 0;
}

/* Reads the axis `player`'s camera turns about. */
static void axis_of(unsigned player, float axis[3]) {
    const gaddr entry = LEVEL0(CAMERA_AXES) + player * CAMERA_ENTRY;

    /* Three floats of the player's entry. */
    for (int i = 0; i < 3; ++i) {
        axis[i] = GREF(float, entry + 0x20u + 4u * (unsigned)i);
    }
}

/* Sensitivity above 100%: the stick's turn scaled, not the turn the camera keeps while the stick is
 * centred. */
static void scale_turn(unsigned player, gaddr x, float speed, gaddr state) {
    if (speed == 1.0f || locked(state)) {
        return;
    }

    const gaddr pad = GREF(gaddr, LEVEL0(CAMERA_PADS) + player * CAMERA_ENTRY + 0x134u);

    /* Only a pad block in memory with its stick moved. */
    if (pad != 0 && pad < openrac_guest_ram_size - 0x104u && GREF(float, pad + 0x100u) != 0.0f) {
        GREF(float, x) *= speed;
    }
}

/* Reads the sticks for the follow camera; for the first player notes which camera it was, lets the
 * mouse turn it (mouse_cameras.h) and scales the turn by the sensitivity. */
void func_L00_0058E6A8(gaddr camera, gaddr x, gaddr y) {
    func_L00_0058E6A8__hooked(camera, x, y);
    const unsigned player = GREF(uint32_t, camera + 0x94u);

    /* Online each player's comes with his pad: every computer turns every camera alike. */
    if (rac4_coop_on()) {
        float up[3];

        axis_of(player < PLAYERS ? player : 0, up);
        rac4_coop_mouse_follow(player, GREF(gaddr, camera + 0x70u), y, up);
        scale_turn(
            player, x, rac4_coop_camera_speed((int)player), GREF(gaddr, camera + 0x70u) + 0x1E0u
        );
        return;
    }

    /* The keyboard, the mouse and the latch are the first player's. */
    if (player != 0) {
        return;
    }

    s_player = player;
    s_state = GREF(gaddr, camera + 0x70u) + 0x1E0u;
    ++s_reads;

    /* The mouse turns the camera itself, before the camera turns by the values read. */
    if (s_follow_mouse != NULL) {
        float up[3];

        axis_of(player, up);
        s_follow_mouse(camera, x, y, up);
    }

    scale_turn(player, x, openrac_game_camera_speed, s_state);
}

/* The turn a report byte asks for, as the camera reads it. */
static float stick_turn(uint8_t x) {
    const float f = openrac_camera_stick(x) * openrac_game_camera_speed;
    const gaddr hero = rac4_hero();
    const unsigned player = hero != 0 ? GREF(uint32_t, hero + HERO_PLAYER) : PLAYERS;

    /* A hero who is not there, or cannot act, turns nothing. */
    if (player >= PLAYERS || GREF(int16_t, hero + 0x402u) != 0) {
        return 0.0f;
    }

    const unsigned setting = GREF(uint8_t, CAMERA_SETTINGS + player);

    /* Only the three camera settings have an invert row. */
    if (setting >= 3) {
        return 0.0f;
    }

    return GREF(int32_t, INVERT_TURN + setting * 4u * PLAYERS + 4u * player) == 0 ? -f : f;
}

/* Gives the frontend the turn the next `ticks` ticks would make with the stick at `right_x`, and
 * its axis. Returns 0 for no turn; `reads` gets the count of reads so far. */
static int camera_turn(
    uint8_t right_x, float ticks, float* radians, float axis[3], unsigned* reads
) {
    *reads = s_reads;
    *radians = 0.0f;

    /* Only the camera of play, read since the start and not held still, is latched. */
    if (!rac4_in_level() || GREF(int32_t, GAME_MODE) != MODE_PLAY || s_state == 0
        || openrac_guest_ram_size < STATE_SIZE || s_state > openrac_guest_ram_size - STATE_SIZE
        || locked(s_state)) {
        return 0;
    }

    const float target = stick_turn(right_x);

    /* A stick in its dead zone has no turn to latch. */
    if (target == 0.0f) {
        return 0;
    }

    axis_of(s_player, axis);
    *radians = openrac_camera_turn_ahead(
        target,
        GREF(float, s_state + STATE_VALUE),
        GREF(float, s_state + STATE_SPEED),
        GREF(float, s_state + STATE_TURN_SPEED),
        ticks
    );

    return isfinite(*radians) ? 1 : 0;
}

/* From the startup (entry.c): nothing else names this file. */
void rac4_camera_latch_install(void);

void rac4_camera_latch_install(void) {
    openrac_game_camera_turn = camera_turn;
}
