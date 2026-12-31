/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked's snow, dust and embers (snow_update_and_draw, level 0's 0x005E1E20; screen_effects_draw
 * runs it with the level's weather record). The game keeps a grid of cells round the camera that drifts
 * with the wind, and its vector program 11 draws a few flakes in each: a flake is a streak from where it
 * was on the last picture's screen to where it is on this one's (worked out from the program).
 *
 * The game's routine still runs: it moves the wind, the noise and the camera it keeps. Its packet is not
 * sent. Each view gives the window one batch of world quads with both pictures for motion. Two
 * things differ on purpose. The cells are looked for in the view as wide as the picture, and a cell's
 * flakes come from its own place, not from a record the game deals out to the cells in its narrower
 * view, so a flake keeps its place when the camera turns. And each player of a split screen keeps the
 * camera of his own last picture; the game has one for all, so its streaks there join two views.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "../../common/lib/ee_number.h"
#include "../../common/lib/world_quad.h"
#include "draw_state.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "textures.h"
#include "views.h"

/* The effect's state (level 0's). Lengths are in 1024ths of the world's unit. */
#define SNOW OPENRAC_LDATA(0, 0x00270EC0u)

enum {
    SNOW_CLIP = 0xC0,      /* world to clip, without the camera's place: four rows */
    SNOW_EYE = 0x110,      /* the camera */
    SNOW_DRIFT = 0x120,    /* where the grid starts, from 0 to its period */
    SNOW_WIND = 0x140,     /* a second's drift */
    SNOW_TANGENTS = 0x150, /* half the view's, then near and far */
    SNOW_NOISE = 0x160,    /* the last four of the noise's numbers */
    SNOW_PHASE = 0x174,    /* how far the noise is from one number to the next */
    SNOW_TICK = 0x17C,
    SNOW_CELL = 0x3EC8, /* a cell's side, and the grid's period, eight of them */
    SNOW_PERIOD = 0x3ECC,
    SNOW_PLANE = 0x3EF0, /* flakes behind this plane are left out */
    SNOW_COLOUR = 0x3F00,
    SNOW_SHORT = 0x3F10, /* how much stronger a short streak is, in pixels */
    SNOW_SIZE = 0x3F14,
    SNOW_COUNT = 0x3F18, /* a cell's number of flakes */
    SNOW_SWAY = 0x3F20   /* how far the noise moves a flake */
};

/* The view context: how many pixels half the clip space is, and the near distance. */
#define VIEW_CONTEXT 0x00237240u
#define VIEW_SCALE 0x190u
#define VIEW_NEAR 0xA0u
/* The player whose view is drawn. */
#define CURRENT_VIEW 0x0021DD9Cu
/* The flakes' picture: its place in texture memory, in the upper bits of a word. */
#define PICTURE OPENRAC_LDATA(0, 0x00274D9Cu)

#define UNIT 1024.0f
#define VIEWS 4
/* Ticks after which a view's last picture says nothing about how flakes moved. */
#define LAST_TICKS 8
/* The most flakes of a cell; the weathers' most is 70. */
#define FLAKES 128
/* The most cells from the camera to the end of the grid, far more than any weather's three. */
#define CELLS 16

void func_L00_005E1E20__game(void);

typedef struct vec3 {
    float x, y, z;
} vec3;

/* What a picture of a view was drawn with. */
typedef struct view_then {
    int valid;
    int32_t tick;
    float phase;
    vec3 eye;
    float clip[16];
} view_then;

/* Lexicographic order survives a drift wrap because draw_cells counts whole periods. */
typedef struct slot {
    int cell[3]; /* Unwrapped coordinates in traversal order. */
    int index;   /* Position in the cell's noise series. */
} slot;

/* One view's visible flakes, in the order draw_cells visits them. */
typedef struct field {
    slot* slots;                   /* Parallel to the flakes, private to the game thread. */
    openrac_weather_flake* flakes; /* Borrowed by the window only during capture. */
    unsigned count;                /* Visible flakes this picture. */
    unsigned capacity;             /* Space in both arrays. */
} field;

