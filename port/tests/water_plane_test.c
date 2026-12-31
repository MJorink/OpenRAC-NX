/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The open water of the later games (common/lib/water_plane.c) as strips, from a view and a water made
 * up here: where its grid lies, how far it reaches in a wider picture and to the far plane, its waves,
 * its two layers and the settings each is drawn with.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "game/common/lib/water_plane.h"
#include "openrac/frame.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = 0x02000000u;
gaddr openrac_guest_sp = 0x01FF0000u;

gaddr openrac_guest_frame(uint32_t size) {
    openrac_guest_sp = (openrac_guest_sp - size) & ~15u;
    return openrac_guest_sp;
}

static void check(int ok, int line) {
    if (!ok) {
        fprintf(stderr, "water plane check failed at line %d\n", line);
        exit(1);
    }
}

#define CHECK(value) check((value), __LINE__)

static const unsigned char fix_on = 1;

const unsigned char* openrac_game_fix(const char* key) {
    (void)key;
    return &fix_on;
}

float openrac_game_view_opened(void) {
    return 1.0f;
}

static int free_camera;
static const float free_eye[3] = {0, 0, 5}, free_forward[3] = {0, 0, -1};

int openrac_game_free_camera(float eye[3], float forward[3]) {
    memcpy(eye, free_eye, sizeof free_eye);
    memcpy(forward, free_forward, sizeof free_forward);
    return free_camera;
}

/* What the strips follow a free camera by, and the vertices of those drawn with it. */
static openrac_frame_follow_desc follow;
static int following, follows;
static openrac_frame_strip_vertex* drawn;
static uint32_t drawn_count;

void openrac_frame_strips_follow(const openrac_frame_follow_desc* desc) {
    following = desc != NULL;

    if (desc != NULL) {
        void* data = malloc(desc->size);

        CHECK(data != NULL);
        memcpy(data, desc->data, desc->size);
        follow = *desc;
        follow.data = data;
        drawn = calloc(desc->vertices, sizeof *drawn);
        CHECK(drawn != NULL);
        drawn_count = 0;
        ++follows;
    }
}

#define VIEW 0x1000u
#define CONTEXT 0x2000u
#define VARS 0x3000u
#define WAVES 0x4000u
#define CLIP 0x5000u

/* The settings in effect, and what the strips came to. */
static uint64_t settings[0x100];
static int begun, strips, plains;
static float side, far_x, low, high;
static uint32_t first_colour, surface_colour;

static void set(int name, uint64_t word) {
    settings[name] = word;
}

static uint64_t texture(int n) {
    return 0x1000u + (uint64_t)n;
}

static void begin(void) {
    ++begun;
}

/* The reflection first, then the surface over it, each with its own tests. */
static void take(const openrac_strip* strip) {
    const int surface = strips++ & 1;

    /* Two rows of 65 points across the view and 12 past either side. */
    CHECK(begun == 1 && strip->count == 2 * (65 + 2 * 12) && (strip->flags & OPENRAC_STRIP_LIQUID) != 0);
    CHECK(settings[0x47] == (surface ? 0x5000Bu : 0x51001u));
    CHECK(settings[0x42] == ((uint64_t)(surface ? 0x40 : 0x20) << 32 | 0x64u));
    plains += strip->plain;

    /* The surface has effect texture 5 of the game's, the reflection none. */
    if (surface) {
        const int32_t own = GREF(int32_t, VARS);
        const uint32_t image = own < 0 ? 0x16u : 0x62u + (uint32_t)own;

        CHECK(settings[0x06] == 0x1000u + image && !strip->plain);
        surface_colour = GREF(uint32_t, strip->colours);
    } else {
        first_colour = GREF(uint32_t, strip->colours);
    }

    for (int i = 0; i < strip->count; ++i) {
        const float* at = (const float*)G(strip->positions + 12u * (gaddr)i);

        if (following) {
            CHECK(drawn_count < follow.vertices);
            openrac_frame_strip_vertex* v = &drawn[drawn_count++];

            memcpy(v->position, at, sizeof v->position);
            memcpy(v->st, G(strip->coordinates + 8u * (gaddr)i), sizeof v->st);
            v->rgba = GREF(uint32_t, strip->colours + 4u * (gaddr)i);
        }

        CHECK(isfinite(at[0]) && isfinite(at[1]) && isfinite(at[2]));
        side = strips <= 2 ? fmaxf(side, fabsf(at[1])) : side;
        far_x = fmaxf(far_x, at[0]);
        low = fminf(low, at[2]);
        high = fmaxf(high, at[2]);
    }
}

