/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Size Matters' cameras turned by the mouse and the gyro, and the right stick's sensitivity above
 * 100 % (look.h).
 *
 * The follow camera steps once a frame, thirty times a second (seen in game code: LEVEL_01
 * 0x002E28): it reads the right stick into a turn and a tilt (0x004B28), turns after the hero,
 * eases the tilt towards its own (0x006160) and the turn (0x005EE8), and tries again from another
 * side when a wall is in the way. The mouse's angles go in where the game adds the stick's, once
 * a frame, without its easing. The hero's own view (0x0691B8) keeps two angles and eases both.
 *
 * Its angles: a turn grows to the left, a tilt downwards, as look.h's do. */
#include <math.h>

#include "draw.h"
#include "game_protos.h"
#include "game_state.h"
#include "look.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

/* The originals (libraries.tsv). */
void func_L01_00D4FEA8__game(void);
void func_L01_00D514E0__game(void);
void func_L01_00D51268__game(void);
void func_L01_00DB4538__game(gaddr hero);

/* The follow camera's record: one for each player, and the one that steps now. */
#define CAMERAS RAC5_LEVEL_DATA(0x0022BB80u)
#define CAMERA_BYTES 0x1CC0u
#define CAMERA_NOW RAC5_LEVEL_DATA(0x001EF254u)
#define CAMERA_FLAGS 0x40u
#define CAMERA_YAW 0xA0u
#define CAMERA_YAW_KIND 0xB0u
#define CAMERA_PITCH 0xB4u
#define CAMERA_PITCH_KIND 0xC4u
#define CAMERA_HEADING 0x14Cu
#define CAMERA_STICK_TURN 0x274u
#define CAMERA_STICK_TILT 0x278u
#define CAMERA_TOUCHED 0x284u /* the frame in which the player turned it last */
#define CAMERA_YAW_TOTAL 0x354u
#define CAMERA_PITCH_TOTAL 0x358u
/* The kind of an angle that the stick may turn. */
#define KIND_FREE 2
/* Its flags. */
#define FLAG_TURNED 0x10u     /* the player turns it: it does not go behind the hero by itself */
#define FLAG_TILTED 0x20u     /* and does not turn after what it follows */
#define FLAG_TURNS 0x400u     /* the stick may turn it */
#define FLAG_TILTS 0x800u     /* and tilt it */
#define FLAG_STRAFES 0x80000u /* the hero strafes: his heading goes with it */
/* How far the follow camera tilts, in radians: 50 degrees up, 75 down. */
#define TILT_UP (-0.87266463f)
#define TILT_DOWN 1.30899704f

/* The hero's own view: its angles, their limits, and the function that slows it where a weapon
 * aims. */
#define HERO_AIMS 0x5A4u
#define HERO_LOOK_SCALE 0xF0Cu
#define HERO_LOOK_YAW 0xF2Cu
#define HERO_LOOK_PITCH 0xF3Cu
#define LOOK_UP (-1.13446403f)
#define LOOK_DOWN 0.95993108f
/* The first player; the second one's record is elsewhere. */
#define HERO RAC5_LEVEL_DATA(0x00235140u)

/* The frames counted since the start. */
#define FRAME_COUNT RAC5_LEVEL_DATA(0x001F3FB8u)
/* The game's options that change a play: bit 4, the mirrored levels. */
#define PLAY_OPTIONS (RAC5_SETTINGS + 0x1940u)
#define OPTION_MIRRORED (1u << 4)

#define TURN 6.28318531f
#define HALF_TURN 3.14159265f

static rac5_look_fn source, override;

/* Each player's look in the frame it was taken in, and the last frame that stepped his own view. */
static struct {
    rac5_look look;
    int32_t frame, eyes;
    int taken;
} players[2];

/* What is left of this frame's angles for the follow camera's two steps, in radians. */
static float turn_left, tilt_down;

void rac5_look_set_source(rac5_look_fn fn) {
    source = fn;
}

void rac5_look_set_override(rac5_look_fn fn) {
    override = fn;
}

void rac5_look_of_devices(int player, rac5_look* look) {
    look->speed = RAC5_LOOK_SPEED;
    look->left = 0;
    look->down = 0;

    /* The mouse, the gyro and the stick that turns faster are the first player's. */
    if (player != 0) {
        return;
    }

    look->speed = (uint16_t)lroundf(openrac_game_camera_speed * RAC5_LOOK_SPEED);

    /* The mouse and the gyro, once they are there. */
    if (source != NULL) {
        source(player, look);
    }
}

int rac5_looks_around(int player) {
    /* His view was stepped in this frame or in the one before. Asked between two levels too, where
     * no frames are counted. */
    return players[player].eyes != 0 && rac5_in_level()
           && (uint32_t)(GREF(int32_t, FRAME_COUNT) - players[player].eyes) <= 1u;
}

int rac5_steps_a_second(void) {
    return RAC5_STEPS_A_SECOND;
}

/* What `player` does to his camera in this frame, the same for whichever of the two asks. */
static rac5_look look_of(int player) {
    const int32_t frame = GREF(int32_t, FRAME_COUNT);

    /* Taken once a frame. */
    if (!players[player].taken || players[player].frame != frame) {
        players[player].look = (rac5_look){.speed = RAC5_LOOK_SPEED};
        (override != NULL ? override : rac5_look_of_devices)(player, &players[player].look);
        players[player].taken = 1;
        players[player].frame = frame;

        /* The mirrored picture turns the other way. */
        if (GREF(uint32_t, PLAY_OPTIONS) & OPTION_MIRRORED) {
            players[player].look.left = (int16_t)-players[player].look.left;
        }
    }

    return players[player].look;
}