/* Last draw of each player and one scratch field, reused by the game thread. */
static field s_fields[VIEWS];
static field s_next;

/* What a picture's flakes have in common. */
typedef struct picture {
    view_then then, now;
    /* The clip space's axes across, down and into the picture, each over the square of its length,
     * and the camera. The fourth number is 0: four at a time are one step for the processor. */
    float back[3][4], eye[4];
    /* Pixels for half the clip space, and how much further than it the view is open. */
    float scale[2], open[2];
    /* The wind since the last picture and the noise's displacement at both ends of each streak. */
    vec3 wind;
    float sway;
    vec3 sway_then[FLAKES];
    vec3 sway_now[FLAKES];
    /* The weather: a cell's side and flakes, the plane, and how a flake looks. */
    float side;
    int count;
    float plane[4], size, shorter, alpha, end;
    uint32_t colour;
    int view;
    openrac_strip_settings settings;
    openrac_game_ui_image image;
    int found;
    unsigned cursor; /* Next possible match in this player's last field. */
} picture;

static view_then s_last[VIEWS];
/* How many of the grid's periods the drift has gone, by axis, and where it was. */
static int s_turns[3];
static float s_drift[3];

static float word(gaddr at) {
    return openrac_ee_number(GREF(float, at));
}

static vec3 vector(gaddr at) {
    return (vec3){word(at), word(at + 4u), word(at + 8u)};
}

/* The chip's random numbers: 23 bits shifted by one, the sum of bits 4 and 22 below, as a float from 1
 * to 2. Each number of a series comes from the last and the one four back. */
static float next_number(float last, float fourth) {
    uint32_t a, b;

    memcpy(&a, &last, 4);
    memcpy(&b, &fourth, 4);

    const uint32_t r = (a ^ b) & 0x7FFFFFu;
    const uint32_t out = 0x3F800000u | ((r << 1 | ((r >> 4 ^ r >> 22) & 1u)) & 0x7FFFFFu);
    float value;

    memcpy(&value, &out, 4);
    return value;
}

/* Fills `out` to `count` numbers from its first four. */
static void fill_series(float* out, int count) {
    for (int i = 4; i < count; ++i) {
        out[i] = next_number(out[i - 1], out[i - 4]);
    }
}

/* Mixes `value` into the hash `h`. */
static uint32_t mix(uint32_t h, uint32_t value) {
    h = (h ^ value) * 0x9E3779B1u;
    return h ^ h >> 15;
}

/* The weights of the noise's four numbers at `t` between the middle two. */
static void curve(float t, float out[4]) {
    const float t2 = t * t, t3 = t2 * t;

    out[0] = -t3 + 2.0f * t2 - t;
    out[1] = t3 - 2.0f * t2 + 1.0f;
    out[2] = -t3 + t2 + t;
    out[3] = t3 - t2;
}

/* Computes the displacement at one phase for every flake index, shared across cells. */
static void sway_flakes(const picture* s, const float* numbers, float phase, vec3* out) {
    /* The curve uses four consecutive noise samples. */
    float weights[4];

    curve(phase, weights);

    /* Consecutive flakes use the same noise series one sample further along. */
    for (int k = 0; k < s->count; ++k) {
        const float* n = numbers + k;
        /* The noise runs from 1 to 2, centred on 1.5. */
        vec3 v = {-1.5f, -1.5f, -1.5f};

        /* The three axes start one sample apart. */
        for (int i = 0; i < 4; ++i) {
            v.x += weights[i] * n[i];
            v.y += weights[i] * n[i + 1];
            v.z += weights[i] * n[i + 2];
        }

        out[k] = (vec3){v.x * s->sway, v.y * s->sway, v.z * s->sway};
    }
}

static vec3 add(vec3 a, vec3 b) {
    return (vec3){a.x + b.x, a.y + b.y, a.z + b.z};
}

static vec3 less(vec3 a, vec3 b) {
    return (vec3){a.x - b.x, a.y - b.y, a.z - b.z};
}

