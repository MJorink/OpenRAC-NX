/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The bots' graph on a small map of the test's own: a floor cut by a wall and a lava pit, and a
 * plateau that only a jump pad leads to. A way goes around what is in it, the pad opens the
 * plateau, and a kept graph is there at once in the next match. Next to it stand a tower with walls
 * for magneboots, which a way walks up, one of rock, and a low ledge for magneboots. */
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mp_bot.h"
#include "mp_bot_nav.h"
#include "mp_log.h"
#include "mp_ping.h"
#include "mp_ray.h"
#include "openrac/game_host.h"
#include "openrac/kept_data.h"

/* The game's memory, where the graph reads how low a hero may fall. */
#define MEMORY 0x02000000u
#define MAP 40
#define MATERIAL_ROCK 1
#define MATERIAL_MAGNET 2
#define MATERIAL_LAVA 11
#define FLOOR 100.0f
#define PLATEAU 130.0f
#define TOWER (FLOOR + 10)
#define LEDGE (FLOOR + 2.5f)

/* The sealed room mirrors the plateau below ground, with the fall limit halfway down. */
static const float kRoomFloor = FLOOR - (PLATEAU - FLOOR);
static const float kDeathHeight = FLOOR - (PLATEAU - FLOOR) / 2;

/* The only level datum the graph reads has a slot in the test's guest memory. */
enum {
    kDeathSlot = 0x100
};

/* The step of a ray on its way through the map. */
#define RAY_STEP 0.05f
/* More ticks than the small map needs. */
#define TICKS 2000
/* The way ends this near to its goal. */
#define GOAL_REACH 3.0f

uint8_t* openrac_guest_base;

/* A part of the map, seen from above. The later ones lie over the earlier ones. */
static const struct {
    float x0, y0, x1, y1, height;
    int material;
} parts[] = {
    {500, 500, 560, 560, FLOOR, MATERIAL_ROCK},      /* the floor */
    {529, 500, 531, 550, FLOOR + 10, MATERIAL_ROCK}, /* the wall, open at its far end */
    {540, 500, 550, 550, FLOOR - 1, MATERIAL_LAVA},  /* the pit */
    {600, 500, 620, 520, PLATEAU, MATERIAL_ROCK},    /* the plateau */
    {640, 500, 700, 520, FLOOR, MATERIAL_ROCK},      /* the towers' floor */
    {650, 505, 656, 515, TOWER, MATERIAL_MAGNET},    /* the tower for magneboots */
    {665, 505, 671, 515, TOWER, MATERIAL_ROCK},      /* the tower of rock */
    {680, 505, 686, 515, LEDGE, MATERIAL_MAGNET},    /* the ledge for magneboots */
};

static const float left_of_wall[3] = {510, 505, FLOOR};
static const float past_the_pit[3] = {555, 505, FLOOR};
static const float on_plateau[3] = {610, 510, PLATEAU};
static const float pad_place[3] = {505, 555, FLOOR};

static int last_material;
static float last_normal[3];
static uint64_t map_mark = 1;
static uint8_t* kept;
static size_t kept_size;

/* Returns the height of the map at a place, 0 for none, and notes its material. */
static float height_at(float x, float y) {
    float height = 0;

    /* The last part that lies there is on top. */
    for (size_t i = 0; i < sizeof parts / sizeof parts[0]; i++) {
        /* It covers this place. */
        if (x >= parts[i].x0 && x <= parts[i].x1 && y >= parts[i].y0 && y <= parts[i].y1) {
            height = parts[i].height;
            last_material = parts[i].material;
        }
    }

    return height;
}

int mp_ray_begin(rac3_coll_line_fn line) {
    (void)line;

    return 1;
}

