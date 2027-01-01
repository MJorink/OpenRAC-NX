/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See coop_mouse.h. The turns are free_look.hpp's and kbm.hpp's (turn_orbit), written with the game's own
 * sine and with sums, products and roots alone: those give the same bits on every computer, which the
 * sines of two C libraries do not. For that a tilt is held as its sine, not as its angle. */
#include "coop_mouse.h"

#include <math.h>
#include <string.h>

#include "coop.h"
#include "coop_state.h"
#include "mp_net.h"
#include "rac4_game.h"

#pragma STDC FP_CONTRACT OFF

/* A pad's look: turns in 8192ths of a radian. */
#define UNITS 8192.0f
#define UNITS_MOST 24576.0f /* 3 radians */
/* A pad's flags: the mouse looks, the tilt goes back to level, and from bit 8 on the item asked for. */
#define LOOKS 1u
#define LEVELS 2u
#define ITEM_AT 8

/* A camera that ran in so many of the last ticks still runs. */
#define RUNS_TICKS 3u

/* The follow camera's data (free_look.hpp): its two arms, the tilt it aims at, that one's speed, its locks. */
#define FOLLOW_ARM 0x180u
#define FOLLOW_EASED_ARM 0x190u
#define FOLLOW_TILT_TARGET 0x1E8u
#define FOLLOW_TILT_SPEED 0x1ECu
#define FOLLOW_FLAGS 0x1F0u
/* The free-look camera's state. */
#define FPS_YAW 0x40u
#define FPS_PITCH 0x60u
#define FPS_PITCH_MAX 0xB4u
#define FPS_PITCH_MIN 0xB8u
#define FPS_FLAGS 0xE0u
#define FPS_FRAME 0xE8u
#define FPS_LOOK 0xF0u
#define FPS_FRAME_IGNORED 2u

/* The follow camera's tilt: 40 degrees at the stick's end; the sine of the eye's highest place there (the
 * tangent of 40 degrees), and of the highest any arm goes, 1.5. */
#define TILT_RANGE 0.69813168f
#define SINE_MOST 0.83909965f
#define ARM_SINE_MOST 0.99749499f
/* The stick's rest, and what is left past it. */
#define STICK_REST 0.3f
#define STICK_LEFT 0.7f

#define PI 3.14159265f

float func_00453928(float angle); /* cosine */
float func_00453940(float angle); /* sine */
int func_00548DA0(gaddr inventory, int item);

/* This player's, until the next tick. */
static struct {
    float left, down; /* what the units left over */
    int looks, levels;
    int32_t item;
} g_mine;

/* The same in every game: it goes along with the copy of the memory. */
static struct {
    uint32_t tick;
    uint32_t aim_at[COOP_SEATS], gun_at[COOP_SEATS],
        follow_at[COOP_SEATS]; /* the ticks they ran last */
    int32_t held[COOP_SEATS];  /* the mouse holds the follow camera's tilt */
    float sine[COOP_SEATS];    /* where */
    float left[COOP_SEATS], down[COOP_SEATS];
    uint32_t flags[COOP_SEATS];
} g_all;

static int g_own;

typedef struct {
    float x, y, z;
} Vec;

/* ---- This player's ---- */

static int ran(uint32_t at) {
    return at != 0 && g_all.tick - at < RUNS_TICKS;
}

int rac4_coop_mouse_turns(void) {
    return ran(g_all.aim_at[g_own]) || ran(g_all.gun_at[g_own]) || ran(g_all.follow_at[g_own]);
}

void rac4_coop_mouse_look(float left, float down, int levels) {
    if (isfinite(left) && isfinite(down)) {
        g_mine.left += left;
        g_mine.down += down;
    }

    g_mine.looks = 1;
    g_mine.levels = levels;
}

void rac4_coop_mouse_item(int32_t item) {
    g_mine.item = item;
}

/* The whole units of `angle`; the rest stays in it for the next tick. */
static int16_t units_of(float* angle) {
    const float units = fmaxf(-UNITS_MOST, fminf(UNITS_MOST, rintf(*angle * UNITS)));

    *angle -= units / UNITS;
    return (int16_t)units;
}

void rac4_coop_mouse_pad(struct coop_pad* pad) {
    pad->look[0] = pad->look[1] = 0;
    pad->flags = 0;

    if (g_mine.looks) {
        pad->look[0] = units_of(&g_mine.left);
        pad->look[1] = units_of(&g_mine.down);
        pad->flags = (uint16_t)(LOOKS | (g_mine.levels ? LEVELS : 0u));
    } else {
        g_mine.left = g_mine.down = 0;
    }
    if (g_mine.item > 0 && g_mine.item < 256) {
        pad->flags |= (uint16_t)(g_mine.item << ITEM_AT);
    }

    g_mine.looks = 0;
    g_mine.item = 0;
}