/* `p` in the clip space of `view`. */
static void to_clip(const view_then* view, vec3 p, float out[4]) {
    const vec3 r = less(p, view->eye);

    for (int i = 0; i < 4; ++i) {
        out[i] = r.x * view->clip[i] + r.y * view->clip[4 + i] + r.z * view->clip[8 + i]
                 + view->clip[12 + i];
    }
}

/* The points of the world at the pixels (x[k], y[k]) from the picture's middle, `w` deep in the clip
 * space: the two corners of a streak's end. */
static void to_world(
    const picture* s, const float x[2], const float y[2], float w, float out[2][4]
) {
    const float c = w - s->now.clip[15];
    float deep[4], place[4];

    /* Both corners are as deep. */
    for (int i = 0; i < 4; ++i) {
        deep[i] = s->back[2][i] * c;
    }

    for (int k = 0; k < 2; ++k) {
        const float a = x[k] / s->scale[0] * w - s->now.clip[12];
        const float b = y[k] / s->scale[1] * w - s->now.clip[13];

        /* Worked out apart from `out`, which the compiler cannot tell from the picture's numbers. */
        for (int i = 0; i < 4; ++i) {
            place[i] = (s->eye[i] + s->back[0][i] * a + s->back[1][i] * b + deep[i]) / UNIT;
        }

        place[3] = 1.0f;
        memcpy(out[k], place, sizeof place);
    }
}

static int in_view(const picture* s, const float c[4]) {
    return c[3] > 0.0f && fabsf(c[0]) <= c[3] * s->open[0] && fabsf(c[1]) <= c[3] * s->open[1]
           && fabsf(c[2]) <= c[3];
}

/* Makes space for a whole cell before visiting its flakes. */
static void reserve_cell(unsigned count) {
    /* The scratch field normally has room left from the preceding picture. */
    if (s_next.count + count <= s_next.capacity) {
        return;
    }

    /* The grid is bounded by CELLS in each direction and FLAKES per cell. */
    const unsigned capacity = (s_next.count + count) * 2;
    slot* slots = realloc(s_next.slots, capacity * sizeof *slots);
    openrac_weather_flake* flakes = realloc(s_next.flakes, capacity * sizeof *flakes);

    /* Both arrays must grow together. */
    if (!slots || !flakes) {
        openrac_game_crash("cannot allocate weather field");
    }

    s_next.slots = slots;
    s_next.flakes = flakes;
    s_next.capacity = capacity;
}

/* Orders visible slots by cell, then by flake within the cell. */
static int compare_slot(const slot* a, const slot* b) {
    /* The first differing axis decides which cell comes first. */
    for (int axis = 0; axis < 3; ++axis) {
        /* Avoid subtracting distant signed coordinates. */
        if (a->cell[axis] != b->cell[axis]) {
            return a->cell[axis] < b->cell[axis] ? -1 : 1;
        }
    }

    return a->index - b->index;
}

/* Joins the two ordered fields, passing each vanished flake once. */
static openrac_weather_flake* append_flake(picture* s, const int cell[3], int index) {
    const field* last = &s_fields[s->view];
    const slot key = {{cell[0], cell[1], cell[2]}, index};
    openrac_weather_flake* flake = &s_next.flakes[s_next.count];

    s_next.slots[s_next.count++] = key;
    flake->previous = NULL;

    /* Stop at the first surviving slot or one still to come. */
    while (s->cursor < last->count) {
        const int order = compare_slot(&last->slots[s->cursor], &key);

        /* A new flake starts at this tick's place. */
        if (order > 0) {
            break;
        }

        const unsigned at = s->cursor++;

        /* Match this player's last corners before the scratch field takes their place. */
        if (order == 0) {
            flake->previous = last->flakes[at].corner;
            break;
        }
    }

    return flake;
}

/* Draws the flake that was at `from` in the last picture and is at `to` in this one, both in clip
 * space, with no more than `most` alpha. */
