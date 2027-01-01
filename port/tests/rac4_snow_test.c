/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's snow (rac4-ntsc/host/snow.c) with no disc: a camera and a weather made up here, and the
 * quads the window gets: in view, one batch with both pictures, moved by the wind.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../game/common/lib/world_quad.h"
#include "../game/rac4-ntsc/host/textures.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

void func_L00_005E1E20(void);

uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = 0x02000000u;
gaddr openrac_relocate_low, openrac_relocate_high;

enum {
    SNOW = 0x00270EC0,
    CONTEXT = 0x00237240,
    VIEW = 0x0021DD9C,
    PICTURE = 0x00274D9C
};

/* The weather's cell and period, and the camera's tangents and near distance, in the game's units. */
#define SIDE 3500.0f
#define PERIOD 28000.0f
#define TAN_X 0.62f
#define TAN_Y 0.48f
#define NEAR_AT 200.0f

static void check(int ok, int line) {
    if (!ok) {
        fprintf(stderr, "rac4 snow check failed at line %d\n", line);
        exit(1);
    }
}

#define CHECK(value) check((value), __LINE__)

gaddr openrac_relocate_data(gaddr address) {
    return address;
}

gaddr openrac_relocate_level_data(int from, gaddr address) {
    CHECK(from == 0);
    return address;
}

static const unsigned char fix_on = 1;
static float wider = 1.0f;

const unsigned char* openrac_game_fix(const char* key) {
    CHECK(strcmp(key, "fix_wide_moby_effects") == 0);
    return &fix_on;
}

float openrac_game_view_opened(void) {
    return 1.0f;
}

/* Supplies the window's width to the single view in views.c. */
float openrac_game_picture_wider(void) {
    return wider;
}

int rac4_strip_image(uint64_t texture, openrac_game_ui_image* out) {
    /* Eight texels a side of 32 bits at the place the game loaded them, with their own alpha. */
    CHECK(texture == (0x4CC004000ull | 0x2A40u));
    out->width = out->height = 8;
    return OPENRAC_STRIP_IMAGE;
}

openrac_strip_settings openrac_strip_state_now(void) {
    return (openrac_strip_settings){.depth = 0x31000118u};
}

enum {
    MOST = 20000
};

/* Two alternating pictures per player, so the other view can draw in between. */
static openrac_game_quad quads[4][MOST];
static int counts[4], latest[2], now;

/* Fails the test if the synthetic grid could not be allocated. */
_Noreturn void openrac_game_crash(const char* reason) {
    fprintf(stderr, "%s\n", reason);
    exit(1);
}

/* Checks that the image and settings reach the shared material once per field. */
int openrac_world_quad_prepare(openrac_world_quad* quad, int found) {
    CHECK(found == OPENRAC_STRIP_IMAGE && quad->quad.image.width == 8);
    CHECK(quad->settings.blend == 0x44 && quad->settings.tests == 0x73001);
    CHECK(quad->settings.depth == 0x31000118u);
    return 1;
}

/* The preceding corners of the same player in draw order, copied before the call returns. */
static int matches[MOST];

/* Compares every retained position against the preceding draw in strictly increasing order. */
void openrac_game_weather(
    const openrac_game_quad* quad, const openrac_weather_flake* flakes, uint32_t count
) {
    int last = 0;

    CHECK(count > 0 && count < MOST && counts[now] == 0);
    /* The repeated eight-texel image starts and ends half a texel inside the crop. */
    CHECK(quad->st[0][0] == 5.5f / 8 && quad->st[3][1] == 13.5f / 8);

    /* Save the order and both endpoints before the host reuses its scratch field. */
    for (unsigned n = 0; n < count; ++n) {
        const openrac_weather_flake* flake = &flakes[n];
        openrac_game_quad* drawn = &quads[now][counts[now]++];

        *drawn = *quad;
        memcpy(drawn->corner, flake->corner, sizeof drawn->corner);
        /* The alpha byte is shared by all four corners. */
        drawn->rgba[0] |= (uint32_t)flake->alpha << 24;
        matches[n] = -1;

        /* A new flake has no previous position. */
        if (flake->previous) {
            /* Vanished flakes can leave gaps, but a survivor cannot pass another. */
            while (last < counts[now ^ 1]
                   && memcmp(quads[now ^ 1][last].corner, flake->previous, sizeof drawn->corner)) {
                ++last;
            }

            CHECK(last < counts[now ^ 1]);
            matches[n] = last++;
        }
    }
}