/* Finds the first solid surface between two points on the test map. */
int mp_ray_cast(const float from[3], const float to[3], int skip, float hit[3]) {
    const float x = to[0] - from[0], y = to[1] - from[1], z = to[2] - from[2];
    const int steps = 1 + (int)(sqrtf(x * x + y * y + z * z) / RAY_STEP);

    (void)skip;

    /* Small steps, so that no wall is jumped over. */
    for (int i = 0; i <= steps; i++) {
        const float part = (float)i / (float)steps;
        float height = height_at(from[0] + part * x, from[1] + part * y);

        /* The same footprint has a second floor reachable only from inside the room. */
        if (from[2] < kDeathHeight && height != 0) {
            height = kRoomFloor;
        }

        /* Under the ground: this is where the ray met it. */
        if (from[2] + part * z <= height) {
            hit[0] = from[0] + part * x;
            hit[1] = from[1] + part * y;
            hit[2] = z != 0 ? height : from[2];

            /* A level ray meets a wall, whose face looks back along the longer axis. */
            last_normal[0] = z == 0 && fabsf(x) >= fabsf(y) ? -copysignf(1, x) : 0;
            last_normal[1] = z == 0 && fabsf(x) < fabsf(y) ? -copysignf(1, y) : 0;
            last_normal[2] = z != 0;

            return 1;
        }
    }

    return 0;
}

int mp_ray_material(void) {
    return last_material;
}

void mp_ray_normal(float out[3]) {
    memcpy(out, last_normal, sizeof last_normal);
}

uint64_t mp_ray_map_mark(void) {
    return map_mark;
}

void mp_ray_end(void) {}

rac3_coll_line_fn mp_ping_line(int map) {
    (void)map;

    return NULL;
}

/* Maps the graph's fall limit to its slot in guest memory. */
gaddr openrac_relocate_level_data(int level, gaddr address) {
    (void)level;
    (void)address;

    return kDeathSlot;
}

int openrac_game_loaded_overlay(void) {
    return MAP;
}

/* A follower reads the first bot's graph, when there is one. */
static int copy_number;
static int reads;

int mp_bot_number(void) {
    return copy_number;
}

void rac3_mp_log(const char* format, ...) {
    assert(strchr(format, '\n') != NULL);
}

size_t openrac_kept_data_read(const char* name, void* out, size_t most) {
    (void)name;
    reads++;
    assert(kept_size <= most);

    /* Nothing is kept before the first write. */
    if (kept_size != 0) {
        memcpy(out, kept, kept_size);
    }

    return kept_size;
}

int openrac_kept_data_write(const char* name, const void* data, size_t size) {
    (void)name;
    kept = realloc(kept, size);
    assert(kept != NULL);
    memcpy(kept, data, size);
    kept_size = size;

    return 1;
}

/* Returns the distance between two places. */
static float distance(const float a[3], const float b[3]) {
    return hypotf(hypotf(a[0] - b[0], a[1] - b[1]), a[2] - b[2]);
}

/* Grows the graph from the left part of the floor until the whole map is known. */
static void grow(void) {
    int ticks = 0;

    /* Until every place was tried from. */
    do {
        mp_nav_grow(left_of_wall);
        ticks++;
    } while (!mp_nav_grown() && ticks < TICKS);

    assert(mp_nav_grown());
}

/* Checks that a way never enters the lava or the wall and that each step is a short one. */
static void check_way(const struct mp_nav_point* way, int length) {
    const float* before = left_of_wall;

    /* Each point of the way. */
    for (int i = 0; i < length; i++) {
        const float height = height_at(way[i].at[0], way[i].at[1]);

        assert(last_material == MATERIAL_ROCK);
        assert(fabsf(height - way[i].at[2]) < 0.5f);
        assert(way[i].step != MP_NAV_WALK || distance(before, way[i].at) < 2 * GOAL_REACH);
        before = way[i].at;
    }
}

/* The way to the other side leads around the wall and the pit. */
static void test_around(void) {
    struct mp_nav_point way[MP_NAV_POINTS];

    grow();

    const int length = mp_nav_way(left_of_wall, past_the_pit, way, NULL, 0);

    assert(length > 0);
    check_way(way, length);

    /* A way as long as the list may be cut, and this one goes 50 units up and down again. */
    assert(length == MP_NAV_POINTS || distance(way[length - 1].at, past_the_pit) < GOAL_REACH);

    float most = 0;

    /* How far up the way goes. */
    for (int i = 0; i < length; i++) {
        most = fmaxf(most, way[i].at[1]);
    }

    assert(most > 550);
}