static void draw_flake(
    const picture* s,
    const float from[4],
    const float to[4],
    float most,
    openrac_weather_flake* flake
) {
    const float x0 = from[0] / from[3] * s->scale[0], y0 = from[1] / from[3] * s->scale[1];
    const float x1 = to[0] / to[3] * s->scale[0], y1 = to[1] / to[3] * s->scale[1];
    const float size = s->size / from[3];
    float dx = x1 - x0, dy = y1 - y0;

    /* One that stands lies across. */
    if (dx == 0.0f && dy == 0.0f) {
        dx = 1.0f;
    }

    const float each = 1.0f / sqrtf(dx * dx + dy * dy);
    const float alpha = fminf(16.0f * size * (1.0f + s->shorter * each), most);

    /* It goes on by its size at each end, and is twice its size wide. */
    dx *= each * size;
    dy *= each * size;

    to_world(
        s,
        (const float[2]){x0 - dx - dy, x0 - dx + dy},
        (const float[2]){y0 - dy + dx, y0 - dy - dx},
        from[3],
        &flake->corner[0]
    );
    to_world(
        s,
        (const float[2]){x1 + dx - dy, x1 + dx + dy},
        (const float[2]){y1 + dy + dx, y1 + dy - dx},
        to[3],
        &flake->corner[2]
    );

    /* The top colour byte holds the clamped opacity. */
    flake->alpha = (uint8_t)fminf(alpha, 255.0f);
}

/* Gives the window one material and one rectangular crop for the whole field. */
static void send_field(const picture* s) {
    openrac_world_quad quad = {.settings = s->settings};

    quad.quad.image = s->image;

    /* Four strip corners, with the column in bit zero and row in bit one.
     * The picture is eight texels a side and repeats from its sixth to its fourteenth. */
    for (int i = 0; i < 4; ++i) {
        quad.quad.rgba[i] = s->colour;
        quad.quad.st[i][0] = (i & 1) != 0 ? 13.5f / 8.0f : 5.5f / 8.0f;
        quad.quad.st[i][1] = (i & 2) != 0 ? 13.5f / 8.0f : 5.5f / 8.0f;
    }

    /* Capture copies both endpoints before the previous field becomes scratch again. */
    if (s_next.count && openrac_world_quad_prepare(&quad, s->found)) {
        openrac_game_weather(&quad.quad, s_next.flakes, s_next.count);
    }

    const field previous = s_fields[s->view];

    s_fields[s->view] = s_next;
    s_next = previous;
    s_next.count = 0;
}

/* Draws the flakes of the cell with its low corner at `low`; `cell` is its place on the grid. */
static void draw_cell(picture* s, const int cell[3], vec3 low) {
    const float half = 0.5f * s->side;
    float c[4], own[FLAKES + 4];

    to_clip(&s->then, less(add(low, (vec3){half, half, half}), s->wind), c);

    /* A cell fades over the last hundred near distances before the end. */
    const float most = s->alpha * fminf(0.01f * (s->end - c[3]), 1.0f);

    if (!(most > 0.0f)) {
        return;
    }

    uint32_t h = 2166136261u;

    for (int i = 0; i < 3; ++i) {
        h = mix(h, (uint32_t)cell[i]);
    }

    /* Its own first four numbers, each from 1 to 2. */
    for (int i = 0; i < 4; ++i) {
        const uint32_t bits = 0x3F800000u | mix(h, (uint32_t)i + 1u) >> 9;

        memcpy(&own[i], &bits, 4);
    }

    fill_series(own, s->count + 2);
    reserve_cell((unsigned)s->count);

    for (int k = 0; k < s->count; ++k) {
        const vec3 place =
            {low.x + s->side * (own[k] - 1.0f),
             low.y + s->side * (own[k + 1] - 1.0f),
             low.z + s->side * (own[k + 2] - 1.0f)};
        const float* plane = s->plane;
        float from[4], to[4];

        if (!(place.x * plane[0] + place.y * plane[1] + place.z * plane[2] + plane[3] > 0.0f)) {
            continue;
        }

        to_clip(&s->then, less(add(place, s->sway_then[k]), s->wind), from);

        /* A streak needs both ends in view. */
        if (!in_view(s, from)) {
            continue;
        }

        to_clip(&s->now, add(place, s->sway_now[k]), to);

        /* The second end is in this picture's camera. */
        if (in_view(s, to)) {
            draw_flake(s, from, to, most, append_flake(s, cell, k));
        }
    }
}