/* The game's own: a tick of wind on the drift. */
static float drift_tick;

void func_L00_005E1E20__game(void) {
    float drift = GREF(float, SNOW + 0x120) + drift_tick;

    drift += drift < 0.0f ? PERIOD : drift >= PERIOD ? -PERIOD : 0.0f;
    GREF(float, SNOW + 0x120) = drift;
    GREF(int32_t, SNOW + 0x17C) += 1;
}

/* Looks along x from the origin: y goes to the left, z up. */
static void set_up(void) {
    const float across[3] = {0.0f, -1.0f, 0.0f}, down[3] = {0.0f, 0.0f, -1.0f},
                in[3] = {1.0f, 0.0f, 0.0f};

    for (int i = 0; i < 3; ++i) {
        const gaddr row = SNOW + 0xC0u + 16u * (gaddr)i;

        GREF(float, row) = across[i] / (TAN_X * NEAR_AT);
        GREF(float, row + 4u) = down[i] / (TAN_Y * NEAR_AT);
        GREF(float, row + 8u) = in[i] / NEAR_AT;
        GREF(float, row + 12u) = in[i] / NEAR_AT;
    }

    GREF(float, SNOW + 0x150) = TAN_X;
    GREF(float, SNOW + 0x154) = TAN_Y;
    GREF(float, SNOW + 0x158) = NEAR_AT;
    GREF(float, SNOW + 0x15C) = 10000.0f;
    GREF(float, SNOW + 0x160) = 1.25f;
    GREF(float, SNOW + 0x164) = 1.5f;
    GREF(float, SNOW + 0x168) = 1.75f;
    GREF(float, SNOW + 0x16C) = 1.1f;
    GREF(float, SNOW + 0x3EC8) = SIDE;
    GREF(float, SNOW + 0x3ECC) = PERIOD;
    GREF(float, SNOW + 0x3EFC) = 1.0f;
    GREF(float, SNOW + 0x3F00) = 160.0f;
    GREF(float, SNOW + 0x3F04) = 120.0f;
    GREF(float, SNOW + 0x3F08) = 90.0f;
    GREF(float, SNOW + 0x3F0C) = 48.0f;
    GREF(float, SNOW + 0x3F10) = 10.0f;
    GREF(float, SNOW + 0x3F14) = 250.0f;
    GREF(float, SNOW + 0x3F18) = 20.0f;
    GREF(float, SNOW + 0x3F20) = 1000.0f;
    GREF(float, CONTEXT + 0xA0) = NEAR_AT;
    GREF(float, CONTEXT + 0x190) = 256.0f;
    GREF(float, CONTEXT + 0x194) = 208.0f;
    GREF(uint32_t, PICTURE) = 0x2A40u << 8;
}

/* A picture of the snow; how many of its flakes the last one had too. */
static int picture(void) {
    const int player = GREF(int32_t, VIEW);
    int kept = 0;

    /* The low bit selects the picture within this player's pair. */
    latest[player] ^= 1;
    now = 2 * player + latest[player];
    counts[now] = 0;
    func_L00_005E1E20();

    /* Only survivors have a slot in the preceding picture. */
    for (int i = 0; i < counts[now]; ++i) {
        kept += matches[i] >= 0;
    }

    return kept;
}

/* The middle of a quad, along `axis`. */
static float middle(const openrac_game_quad* q, int axis) {
    return 0.25f
           * (q->corner[0][axis] + q->corner[1][axis] + q->corner[2][axis] + q->corner[3][axis]);
}

/* How far to the side the picture's flakes go, for each unit ahead. */
static float widest(void) {
    float most = 0.0f;

    for (int i = 0; i < counts[now]; ++i) {
        const openrac_game_quad* q = &quads[now][i];

        CHECK(
            middle(q, 0) > 0.0f && (q->rgba[0] & 0xFFFFFFu) == 0x5A78A0u && q->rgba[0] >> 24 <= 48
        );
        most = fmaxf(most, fabsf(middle(q, 1)) / middle(q, 0));
    }

    return most;
}