/* Draws `water` from nothing drawn. */
static int draw(const openrac_water_plane* water) {
    begun = strips = plains = 0;
    side = far_x = high = 0.0f;
    low = 1000.0f;
    memset(settings, 0, sizeof settings);
    return openrac_water_plane_draw(water);
}

/* Checks both layers of each row pair with one constant wave in each fade group. */
static void check_fade(const openrac_strip* strip) {
    /* Each pair of strips joins the same rows, nearer vertex first. */
    const int pair = strips / 2;

    take(strip);

    /* The two ends of a column lie on consecutive rows. */
    for (int n = 0; n < 2; ++n) {
        const int row = pair + n;
        /* The high waves fade over the first 50 rows, the low ones over the next 50. */
        const float high_part = fmaxf(0.0f, (float)(50 - row) / 50.0f);
        const float low_part = fminf(1.0f, fmaxf(0.0f, (float)(100 - row) / 50.0f));
        /* Each vertex has three floats with height last. */
        const float* at = G(strip->positions + 12u * (gaddr)n);
        /* Height two plus a unit low wave and a half unit high wave at their crests. */
        const float expected = 2.0f + (low_part + 0.5f * high_part);

        CHECK(at[2] == expected);
    }
}

/* Checks the fade through the flat final rows without changing the other draws' waves. */
static void test_row_fades(openrac_water_plane water) {
    /* Wave four begins the second group of records, each 0x1C bytes long. */
    const gaddr upper = WAVES + 4u * 0x1Cu;

    /* A quarter turn in radians puts both waves at their maximum. */
    const float crest = 1.5707963f;

    /* Unit and half unit amplitudes at the start and phase at +0xC, with no drift. */
    GREF(float, WAVES) = 1.0f;
    GREF(float, WAVES + 0xCu) = crest;
    GREF(float, upper) = 0.5f;
    GREF(float, upper + 0xCu) = crest;
    water.strip = check_fade;
    /* Each of the 104 pairs draws two layers. */
    CHECK(draw(&water) == 1 && strips == 208);
    /* Clear both amplitudes and phases (+0xC) for the flat grid. */
    GREF(float, WAVES) = 0.0f;
    GREF(float, WAVES + 0xCu) = 0.0f;
    GREF(float, upper) = 0.0f;
    GREF(float, upper + 0xCu) = 0.0f;
}

/* The free camera's water laid again from what its strips follow it by: from the same place the same
 * strips, from another the same waves with its own reflection, and none from under the water. */
static void check_laid_again(void) {
    openrac_frame_strip_vertex* laid = calloc(follow.vertices, sizeof *laid);

    CHECK(laid != NULL && !following && drawn_count == follow.vertices);
    CHECK(follow.lay(follow.data, free_eye, free_forward, laid) == 1);
    CHECK(memcmp(laid, drawn, follow.vertices * sizeof *laid) == 0);

    const float far_eye[3] = {3000, 0, 30}, under[3] = {0, 0, 1};
    float nearest = 1e9f;

    CHECK(follow.lay(follow.data, far_eye, free_forward, laid) == 1);

    for (uint32_t i = 0; i < follow.vertices; ++i) {
        const float x = laid[i].position[0] - far_eye[0];

        nearest = fminf(nearest, hypotf(x, laid[i].position[1]));
        CHECK(laid[i].position[2] >= 1.5f && laid[i].position[2] <= 2.5f);
        CHECK(isfinite(laid[i].st[0]) && isfinite(laid[i].st[1]));
    }

    CHECK(nearest < 1.0f);
    CHECK(follow.lay(follow.data, under, free_forward, laid) == 0);
    free(laid);
}