/* ---- The ticks ---- */

void rac4_coop_mouse_reset(void) {
    static int added;

    if (!added) {
        added = 1;
        coop_state_add((uint8_t*)&g_all, sizeof g_all);
    }

    memset(&g_all, 0, sizeof g_all);
    memset(&g_mine, 0, sizeof g_mine);
}

/* A pick from the quick select, as openrac_rac4_equip's. */
static void equip(unsigned player, int item) {
    const gaddr hero = mp_hero((int)player);
    const gaddr inventory = hero != 0 ? GREF(gaddr, hero + HERO_INVENTORY) : 0;

    if (inventory == 0 || GREF(int32_t, hero + HERO_ASKED) != 0
        || func_00548DA0(inventory, item) == 0) {
        return;
    }

    GREF(int32_t, hero + HERO_ASKED_ITEM) = item;
    GREF(int32_t, hero + HERO_ASKED) = 1;
}

void rac4_coop_mouse_tick(uint32_t tick, int own, const struct coop_pad pads[COOP_SEATS]) {
    const int play = GREF(int32_t, GAME_MODE) == MODE_PLAY;

    g_own = own;
    /* Never 0, which stands for a camera that has not run. */
    g_all.tick = tick + RUNS_TICKS;

    for (unsigned i = 0; i < COOP_SEATS; i++) {
        g_all.flags[i] = pads[i].flags;
        g_all.left[i] = (float)pads[i].look[0] / UNITS;
        g_all.down[i] = (float)pads[i].look[1] / UNITS;

        if (play && pads[i].flags >> ITEM_AT != 0) {
            equip(i, pads[i].flags >> ITEM_AT);
        }
    }
}

/* ---- The turns ---- */

static Vec vec_at(gaddr a) {
    return (Vec){GREF(float, a), GREF(float, a + 4u), GREF(float, a + 8u)};
}

static void put_vec(gaddr a, Vec v) {
    if (isfinite(v.x) && isfinite(v.y) && isfinite(v.z)) {
        GREF(float, a) = v.x;
        GREF(float, a + 4u) = v.y;
        GREF(float, a + 8u) = v.z;
    }
}