/* A slider follows the long bend too. Two groups of raiders on open ground
 * take opposite sides and still end at the same flag. */
static void test_routes(void) {
    struct mp_nav_point way[MP_NAV_POINTS];
    const float flag[3] = {514, 555, FLOOR};
    struct mp_nav_route route = {.raid = 1, .home = {514, 505, FLOOR}};
    const int length = mp_nav_way(left_of_wall, past_the_pit, way, NULL, 1);

    assert(length > 0);
    check_way(way, length);
    assert(way[length / 2].at[1] > 535);

    /* Opposite flanks must be separated by at least twelve units at midfield. */
    for (int flank = -1; flank <= 1; flank++) {
        route.flank = flank;
        const int points = mp_nav_way(route.home, flag, way, &route, 0);

        assert(points > 0 && distance(way[points - 1].at, flag) < GOAL_REACH);
        const float across = route.home[0] - way[points / 2].at[0];

        assert(flank ? flank * across > 6 : fabsf(across) < 2);
    }
}

/* Without the pad no way ends on the plateau, and with it the way has the leap. */
static void test_pad(void) {
    struct mp_nav_point way[MP_NAV_POINTS];
    int length = mp_nav_way(left_of_wall, on_plateau, way, NULL, 0);

    assert(length == 0 || way[length - 1].at[2] < PLATEAU - 1);

    struct mp_nav_link link;

    memset(&link, 0, sizeof link);
    memcpy(link.from, pad_place, sizeof link.from);
    memcpy(link.to, on_plateau, sizeof link.to);
    link.step = MP_NAV_LEAP;
    mp_nav_links(&link, 1);
    grow();
    length = mp_nav_way(left_of_wall, on_plateau, way, NULL, 0);
    assert(length > 0 && distance(way[length - 1].at, on_plateau) < GOAL_REACH);
    check_way(way, length);

    int leaps = 0;

    /* The pad is used once. */
    for (int i = 0; i < length; i++) {
        /* A leap starts at the pad. */
        if (way[i].step == MP_NAV_LEAP) {
            assert(distance(way[i].pad, pad_place) < GOAL_REACH);
            leaps++;
        }
    }

    assert(leaps == 1);
    /* A slider cannot use the same pad to reach the plateau. */
    length = mp_nav_way(left_of_wall, on_plateau, way, NULL, 1);
    assert(length == 0 || way[length - 1].at[2] < PLATEAU - 1);
    mp_nav_links(NULL, 0);
}

/* Checks that the walk crosses floors once, using the pad in the requested direction. */
static void check_base_trip(
    const float start[3], const float end[3], const float pad[3], const struct mp_nav_route* route
) {
    struct mp_nav_point way[MP_NAV_POINTS];
    const int length = mp_nav_way(start, end, way, route, 0);
    int trips = 0;

    assert(length > 0 && distance(way[length - 1].at, end) < GOAL_REACH);

    /* The floor directly above the goal cannot substitute for the room. */
    for (int i = 0; i < length; i++) {
        /* A second trip would take the bot back outside. */
        if (way[i].step == MP_NAV_TELEPORT) {
            assert(distance(way[i].pad, pad) < GOAL_REACH);
            trips++;
        }
    }

    assert(trips == 1);
}