/* 65536ths of a whole turn in radians. */
static float radians(int16_t part) {
    return (float)part * (TURN / 65536.0f);
}

/* An angle within half a turn of none. */
static float within_half_turn(float angle) {
    return angle > HALF_TURN ? angle - TURN : angle < -HALF_TURN ? angle + TURN : angle;
}

/* An angle after a step, held between two others; one that is outside already only comes nearer. */
static float step_within(float angle, float step, float low, float high) {
    const float to = angle + step;

    /* Too far up: only from inside the limit is it one. */
    if (to < low) {
        return angle < low ? fmaxf(angle, to) : low;
    }

    return to > high ? (angle > high ? fminf(angle, to) : high) : to;
}

/* rac5ReadCameraStick, LEVEL_01 + 0x004B28: the follow camera reads the right stick. */
void func_L01_00D4FEA8(void) {
    func_L01_00D4FEA8__game();

    const gaddr camera = GREF(gaddr, CAMERA_NOW);
    const int player = ((camera - CAMERAS) / CAMERA_BYTES) & 1;
    const rac5_look look = look_of(player);
    /* While he sees through his own eyes the angles are that view's. */
    const int behind = !rac5_looks_around(player);
    const uint64_t flags = GREF(uint64_t, camera + CAMERA_FLAGS);

    /* Faster than a full push: the turn that the stick asks for. */
    if (look.speed > RAC5_LOOK_SPEED) {
        GREF(float, camera + CAMERA_STICK_TURN) *= (float)look.speed / RAC5_LOOK_SPEED;
    }

    turn_left = behind && flags & FLAG_TURNS ? radians(look.left) : 0.0f;
    tilt_down = behind && flags & FLAG_TILTS ? radians(look.down) : 0.0f;

    /* A camera that the player turns stays as he leaves it, as with the stick. */
    if (turn_left != 0.0f || tilt_down != 0.0f) {
        GREF(uint64_t, camera + CAMERA_FLAGS) = flags | FLAG_TURNED | FLAG_TILTED;
        GREF(int32_t, camera + CAMERA_TOUCHED) = GREF(int32_t, FRAME_COUNT);
    }
}

/* rac5TiltCamera, LEVEL_01 + 0x006160: the follow camera's tilt. */
void func_L01_00D514E0(void) {
    func_L01_00D514E0__game();

    const gaddr camera = GREF(gaddr, CAMERA_NOW);

    /* Nothing to add, or a tilt that a scene moves. */
    if (tilt_down == 0.0f || GREF(int32_t, camera + CAMERA_PITCH_KIND) != KIND_FREE) {
        return;
    }

    const float pitch = GREF(float, camera + CAMERA_PITCH);
    const float to = step_within(pitch, tilt_down, TILT_UP, TILT_DOWN);

    GREF(float, camera + CAMERA_PITCH) = to;
    GREF(float, camera + CAMERA_PITCH_TOTAL) += to - pitch;
    tilt_down = 0.0f;
}

/* rac5TurnCamera, LEVEL_01 + 0x005EE8: the follow camera's turn. */
void func_L01_00D51268(void) {
    func_L01_00D51268__game();

    const gaddr camera = GREF(gaddr, CAMERA_NOW);

    /* Nothing to add, or a turn that a scene makes. */
    if (turn_left == 0.0f || GREF(int32_t, camera + CAMERA_YAW_KIND) != KIND_FREE) {
        return;
    }

    float* const yaw = &GREF(float, camera + CAMERA_YAW);
    float* const heading = &GREF(float, camera + CAMERA_HEADING);
    float* const total = &GREF(float, camera + CAMERA_YAW_TOTAL);

    *yaw = within_half_turn(*yaw + turn_left);
    *total = within_half_turn(*total + turn_left);

    /* The hero who strafes looks where the camera does. */
    if (GREF(uint64_t, camera + CAMERA_FLAGS) & FLAG_STRAFES) {
        *heading = within_half_turn(*heading + turn_left);
    }

    turn_left = 0.0f;
}

/* rac5LookAround, LEVEL_01 + 0x0691B8: the hero's own view reads the stick and turns. */
void func_L01_00DB4538(gaddr hero) {
    func_L01_00DB4538__game(hero);

    const int player = hero != HERO;
    const rac5_look look = look_of(player);

    players[player].eyes = GREF(int32_t, FRAME_COUNT);

    /* Nothing turns his view beside the stick. */
    if (look.left == 0 && look.down == 0) {
        return;
    }

    const gaddr scale = GREF(gaddr, hero + HERO_LOOK_SCALE);
    /* A weapon that aims from far slows the view as much as it slows the stick. */
    const float k = scale != 0 && GREF(int32_t, hero + HERO_AIMS) != 0
                        ? GFN(float (*)(gaddr), scale)(hero)
                        : 1.0f;

    GREF(float, hero + HERO_LOOK_YAW) += k * radians(look.left);
    GREF(float, hero + HERO_LOOK_PITCH) = step_within(
        GREF(float, hero + HERO_LOOK_PITCH), k * radians(look.down), LOOK_UP, LOOK_DOWN
    );
}