static float dot(Vec a, Vec b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static Vec cross(Vec a, Vec b) {
    return (Vec){a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

/* a * p + b * q */
static Vec mix(Vec a, float p, Vec b, float q) {
    return (Vec){a.x * p + b.x * q, a.y * p + b.y * q, a.z * p + b.z * q};
}

static Vec unit_or(Vec v, Vec other) {
    const float n = sqrtf(dot(v, v));

    return n > 1e-6f && isfinite(n) ? mix(v, 1.0f / n, v, 0) : other;
}

/* `v` turned by `angle` about the unit axis `up`. */
static Vec turned(Vec v, Vec up, float angle) {
    const float c = func_00453928(angle), s = func_00453940(angle);

    return mix(mix(v, c, cross(up, v), s), 1, up, dot(up, v) * (1.0f - c));
}

static float within(float v, float most) {
    return fmaxf(-most, fminf(most, v));
}

/* The sine of the angle whose sine is `sine`, made larger by the angle of `c` and `s`, within `most`. */
static float raised(float sine, float c, float s, float most) {
    const float level = sqrtf(fmaxf(0, 1.0f - sine * sine));

    /* Past straight up or down. */
    if (level * c - sine * s < 0) {
        return s > 0 ? most : -most;
    }

    return within(sine * c + level * s, most);
}

static float sine_of(Vec v, Vec up) {
    const float n = sqrtf(dot(v, v));

    return n > 1e-6f ? within(dot(v, up) / n, 1) : 0;
}

/* `v` at the elevation of `sine` above level, its length and its way round kept. */
static Vec at_elevation(Vec v, Vec up, float sine) {
    const float n = sqrtf(dot(v, v));
    const Vec level = mix(v, 1, up, -dot(v, up));
    const float h = sqrtf(dot(level, level));

    if (!(n > 1e-6f) || !(h > 1e-6f * n)) {
        return v;
    }

    return mix(level, n * sqrtf(1.0f - sine * sine) / h, up, n * sine);
}

/* The arc tangent of `x`, -1 to 1, to some 2e-7: halved twice, then its series. */
static float arc_tangent(float x) {
    float y = x / (1.0f + sqrtf(1.0f + x * x));

    y = y / (1.0f + sqrtf(1.0f + y * y));

    const float q = y * y;

    return 4.0f * y
           * (1.0f - q * (1.0f / 3.0f - q * (1.0f / 5.0f - q * (1.0f / 7.0f - q * (1.0f / 9.0f)))));
}

void rac4_coop_mouse_follow(unsigned player, gaddr data, gaddr tilt, const float up_at[3]) {
    if (player >= COOP_SEATS || data == 0 || data >= openrac_guest_ram_size - 0x200u) {
        return;
    }

    g_all.follow_at[player] = g_all.tick;

    const uint32_t locks = GREF(uint32_t, data + FOLLOW_FLAGS);
    const float left = g_all.left[player], down = g_all.down[player];

    /* The first-person camera and a gun have it first. */
    if (!(g_all.flags[player] & LOOKS) || ran(g_all.aim_at[player]) || ran(g_all.gun_at[player])) {
        g_all.held[player] = 0;
        return;
    }

    const Vec up = unit_or((Vec){up_at[0], up_at[1], up_at[2]}, (Vec){0, 0, 1});
    const gaddr at[2] = {data + FOLLOW_ARM, data + FOLLOW_EASED_ARM};
    Vec arm[2] = {vec_at(at[0]), vec_at(at[1])};

    if (left != 0 && !(locks & 1u)) {
        arm[0] = turned(arm[0], up, left);
        arm[1] = turned(arm[1], up, left);
    }

    if ((locks & 2u) != 0 || (down == 0 && (g_all.flags[player] & LEVELS) != 0)) {
        g_all.held[player] = 0;
    } else if (down != 0) {
        /* Looking down lifts the eye above the hero. */
        const float from = !g_all.held[player] || (g_all.flags[player] & LEVELS) != 0
                               ? sine_of(arm[0], up)
                               : g_all.sine[player];
        const float now = raised(from, func_00453928(down), func_00453940(down), SINE_MOST);
        /* How far it went, which is less at the end of its way: the cosine and sine of the difference. */
        const float from_level = sqrtf(fmaxf(0, 1.0f - from * from));
        const float now_level = sqrtf(fmaxf(0, 1.0f - now * now));
        const float c = now_level * from_level + now * from,
                    s = now * from_level - now_level * from;

        for (int i = 0; i < 2; i++) {
            arm[i] = at_elevation(arm[i], up, raised(sine_of(arm[i], up), c, s, ARM_SINE_MOST));
        }

        g_all.held[player] = 1;
        g_all.sine[player] = now;
    }

    if (left != 0 || down != 0) {
        put_vec(at[0], arm[0]);
        put_vec(at[1], arm[1]);
    }

    /* The tilt it is held at is the game's own aim, at rest; a stick at 0 would be the game's height. */
    if (g_all.held[player] && tilt != 0) {
        const float w = within(arc_tangent(g_all.sine[player]) / TILT_RANGE, 1);

        GREF(float, data + FOLLOW_TILT_TARGET) = w;
        GREF(float, data + FOLLOW_TILT_SPEED) = 0;
        GREF(float, tilt) = w * STICK_LEFT + (w < 0 ? -STICK_REST : STICK_REST);
    }
}

static float wrapped(float a) {
    return a > PI ? a - 2 * PI : a < -PI ? a + 2 * PI : a;
}

void rac4_coop_mouse_free_look(unsigned player, gaddr camera) {
    if (player >= COOP_SEATS || camera == 0 || camera >= openrac_guest_ram_size - 0x100u) {
        return;
    }

    g_all.aim_at[player] = g_all.tick;

    const float left = g_all.left[player], down = g_all.down[player];

    if (!(g_all.flags[player] & LOOKS) || (left == 0 && down == 0)) {
        return;
    }

    /* Held in a frame, a moving platform's, the game takes its angles from the look it kept. */
    if (GREF(uint32_t, camera + FPS_FRAME) != 0
        && !(GREF(uint16_t, camera + FPS_FLAGS) & FPS_FRAME_IGNORED)) {
        const Vec up = {0, 0, 1};
        const Vec look = turned(unit_or(vec_at(camera + FPS_LOOK), (Vec){1, 0, 0}), up, left);

        put_vec(camera + FPS_LOOK, turned(look, unit_or(cross(look, up), (Vec){0, -1, 0}), -down));
        return;
    }

    const float yaw = GREF(float, camera + FPS_YAW), pitch = GREF(float, camera + FPS_PITCH);

    if (isfinite(yaw) && isfinite(pitch)) {
        GREF(float, camera + FPS_YAW) = wrapped(yaw + left);
        GREF(float, camera + FPS_PITCH) = fmaxf(
            GREF(float, camera + FPS_PITCH_MIN),
            fminf(GREF(float, camera + FPS_PITCH_MAX), pitch + down)
        );
    }
}

void rac4_coop_mouse_gun(unsigned player, gaddr yaw, gaddr pitch) {
    if (player >= COOP_SEATS) {
        return;
    }

    g_all.gun_at[player] = g_all.tick;

    if (g_all.flags[player] & LOOKS) {
        GREF(float, yaw) = wrapped(GREF(float, yaw) + g_all.left[player]);
        GREF(float, pitch) += g_all.down[player];
    }
}