/* Follows the drift: it starts over after a period, and the grid's places go on. */
static void follow_drift(gaddr snow, float period) {
    for (unsigned i = 0; i < 3; ++i) {
        const float drift = word(snow + SNOW_DRIFT + 4u * i), moved = drift - s_drift[i];

        s_turns[i] += (moved > 0.5f * period) - (moved < -0.5f * period);
        s_drift[i] = drift;
    }
}

/* Reads the views of the last picture and of this one; 0 when this one's camera is no camera. */
static int read_views(picture* s, gaddr snow) {
    const int view = RAC4_WORD(int32_t, CURRENT_VIEW);

    s->view = view >= 0 && view < VIEWS ? view : 0;
    s->now = (view_then){
        .valid = 1,
        .tick = GREF(int32_t, snow + SNOW_TICK),
        .phase = word(snow + SNOW_PHASE),
        .eye = vector(snow + SNOW_EYE),
    };
    memcpy(s->now.clip, G(snow + SNOW_CLIP), sizeof s->now.clip);
    s->then = s_last[s->view];
    s_last[s->view] = s->now;

    /* The first picture of a view, or the first in a while: the flakes stand. */
    if (!s->then.valid || s->now.tick < s->then.tick || s->now.tick - s->then.tick > LAST_TICKS) {
        s->then = s->now;
    }

    /* The noise has gone on to its next number since. */
    if (s->then.phase > s->now.phase) {
        s->then.phase -= 1.0f;
    }

    /* The clip space's axes are square to each other: back to the world is along them. */
    for (int i = 0; i < 3; ++i) {
        const float* column = s->now.clip + (i == 2 ? 3 : i);
        const vec3 axis = {column[0], column[4], column[8]};
        const float square = axis.x * axis.x + axis.y * axis.y + axis.z * axis.z;

        if (!(square > 0.0f) || !isfinite(square)) {
            return 0;
        }

        s->back[i][0] = axis.x / square;
        s->back[i][1] = axis.y / square;
        s->back[i][2] = axis.z / square;
    }

    s->eye[0] = s->now.eye.x;
    s->eye[1] = s->now.eye.y;
    s->eye[2] = s->now.eye.z;

    return isfinite(s->now.eye.x) && isfinite(s->now.eye.y) && isfinite(s->now.eye.z);
}

/* Reads the weather, and the settings the game's packet gives its program (0x005E1970): the flakes'
 * picture, repeated, mixed by alpha, tested against the depth and never written there. */
static void read_weather(picture* s, gaddr snow) {
    const float wind = (float)(s->now.tick - s->then.tick) / 60.0f;
    const vec3 second = vector(snow + SNOW_WIND);

    s->wind = (vec3){second.x * wind, second.y * wind, second.z * wind};
    s->side = word(snow + SNOW_CELL);
    s->count = (int)fminf(fmaxf(word(snow + SNOW_COUNT), 0.0f), (float)FLAKES);
    s->size = word(snow + SNOW_SIZE);
    s->shorter = word(snow + SNOW_SHORT);
    s->sway = word(snow + SNOW_SWAY);
    s->alpha = word(snow + SNOW_COLOUR + 12u);
    memcpy(s->plane, G(snow + SNOW_PLANE), sizeof s->plane);

    /* Four seed floats start the series. The last flake needs five more samples after its first. */
    float numbers[FLAKES + 5];

    memcpy(numbers, G(snow + SNOW_NOISE), 16);
    fill_series(numbers, s->count + 5);
    sway_flakes(s, numbers, s->then.phase, s->sway_then);
    sway_flakes(s, numbers, s->now.phase, s->sway_now);

    for (unsigned i = 0; i < 3; ++i) {
        const float part = fminf(fmaxf(word(snow + SNOW_COLOUR + 4u * i), 0.0f), 255.0f);

        s->colour |= (uint32_t)part << (8 * i);
    }

    s->settings = (openrac_strip_settings){
        .texture = (uint64_t)(GREF(uint32_t, PICTURE) >> 8) | 0x4CC004000ull,
        .filter = 0x6D,
        .blend = 0x44,
        .tests = 0x73001,
        .depth = openrac_strip_state_now().depth,
    };
    s->found = rac4_strip_image(s->settings.texture, &s->image);
}