/* Checks that a base pad opens a room below the death height without making pits safe. */
static void test_base_room(void) {
    /* The entrance is offset from the goal, which lies directly below the starting point. */
    const float entrance[3] = {520, 510, FLOOR};
    const float exit_pad[3] = {524, 505, kRoomFloor};
    const float core[3] = {left_of_wall[0], left_of_wall[1], kRoomFloor};
    const float eyes[3] = {core[0], core[1], core[2] + 1};
    /* The far corner lies outside the room and the pit lies within its search radius. */
    const float corner[3] = {555, 555, eyes[2]};
    const float lava[3] = {545, 505, eyes[2]};

    struct mp_nav_link links[2] = {{.step = MP_NAV_TELEPORT}, {.step = MP_NAV_TELEPORT}};
    const struct mp_nav_route raid = {.core = 1};
    struct mp_nav_point way[MP_NAV_POINTS];

    /* Begin with a kept surface graph from a match before the gate opened. */
    mp_nav_reset();
    mp_nav_grow(left_of_wall);
    assert(mp_nav_grown());

    memcpy(links[0].from, entrance, sizeof entrance);
    memcpy(links[0].to, exit_pad, sizeof exit_pad);
    memcpy(links[1].from, exit_pad, sizeof exit_pad);
    memcpy(links[1].to, entrance, sizeof entrance);
    GREF(float, kDeathSlot) = kDeathHeight;
    mp_nav_links(links, 2);
    grow();
    assert(!mp_nav_step(eyes, eyes, GOAL_REACH));

    /* The base now admits attackers and protects them around the landing. */
    links[0].base_radius = PLATEAU - FLOOR;
    mp_nav_links(links, 2);
    assert(!mp_nav_grown());

    /* On the very tick the gate opens, only the landing is known below the roof. */
    const int length = mp_nav_way(left_of_wall, core, way, &raid, 0);

    assert(length > 0 && way[length - 1].step == MP_NAV_TELEPORT);
    assert(!mp_nav_grown());
    grow();
    check_base_trip(left_of_wall, core, entrance, &raid);
    assert(mp_nav_way(left_of_wall, core, way, NULL, 0) == 0);

    /* Removing a pad and putting it back first in the list changes the link numbers. */
    const struct mp_nav_link reordered[] = {links[1], links[0]};

    mp_nav_links(links, 1);
    check_base_trip(left_of_wall, core, entrance, &raid);
    mp_nav_links(reordered, 2);
    check_base_trip(core, left_of_wall, exit_pad, NULL);
    assert(mp_nav_step(eyes, eyes, GOAL_REACH));
    assert(!mp_nav_step(corner, corner, GOAL_REACH));
    assert(!mp_nav_step(lava, lava, GOAL_REACH));

    /* A pad removed between ticks must not lead to a room still in the graph. */
    mp_nav_links(NULL, 0);
    assert(mp_nav_way(left_of_wall, core, way, &raid, 0) == 0);
    assert(!mp_nav_step(eyes, eyes, GOAL_REACH));

    /* Try every saved node as a roaming destination in a match without the pads. */
    mp_nav_reset();
    mp_nav_grow(left_of_wall);

    /* The saved byte count bounds the number of nodes without depending on their layout. */
    for (unsigned i = 0; i < kept_size; i++) {
        float place[3];

        assert(mp_nav_random(i, place) && place[2] > kDeathHeight);
    }

    GREF(float, kDeathSlot) = 0;
}

/* A kept graph is whole after one tick, but not on another map and not when it is damaged. */
static void test_kept(void) {
    assert(kept_size != 0);
    mp_nav_reset();
    mp_nav_grow(left_of_wall);
    assert(mp_nav_grown());

    map_mark = 2;
    mp_nav_reset();
    mp_nav_grow(left_of_wall);
    assert(!mp_nav_grown());

    map_mark = 1;
    kept_size--;
    mp_nav_reset();
    mp_nav_grow(left_of_wall);
    assert(!mp_nav_grown());
}

/* Two tastes do not always choose the same way over an open floor. */
static void test_taste(void) {
    static const float near_corner[3] = {502, 502, FLOOR}, far_corner[3] = {527, 558, FLOOR};

    struct mp_nav_point first[MP_NAV_POINTS], other[MP_NAV_POINTS];
    int differ = 0;

    grow();
    mp_nav_taste(1);

    const int length = mp_nav_way(near_corner, far_corner, first, NULL, 0);

    /* A few seeds, as two of them can like the same way. */
    for (uint32_t seed = 2; seed < 10; seed++) {
        mp_nav_taste(seed);
        differ |= mp_nav_way(near_corner, far_corner, other, NULL, 0) != length
                  || memcmp(first[length / 2].at, other[length / 2].at, sizeof first[0].at) != 0;
    }

    assert(differ);
}