/* Checks that a full cell settles in the same draw order when its noise stops moving. */
static void test_full_cell_at_rest(void) {
    /* The last flake at the host limit of 128 needs the last noise samples too. */
    GREF(float, SNOW + 0x3F18) = 128.0f;
    GREF(float, SNOW + 0x174) = 0.5f;
    picture();

    /* The endpoints now use the same phase, so each streak has the same corners next tick. */
    picture();
    picture();
    CHECK(counts[now] > 0 && counts[now] == counts[now ^ 1]);

    /* One cell's noise must leave the next cell's positions and identities intact. */
    for (int i = 0; i < counts[now]; ++i) {
        const openrac_game_quad* a = &quads[now][i];
        const openrac_game_quad* b = &quads[now ^ 1][i];

        CHECK(matches[i] == i);
        CHECK(memcmp(a->corner, b->corner, sizeof a->corner) == 0);
    }
}

/* Checks both directions of a player switch while the second camera turns. */
static void test_two_views(void) {
    /* Turn the across and forward rows of the synthetic clip matrix by a quarter radian. */
    const float x = cosf(0.25f);
    const float y = sinf(0.25f);

    GREF(int32_t, VIEW) = 1;
    CHECK(picture() == 0 && counts[now] > 0);
    GREF(float, SNOW + 0xC0) = y / (TAN_X * NEAR_AT);
    GREF(float, SNOW + 0xD0) = -x / (TAN_X * NEAR_AT);
    GREF(float, SNOW + 0xC8) = x / NEAR_AT;
    GREF(float, SNOW + 0xCC) = x / NEAR_AT;
    GREF(float, SNOW + 0xD8) = y / NEAR_AT;
    GREF(float, SNOW + 0xDC) = y / NEAR_AT;

    /* The turn leaves some flakes in view and brings others into the next picture. */
    const int survivors = picture();

    CHECK(survivors > 0);
    const int next = picture();

    CHECK(next > 0 && counts[now] > survivors);

    /* Both views must still match their own preceding corners after the switch. */
    GREF(int32_t, VIEW) = 0;
    CHECK(picture() > 0);
    GREF(int32_t, VIEW) = 1;
    CHECK(picture() > 0);
}

/* Runs the field checks on made-up guest memory. */
int main(void) {
    openrac_guest_base = calloc(1, openrac_guest_ram_size);
    CHECK(openrac_guest_base != NULL);
    set_up();

    /* No flakes for a weather without any. */
    GREF(float, SNOW + 0x3F18) = 0.0f;
    CHECK(picture() == 0 && counts[now] == 0);
    GREF(float, SNOW + 0x3F18) = 20.0f;

    /* Still air: the same flakes in the same places, all in view. */
    picture();

    const int narrow = counts[now];

    CHECK(narrow > 60 && narrow < 400 && widest() < TAN_X * 1.02f);
    CHECK(picture() == narrow && counts[now] == narrow);
    CHECK(middle(&quads[0][3], 2) == middle(&quads[1][3], 2));

    /* Wind along x, over the drift's return to its start: each flake keeps its identity, and is a tick
     * of wind further on. */
    drift_tick = 60.0f;
    GREF(float, SNOW + 0x140) = 60.0f * 60.0f;
    GREF(float, SNOW + 0x120) = PERIOD - 90.0f;
    picture();

    for (int tick = 0; tick < 6; ++tick) {
        CHECK(picture() > counts[now] * 8 / 10);

        for (int i = 0; i < counts[now]; ++i) {
            /* Only a flake present in both pictures can show a step of wind. */
            if (matches[i] >= 0) {
                const float moved =
                    middle(&quads[now][i], 0) - middle(&quads[now ^ 1][matches[i]], 0);

                /* A tick of wind in world units, allowing the streak's changing length. */
                CHECK(fabsf(moved - 60.0f / 1024.0f) < 0.02f);
            }
        }
    }

    /* A wide picture has them out to its sides, and as many more. */
    wider = 4.0f / 3.0f;
    picture();
    picture();
    CHECK(widest() > TAN_X * 1.2f && widest() < TAN_X * wider * 1.02f);
    CHECK(counts[now] > narrow * 11 / 10);

    test_two_views();

    /* Only those before the plane. */
    GREF(float, SNOW + 0x3EF8) = 1.0f;
    GREF(float, SNOW + 0x3EFC) = 0.0f;
    picture();

    for (int i = 0; i < counts[now]; ++i) {
        CHECK(middle(&quads[now][i], 2) > -0.6f);
    }

    /* The weather stands still for the full cell check. */
    drift_tick = 0.0f;
    GREF(float, SNOW + 0x140) = 0.0f;
    test_full_cell_at_rest();
    puts("rac4 snow: flakes in view, their identity, the wind, a wide picture and the plane");
    return 0;
}