/* Draws the cells in view, `reach` world lengths about the camera. */
static void draw_cells(picture* s, float reach, int turn) {
    const float eye[3] = {s->now.eye.x, s->now.eye.y, s->now.eye.z}, half = 0.5f * s->side;
    int first[3], last[3], at[3];
    float around[3];

    for (int i = 0; i < 3; ++i) {
        const float* column = s->now.clip + (i == 2 ? 3 : i);

        first[i] = (int)floorf((eye[i] - reach - s_drift[i]) / s->side);
        last[i] = (int)floorf((eye[i] + reach - s_drift[i]) / s->side);
        /* The noise takes a flake out of its cell by half its reach. */
        around[i] =
            (half + 0.5f * s->sway) * (fabsf(column[0]) + fabsf(column[4]) + fabsf(column[8]));
    }

    for (at[0] = first[0]; at[0] <= last[0]; ++at[0]) {
        for (at[1] = first[1]; at[1] <= last[1]; ++at[1]) {
            for (at[2] = first[2]; at[2] <= last[2]; ++at[2]) {
                const vec3 low =
                    {s_drift[0] + s->side * (float)at[0],
                     s_drift[1] + s->side * (float)at[1],
                     s_drift[2] + s->side * (float)at[2]};
                float c[4];

                to_clip(&s->now, add(low, (vec3){half, half, half}), c);

                const float deepest = c[3] + around[2];

                /* Behind the camera, or past a side of the view. */
                if (deepest <= 0.0f || fabsf(c[0]) > deepest * s->open[0] + around[0]
                    || fabsf(c[1]) > deepest * s->open[1] + around[1]) {
                    continue;
                }

                draw_cell(
                    s,
                    (
                        const int[3]
                    ){at[0] + s_turns[0] * turn,
                      at[1] + s_turns[1] * turn,
                      at[2] + s_turns[2] * turn},
                    low
                );
            }
        }
    }
}

/* 0x005E1E20 of level 0, the same in every level. */
void func_L00_005E1E20(void) {
    static const unsigned char* fix;
    picture s;

    func_L00_005E1E20__game();

    if (!fix) {
        fix = openrac_game_fix("fix_wide_moby_effects");
    }

    const gaddr snow = SNOW, context = OPENRAC_DATA(VIEW_CONTEXT);
    const float period = word(snow + SNOW_PERIOD);

    memset(&s, 0, sizeof s);
    follow_drift(snow, period);

    if (!read_views(&s, snow)) {
        return;
    }

    read_weather(&s, snow);

    const float opened = *fix ? rac4_view_opened() : 1.0f;
    const float near_distance = word(context + VIEW_NEAR);
    const float far_distance = word(snow + SNOW_TANGENTS + 12u);

    s.scale[0] = word(context + VIEW_SCALE);
    s.scale[1] = word(context + VIEW_SCALE + 4u);
    s.open[0] = *fix ? rac4_view_wider() * opened : 1.0f;
    s.open[1] = opened;
    s.end = (far_distance + 0.6f * s.side) / near_distance;

    /* A wide view's corners are further away than its middle. */
    const float across = word(snow + SNOW_TANGENTS) * s.open[0];
    const float up = word(snow + SNOW_TANGENTS + 4u) * s.open[1];
    const float reach = (far_distance + s.side) * sqrtf(1.0f + across * across + up * up);

    if (s.count > 0 && s.side > 0.0f && near_distance > 0.0f && s.scale[0] != 0.0f
        && s.scale[1] != 0.0f && reach < (float)CELLS * s.side) {
        draw_cells(&s, reach, (int)(period / s.side + 0.5f));
        send_field(&s);
    }
}