/* Returns how near a way from corner to corner comes to `place`. */
static float nearest_to(const float place[3]) {
    static const float low[3] = {505, 505, FLOOR}, high[3] = {505, 555, FLOOR};

    struct mp_nav_point way[MP_NAV_POINTS];
    const int length = mp_nav_way(low, high, way, NULL, 0);
    float least = INFINITY;

    assert(length > 0);

    /* The nearest point of the way counts. */
    for (int i = 0; i < length; i++) {
        least = fminf(least, hypotf(way[i].at[0] - place[0], way[i].at[1] - place[1]));
    }

    return least;
}

/* A way goes around a turret, and straight on again when the turret is gone. */
static void test_watch(void) {
    const struct mp_nav_watcher turret = {{505, 530, FLOOR}, 9};

    grow();
    mp_nav_taste(1);

    const float before = nearest_to(turret.at);

    mp_nav_watch(&turret, 1);
    assert(nearest_to(turret.at) > before + 4);

    mp_nav_watch(NULL, 0);
    assert(nearest_to(turret.at) == before);
}

/* Returns where the way from the towers' floor to `to` ends, and counts its climbs and jumps. */
static float way_up(const float to[3], int* climbs, int* jumps) {
    static const float foot[3] = {645, 510, FLOOR};

    struct mp_nav_point way[MP_NAV_POINTS];

    /* The towers have no way to the rest of the map. */
    mp_nav_grow(foot);
    grow();

    const int length = mp_nav_way(foot, to, way, NULL, 0);

    assert(length > 0 && length < MP_NAV_POINTS);
    *climbs = 0;
    *jumps = 0;

    /* Each step of the way. */
    for (int i = 0; i < length; i++) {
        *climbs += way[i].step == MP_NAV_CLIMB;
        *jumps += way[i].step == MP_NAV_JUMP;
    }

    return way[length - 1].at[2];
}

/* A wall for magneboots is walked up, never jumped up. Rock as high is no way. */
static void test_climb(void) {
    static const float on_magnet[3] = {653, 510, TOWER}, on_rock[3] = {668, 510, TOWER};
    static const float on_ledge[3] = {683, 510, LEDGE};

    int climbs, jumps;

    assert(way_up(on_magnet, &climbs, &jumps) == TOWER);
    assert(climbs == 1 && jumps == 0);
    assert(way_up(on_rock, &climbs, &jumps) == FLOOR);
    assert(climbs == 0 && jumps == 0);
    assert(way_up(on_ledge, &climbs, &jumps) == LEDGE);
    assert(climbs == 1 && jumps == 0);
}

/* Checks that losing bot zero leaves a usable graph without endless retries or competing writes. */
static void test_missing_writer(void) {
    mp_nav_reset();
    copy_number = 1;
    kept_size = 0;
    reads = 0;

    /* Ten seconds allow the leading copy to finish. */
    for (int i = 0; i < 600; i++) {
        mp_nav_grow(left_of_wall);
    }

    const int attempts = reads;

    /* Another ten seconds give this bot time to finish on its own. */
    for (int i = 0; i < 600; i++) {
        mp_nav_grow(left_of_wall);
    }

    assert(attempts > 1 && attempts == reads);
    assert(mp_nav_grown() && kept_size == 0);
}

/* Runs the navigation checks on the test map. */
int main(void) {
    openrac_guest_base = calloc(1, MEMORY);
    assert(openrac_guest_base != NULL);

    test_around();
    test_routes();
    test_pad();
    test_base_room();
    test_kept();
    test_taste();
    test_watch();
    test_climb();
    test_missing_writer();

    mp_nav_reset();
    free(kept);
    free(openrac_guest_base);
    puts("rac3 bots' graph passed");

    return 0;
}