int main(void) {
    openrac_guest_base = calloc(1, openrac_guest_ram_size);
    CHECK(openrac_guest_base != NULL);

    /* The eye 40 units up, looking along x. */
    GREF(float, VIEW + 0x148u) = 40.0f;
    GREF(float, VIEW + 0x160u) = 1.0f;
    GREF(float, VIEW + 0x174u) = 1.0f;
    GREF(float, VIEW + 0x188u) = 1.0f;
    GREF(float, CONTEXT + 0xB0u) = 0.6f;
    GREF(float, CONTEXT + 0xB4u) = 0.45f;

    /* The water at height 2: a surface texture and no reflection's. */
    GREF(int32_t, VARS + 0x00u) = 5;
    GREF(int32_t, VARS + 0x04u) = -1;
    GREF(float, VARS + 0x24u) = 8.0f;
    GREF(uint8_t, VARS + 0x33u) = 0x40;
    GREF(uint8_t, VARS + 0x34u) = 0x60;
    GREF(uint8_t, VARS + 0x37u) = 0x20;
    GREF(float, VARS + 0x4Cu) = 2.0f;

    openrac_water_plane water =
        {.view = VIEW,
         .context = CONTEXT,
         .vars = VARS,
         .waves = WAVES,
         .row_unit = 1.0f,
         .picture_wider = 1.0f,
         .texture_base = 0x62,
         .white_texture = -1,
         .tests_after = 0x50000u,
         .set = set,
         .texture = texture,
         .begin = begin,
         .strip = take};

    test_row_fades(water);

    /* 105 rows make 104 pairs of two layers, flat at the water's height, out to the horizon. */
    CHECK(draw(&water) == 1 && strips == 208 && plains == 104);
    CHECK(low == 2.0f && high == 2.0f && far_x > 900.0f);
    CHECK((first_colour & 0xFFu) == 0x60u && settings[0x47] == 0x50000u);

    /* A wider picture's water reaches further to the sides. */
    const float narrow = side;

    water.picture_wider = 1.75f;
    CHECK(draw(&water) == 1 && side > narrow * 1.7f);
    water.picture_wider = 1.0f;

    /* With a white texture for the missing one, which doubles a colour, half of it. */
    water.white_texture = 0x16;
    CHECK(draw(&water) == 1 && plains == 0 && (first_colour & 0xFFu) == 0x30u);
    water.white_texture = -1;

    /* Wave 4, the first high wave, has a constant crest of half a unit. Its group fades to
     * zero halfway out, leaving the horizon flat at height 2. Each wave occupies 0x1C bytes. */
    const gaddr crest = WAVES + 4u * 0x1Cu;

    GREF(float, crest) = 0.5f;
    /* A quarter turn at the phase field, with no spatial or time step. */
    GREF(float, crest + 0x0Cu) = 1.5707963f;
    CHECK(draw(&water) == 1 && low == 2.0f && high == 2.5f);
    GREF(float, crest) = 0.0f;

    /* One wave of half a unit. */
    GREF(float, WAVES) = 0.5f;
    GREF(float, WAVES + 0x10u) = 0.7f;
    water.reach = 0.5f;
    CHECK(draw(&water) == 1 && low < 1.6f && low >= 1.5f && high > 2.4f && high <= 2.5f);

    /* A far plane 400 units ahead: the rows before it and none past it. */
    GREF(float, CLIP + 0x08u) = 1.0f / 1024.0f;
    GREF(float, CLIP + 0x38u) = -400.0f;
    water.to_clip = CLIP;
    CHECK(draw(&water) == 1 && strips < 208 && strips > 190 && far_x < 400.0f && far_x > 200.0f);

    /* One nearer than the water's first row leaves none of it. */
    GREF(float, CLIP + 0x38u) = -1.0f;
    CHECK(draw(&water) == 1 && strips == 0);
    water.to_clip = 0;

    /* A colour of 101, halved by the white texture: 51 rounded, 50 with its fraction dropped. */
    water.white_texture = 0x16;
    GREF(int32_t, VARS + 0x00u) = -1;
    GREF(uint8_t, VARS + 0x30u) = 101;
    CHECK(draw(&water) == 1 && (surface_colour & 0xFFu) == 51u);
    water.cut_colours = 1;
    CHECK(draw(&water) == 1 && (surface_colour & 0xFFu) == 50u);
    water.cut_colours = 0;
    water.white_texture = -1;
    GREF(int32_t, VARS + 0x00u) = 5;

    /* From under the water, and looking up, nothing. */
    GREF(float, VIEW + 0x148u) = 1.0f;
    CHECK(draw(&water) == 0 && begun == 0 && strips == 0 && follows == 0);
    /* The free camera is above the surface even when the game's own camera is below. */
    free_camera = 1;
    CHECK(draw(&water) == 1 && strips == 4 * 208 && plains == 4 * 104);
    check_laid_again();
    free((void*)follow.data);
    free(drawn);
    free(openrac_guest_base);

    return 0;
}
