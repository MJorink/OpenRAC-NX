/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A bot's view on level ground and on magneboot walls, where the game turns the angles into the
 * frame of the hero's floor and takes them anew from the look each tick. */
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mp_bot_mind.h"

#define MEMORY 0x1000u
#define BODY 0x200u
#define FRAME 0x800u
#define TICKS 200

/* The camera's fields that the steer and the game share (fps_cam_update_mp). */
#define YAW (BODY + 0x40u)
#define PITCH (BODY + 0x60u)
#define PITCH_MOST (BODY + 0xB4u)
#define PITCH_LEAST (BODY + 0xB8u)
#define FLAGS (BODY + 0xE0u)
#define FRAME_AT (BODY + 0xE8u)
#define LOOK (BODY + 0xF0u)

uint8_t* openrac_guest_base;
struct mind mind;

int mp_bot_driving(void) {
    return 1;
}

float mind_chance(void) {
    return 0.5f;
}

float mind_wrap(float angle) {
    return remainderf(angle, 2.0f * (float)M_PI);
}

static float dot(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/* What the game does after the steer: the angles from the look, then the look from the angles. */
static void game_tick(const float frame[3][3]) {
    float look[3], own[3];

    for (int i = 0; i < 3; i++) {
        look[i] = GREF(float, LOOK + 4 * (gaddr)i);
    }

    for (int i = 0; i < 3; i++) {
        own[i] = dot(look, frame[i]);
    }

    GREF(float, YAW) = atan2f(own[1], own[0]);
    GREF(float, PITCH) = -atan2f(own[2], hypotf(own[0], own[1]));
}

/* Turns the view for a while on a floor whose up is `up`, and writes the look to `out`. */
static void turn(const float up[3], const float to[3], int tense, float out[3]) {
    /* The hero faces anywhere on the floor: here as near to the east as the floor lets him. */
    const float ahead = sqrtf(1.0f - up[0] * up[0]);
    const float front[3] = {ahead, -up[0] * up[1] / ahead, -up[0] * up[2] / ahead};

    const float frame[3][3] =
        {{front[0], front[1], front[2]},
         {up[1] * front[2] - up[2] * front[1],
          up[2] * front[0] - up[0] * front[2],
          up[0] * front[1] - up[1] * front[0]},
         {up[0], up[1], up[2]}};

    memset(&mind, 0, sizeof mind);
    memset(openrac_guest_base, 0, MEMORY);

    static const struct mind_traits traits = {.turn_fastest = 0.12f, .turn_build = 0.02f};

    mind.hero = 0x100;
    mind.traits = &traits;
    mind.look_tense = tense;
    memcpy(mind.look, to, sizeof mind.look);
    mind.look[2] += MIND_EYES;
    GREF(gaddr, FRAME_AT) = FRAME;
    GREF(float, PITCH_MOST) = 1.2f;
    GREF(float, PITCH_LEAST) = -1.2f;
    memcpy(&GREF(float, FRAME), frame, sizeof frame[0]);
    memcpy(&GREF(float, FRAME + 0x10), frame[1], sizeof frame[1]);
    memcpy(&GREF(float, FRAME + 0x20), frame[2], sizeof frame[2]);

    for (int i = 0; i < 3; i++) {
        GREF(float, LOOK + 4 * (gaddr)i) = frame[0][i];
    }

    for (int tick = 0; tick < TICKS; tick++) {
        assert(mp_bot_steer(BODY));
        game_tick(frame);
    }

    for (int i = 0; i < 3; i++) {
        out[i] = GREF(float, LOOK + 4 * (gaddr)i);
    }
}

static int near(const float look[3], float x, float y, float z) {
    const float want[3] = {x, y, z};

    return dot(look, want) > 0.995f;
}

/* On level ground the game reads the angles themselves. */
static void test_level(void) {
    static const float up[3] = {0, 0, 1}, to[3] = {0, 20, 0};
    float look[3];

    turn(up, to, 0, look);
    GREF(uint16_t, FLAGS) = 2;

    for (int tick = 0; tick < TICKS; tick++) {
        assert(mp_bot_steer(BODY));
    }

    assert(fabsf(GREF(float, YAW) - (float)M_PI / 2) < 0.02f);
    assert(fabsf(GREF(float, PITCH)) < 0.02f);
}

/* At a wall to the north, the way north goes up it, and the stick's north is the view's ahead. */
static void test_wall(void) {
    static const float up[3] = {0, -1, 0}, north[3] = {0, 20, 0}, east[3] = {20, 0, 0};
    float look[3];

    turn(up, north, 0, look);
    assert(near(look, 0, 0, 1));
    assert(fabsf(mind.yaw - (float)M_PI / 2) < 0.02f);

    turn(up, east, 0, look);
    assert(near(look, 1, 0, 0));
    assert(fabsf(mind.yaw) < 0.02f);
}

/* A foe is looked at where it is, from a slope as well. */
static void test_target(void) {
    static const float up[3] = {0.36f, -0.48f, 0.8f}, foe[3] = {-12, 16, 0};
    float look[3];

    turn(up, foe, 1, look);
    assert(near(look, -0.6f, 0.8f, 0));
    assert(mind.off_target < 0.05f);
}

int main(void) {
    openrac_guest_base = calloc(1, MEMORY);
    assert(openrac_guest_base != NULL);
    test_level();
    test_wall();
    test_target();
    free(openrac_guest_base);
    puts("rac3_mp_bot_aim: all tests passed");

    return 0;
}
