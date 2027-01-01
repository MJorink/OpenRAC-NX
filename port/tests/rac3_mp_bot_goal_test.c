/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A bot at the wheels of two Siege nodes, on guest memory with a small stand-in for the wheels. It
 * takes a node whose wheel turns, however slowly, and lets go of one that does not. Then one whose
 * way leads through a teleporter: it goes through once, whatever the tick it comes at. And one on
 * top of a wall that no way goes up: it does not run into the wall, and takes the other node. */
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mp_bot_mind.h"
#include "mp_log.h"
#include "mp_map_tables.h"
#include "mp_wide.h"
#include "openrac/game_host.h"

#define MEMORY 0x10000u
#define MAP 40
#define SLOT 1
#define NODES 2

/* Where the game's things are: the mode, its teams, and the mobys with their variables. */
#define MODE 0x1000u
#define TEAMS 0x2000u
#define HERO 0x3000u
#define MOBYS 0x4000u
#define VARIABLES 0x8000u
#define MODE_TEAMS 0x20Cu
#define TEAMS_BASE 0x40u
#define TEAMS_OWNERS 0xA8u
#define MOBY_POSITION 0x10u
#define MOBY_VARIABLES 0x68u
#define MOBY_CLASS 0xAAu
#define NODE_CLASS 0x1A47
#define CRANK_CLASS 0x1A27
#define NODE_INDEX 0x2Cu
#define NODE_CRANK 0x3Cu
#define CRANK_HOLDER 0x50u

/* How near a hero has to be for the wheel, the ticks a free wheel waits for the next hero, the ticks
 * a full one keeps its hero, and the ticks after which the wrench's button lets go (seen in game
 * code: crank_update). */
#define REACH 3.0f
#define WAIT_TICKS 76
#define FULL_TICKS 50
#define FREE_TICKS 51
#define WALK (7.0f / MIND_SECOND)
#define SECONDS(n) ((n) * MIND_SECOND)

/* The 60 Hz trip countdown, ordinary press interval and simulated contact distance
 * (vehicle_pad_net_event, hero_update_state_mp, mp/pal60_c.tsv). */
#define HERO_TELEPORTS 0x13D4u
#define HERO_TRIP_LEFT 0x13D8u
#define TRIP_TICKS MIND_SECOND
#define PRESS_TICKS 30
#define PAD_REACH 1.0f

uint8_t* openrac_guest_base;
struct mind mind;

static struct {
    float speed;  /* What a tick turns the wheel by, 0 for a stuck one. */
    int captures; /* A full wheel gives the node to the team. */
    int free, held, full;
    int grabs, holds; /* How often and how long the bot had it. */
} wheels[NODES];

/* The two teleporters, and the place the bot goes to from the second one. */
static const float ends[2][3] = {{100, 100, 70}, {110, 100, 35}};
static const float beyond[3] = {140, 100, 35};

static struct {
    int on;    /* The way of this match leads through it. */
    int base;  /* The entrance leads to a protected room. */
    int raid;  /* This search may enter the room. */
    int stuck; /* An approach step was marked as blocked. */
    int grows; /* The graph has not yet placed the pads. */
    int left;  /* The ticks until the hero is at the other end. */
    int trips; /* How often it went through. */
    int now, before;
} trip;

/* The wall under the first node, where it is in the way. */
#define WALL_X 6.0f
#define WALL_HEIGHT 20.0f

static struct {
    int on;
    int pushes; /* The ticks the bot ran into it. */
} wall;

/* The mobys: the nodes first, then their wheels. */
static gaddr moby_of(int index) {
    return MOBYS + (gaddr)index * MP_MOBY_BYTES;
}

static gaddr variables_of(int index) {
    return VARIABLES + (gaddr)index * 0x100u;
}

static gaddr wheel_of(int node) {
    return variables_of(NODES + node);
}

static int32_t* owner_of(int node) {
    return &GREF(int32_t, TEAMS + TEAMS_OWNERS + 4u * (unsigned)node);
}

/* A single vehicle on a flat map, visible unless behind a wall. */
#define CAR 0x9000u
#define CAR_COUNT 0x9400u
#define DRIVER 0xA000u
static int hidden;
static int corner;
static int crossing; /* Straight grid cells on the way to the flag. */
static char last_line[256];
static int events;

void rac3_mp_log(const char* format, ...) {
    va_list args;

    va_start(args, format);
    vsnprintf(last_line, sizeof last_line, format, args);
    va_end(args);
    events++;
}

const struct mp_map_tables* mp_map_tables_of(int map) {
    static const struct mp_map_tables row = {.map = MAP, .vehicles = CAR, .vcount = CAR_COUNT};

    assert(map == MAP);
    return &row;
}

/* Simulates cover between the bot and a vehicle or generator. */
int mp_nav_clear_past(const float from[3], const float to[3], uint32_t skip) {
    (void)from;
    (void)to;

    /* A shot must ignore the target's own collision, as a seat check ignores the vehicle. */
    if (mind.task == TASK_CORE) {
        assert(skip == mind.object);
    } else {
        assert(skip == moby_of(0));
    }

    return !hidden;
}

void mind_judge(int slot, float ahead, float out[3]) {
    (void)ahead;
    memcpy(out, mind.foes[slot].place, 3 * sizeof(float));
}

/* ---- The rest of the game and of the bot ---- */

int openrac_game_loaded_overlay(void) {
    return MAP;
}

gaddr openrac_relocate_level_data(int from, gaddr address) {
    (void)from;
    return address;
}

gaddr mp_map_moby(int map, unsigned index, int cls) {
    assert(map == MAP);

    /* Space for two flags, two nodes and two wheels. */
    if (index >= 3 * NODES) {
        return 0;
    }

    const int kind = GREF(uint16_t, moby_of((int)index) + MOBY_CLASS);

    /* The last two slots can hold flags or a base. */
    if ((index >= 2 * NODES && !kind) || (cls && kind != cls)) {
        return 0;
    }

    return moby_of((int)index);
}

gaddr rac3_mp_wide_mode(void) {
    return MODE;
}

int mp_bot_number(void) {
    return 0;
}

float mind_chance(void) {
    return 0.5f;
}

unsigned mind_ticks(float least, float most) {
    return (unsigned)((least + most) / 2 * MIND_SECOND);
}

float mind_distance(const float a[3], const float b[3]) {
    return hypotf(hypotf(a[0] - b[0], a[1] - b[1]), a[2] - b[2]);
}

void mind_read_place(gaddr from, float out[3]) {
    memcpy(out, G(from), 3 * sizeof *out);
}

float mind_wrap(float angle) {
    return remainderf(angle, 2.0f * (float)M_PI);
}

float mind_whim(gaddr object) {
    (void)object;
    return 1;
}

void mind_lay_mine(void) {}

void mind_shoot_at(const float place[3]) {
    (void)place;
    mind.fire = 1;
}

int mind_turret_class(int kind) {
    return kind == 0x1A63 || kind == 0x1AD6;
}

int mind_turret_hostile(gaddr turret) {
    (void)turret;
    return 0;
}

void mind_turret_place(gaddr turret, float out[3]) {
    mind_read_place(turret, out);
}

float mind_turret_reach(gaddr turret) {
    (void)turret;
    return 0;
}

int mind_turret_walks(gaddr turret) {
    (void)turret;
    return 0;
}

/* An unusable teleporter makes its entrance expensive. */
static int avoided_pad;

void mp_nav_avoid(const float place[3], float radius) {
    avoided_pad |= trip.on && mind_distance(place, ends[0]) < PAD_REACH;
    trip.stuck |= trip.on && mind_distance(place, ends[0]) > PAD_REACH;
    (void)radius;
}

int mp_nav_clear(const float from[3], const float to[3]) {
    (void)from;
    (void)to;
    return !hidden;
}

/* Keeps the graph unfinished for the first search after a gate opens. */
int mp_nav_grown(void) {
    return !trip.grows;
}

/* Checks the base entrance that the bot offers to the graph. */
void mp_nav_links(const struct mp_nav_link* links, int count) {
    trip.base = 0;

    /* An ordinary pad does not let a bot stand below the map's fall limit. */
    for (int i = 0; i < count; i++) {
        /* The entry link has to reach the lower pad and cover the generator. */
        if (links[i].step == MP_NAV_TELEPORT && links[i].base_radius > 0) {
            assert(mind_distance(links[i].from, ends[0]) < PAD_REACH);
            assert(mind_distance(links[i].to, ends[1]) <= PAD_REACH);
            assert(links[i].base_radius >= ends[1][0] - ends[0][0]);
            trip.base = 1;
        }
    }
}

int mp_nav_random(unsigned number, float out[3]) {
    (void)number;
    (void)out;
    return 0;
}

void mp_nav_watch(const struct mp_nav_watcher* watchers, int count) {
    (void)watchers;
    (void)count;
}

/* Returns 1 for a place on the floor of the first teleporter. */
static int upstairs(const float place[3]) {
    return place[2] > (ends[0][2] + ends[1][2]) / 2;
}

/* The map is flat and empty, so the way is a straight line, but from the first teleporter's floor
 * it goes through that. */
int mp_nav_way(
    const float from[3],
    const float to[3],
    struct mp_nav_point* out,
    const struct mp_nav_route* route,
    int slider
) {
    int length = 0;

    memset(out, 0, 3 * sizeof *out);
    trip.raid = route && route->core;

    /* Before the pads join, the nearest reachable point is on the roof. */
    if (trip.grows) {
        memcpy(out->at, to, sizeof out->at);
        out->at[2] = from[2];
        return mind_distance(from, out->at) > PAD_REACH;
    }

    /* The way ends at the foot of the wall, where the bot stands. */
    if (wall.on && to[2] > from[2] + 1) {
        return 0;
    }

    /* Six straight walking steps with the first beside the runner.
     * The second fixture puts a jump halfway along the same stretch. */
    if (crossing) {
        /* The first step is offset by less than a unit from straight ahead. */
        for (int i = 0; i < 6; i++) {
            out[length++] = (struct mp_nav_point){.at = {1.5f * (i + 1), 0.7f, 0}};
        }

        /* A gap must rule out a charge. */
        if (crossing == 2) {
            out[3].step = MP_NAV_JUMP;
        }

        out[length] = (struct mp_nav_point){0};
    }

    /* A slider must turn before it can head east. */
    if (slider && corner) {
        out[length++].at[1] = 10;
    }

    /* Either end can be the start of a trip. */
    if (trip.on && upstairs(from) != upstairs(to)) {
        const int end = !upstairs(from);

        /* On a long approach the first step can be missed after a push. */
        if (trip.raid && !end && ends[0][0] - from[0] > WALK * MIND_SECOND) {
            memcpy(out[length].at, from, sizeof out->at);
            out[length++].at[0] += 2 * PAD_REACH;
        }

        memcpy(out[length].at, ends[!end], sizeof out->at);
        memcpy(out[length].pad, ends[end], sizeof out->pad);
        out[length++].step = MP_NAV_TELEPORT;
    }

    memcpy(out[length++].at, to, sizeof out->at);

    return length;
}

/* ---- The match ---- */

/* Lets go of the hero. */
static void release(int node) {
    GREF(int32_t, wheel_of(node) + CRANK_HOLDER) = -1;
    wheels[node].free = 0;
    wheels[node].held = 0;
    wheels[node].full = 0;
}

/* One tick of a wheel (seen in game code: crank_update). */
static void turn(int node, int pressed) {
    const gaddr wheel = wheel_of(node);
    float place[3];

    mind_read_place(moby_of(NODES + node) + MOBY_POSITION, place);

    /* A free wheel takes the hero who presses the button next to it. */
    if (GREF(int32_t, wheel + CRANK_HOLDER) != SLOT) {
        wheels[node].free++;

        if (pressed && wheels[node].free >= WAIT_TICKS && mind_distance(mind.at, place) < REACH) {
            GREF(int32_t, wheel + CRANK_HOLDER) = SLOT;
            wheels[node].grabs++;
        }

        return;
    }

    wheels[node].held++;
    wheels[node].holds++;

    if (pressed && wheels[node].held >= FREE_TICKS) {
        release(node);
        return;
    }

    /* Only a stick that is held turns it. */
    if (hypotf(mind.move[0], mind.move[1]) > 0.5f) {
        const float way = mind.team == 0 ? -wheels[node].speed : wheels[node].speed;

        GREF(float, wheel) = fmaxf(0, fminf(1, GREF(float, wheel) + way));
    }

    /* A full wheel gives the node away and lets go. */
    if (GREF(float, wheel) == (mind.team == 0 ? 0.0f : 1.0f)) {
        if (wheels[node].captures) {
            *owner_of(node) = mind.team;
        }

        if (++wheels[node].full > FULL_TICKS) {
            release(node);
        }
    }
}

/* Plays one tick. */
static void tick(void) {
    int holds = 0;

    mind.tick++;
    mind.move[0] = 0;
    mind.move[1] = 0;
    mind.wrench = 0;
    mind.look_tense = 0;
    mind_goal();

    for (int i = 0; i < NODES; i++) {
        turn(i, mind.wrench);
        holds |= GREF(int32_t, wheel_of(i) + CRANK_HOLDER) == SLOT;
    }

    /* A hero at a wheel stays there. */
    if (!holds) {
        mind.at[0] += mind.move[0] * WALK;
        mind.at[1] += mind.move[1] * WALK;

        /* It stops the hero, but the ground beside it leads past. */
        if (wall.on && mind.goal[2] > mind.at[2] + 1 && mind.at[0] > WALL_X) {
            mind.at[0] = WALL_X;
            wall.pushes++;
        }
    }
}

static void play(int ticks) {
    for (int i = 0; i < ticks; i++) {
        tick();
    }
}

/* Begins a match of `team` against the owner of both nodes. The bot stands near the first one. */
static void begin(int team) {
    memset(openrac_guest_base, 0, MEMORY);
    memset(&mind, 0, sizeof mind);
    memset(wheels, 0, sizeof wheels);
    mind_goal_reset();
    events = hidden = corner = crossing = 0;
    static const struct mind_traits traits = {0};

    mind.traits = &traits;
    mind.tick = MIND_SECOND;
    mind.hero = HERO;
    mind.slot = SLOT;
    mind.team = team;
    mind.mode = MODE_SIEGE;
    mind.nodes = 1;
    mind.health = 15;
    mind.daring = 0.5f;
    mind.foe = -1;
    GREF(gaddr, MODE + MODE_TEAMS) = TEAMS;
    /* No base stands. */
    GREF(int32_t, TEAMS + TEAMS_BASE) = -1;
    GREF(int32_t, TEAMS + TEAMS_BASE + 4) = -1;

    for (int i = 0; i < NODES; i++) {
        const float place[3] = {10.0f + 60.0f * (float)i, 0, 0};

        for (int moby = i; moby < 2 * NODES; moby += NODES) {
            memcpy(G(moby_of(moby) + MOBY_POSITION), place, sizeof place);
            GREF(gaddr, moby_of(moby) + MOBY_VARIABLES) = variables_of(moby);
            GREF(uint16_t, moby_of(moby) + MOBY_CLASS) = moby < NODES ? NODE_CLASS : CRANK_CLASS;
        }

        GREF(int32_t, variables_of(i) + NODE_INDEX) = i;
        GREF(int32_t, variables_of(i) + NODE_CRANK) = NODES + i;
        GREF(float, wheel_of(i)) = team == 0 ? 1.0f : 0.0f;
        GREF(int32_t, wheel_of(i) + CRANK_HOLDER) = -1;
        *owner_of(i) = 1 - team;
        wheels[i].speed = 1.0f / SECONDS(5);
        wheels[i].captures = 1;
    }
}

/* Both teams take both nodes, each with one grab. */
static void check_turns(int team) {
    begin(team);
    play(SECONDS(40));

    for (int i = 0; i < NODES; i++) {
        assert(*owner_of(i) == team);
        assert(wheels[i].grabs == 1);
    }
}

/* A wheel that takes a minute still turns, so the bot stays. */
static void check_slow(void) {
    begin(1);
    wheels[0].speed = 1.0f / SECONDS(60);
    play(SECONDS(75));
    assert(*owner_of(0) == 1);
    assert(wheels[0].grabs == 1);
}

/* The bot leaves a wheel that does not turn, takes the other node, and comes back later. */
static void check_stuck(int team) {
    begin(team);
    wheels[0].speed = 0;
    play(SECONDS(40));
    assert(wheels[0].grabs == 1);
    assert(wheels[0].holds < SECONDS(5));
    assert(*owner_of(1) == team);

    wheels[0].speed = 1.0f / SECONDS(5);
    play(SECONDS(60));
    assert(*owner_of(0) == team);
}

/* A wheel that stops half way is left as well. */
static void check_stops(void) {
    begin(1);
    play(SECONDS(5));
    assert(wheels[0].grabs == 1 && GREF(float, wheel_of(0)) > 0.1f);
    wheels[0].speed = 0;
    play(SECONDS(5));
    assert(GREF(int32_t, wheel_of(0) + CRANK_HOLDER) == -1);
}

/* A wheel at its end lets go by itself, but the node stays the foe's: the bot does not take it again
 * and again. */
static void check_no_capture(void) {
    begin(1);
    wheels[0].captures = 0;
    play(SECONDS(40));
    assert(wheels[0].grabs <= 5);
    assert(*owner_of(1) == 1);
}

/* A foe who turned the wheel back costs the bot nothing: it starts again. */
static void check_turned_back(void) {
    begin(1);
    play(SECONDS(5));
    assert(wheels[0].grabs == 1 && GREF(float, wheel_of(0)) > 0.1f);
    release(0);
    GREF(float, wheel_of(0)) = 0;
    wheels[0].speed = 1.0f / SECONDS(20);
    play(SECONDS(30));
    assert(*owner_of(0) == 1);
}

/* A bot that has to run lets go of the wheel, even of one that does not turn. */
static void check_flees(void) {
    const float foe[3] = {20, 0, 0};

    begin(1);
    wheels[0].speed = 0;
    play(SECONDS(4));
    assert(GREF(int32_t, wheel_of(0) + CRANK_HOLDER) == SLOT);
    mind_flee(foe);
    play(SECONDS(2));
    assert(GREF(int32_t, wheel_of(0) + CRANK_HOLDER) == -1);
}

/* One tick of the teleporters. A press is seen a tick late, wherever the hero is by then. */
static void teleport(void) {
    const int end = !upstairs(mind.at);
    const int pressed = trip.now && !trip.before;

    trip.before = trip.now;
    trip.now = mind.use;

    /* Ignore further presses until the trip finishes. */
    if (trip.left > 0) {
        GREF(int32_t, HERO + HERO_TRIP_LEFT) = --trip.left;

        /* Switch floors only on arrival. */
        if (!trip.left) {
            memcpy(mind.at, ends[!end], sizeof mind.at);
            GREF(int32_t, HERO + HERO_TELEPORTS) = 0;
            trip.trips++;
        }
    } else if (pressed && mind_distance(mind.at, ends[end]) < PAD_REACH) {
        /* The event sets the base byte before the hero moves (vehicle_pad_net_event). */
        GREF(uint8_t, HERO + kHeroInBase) = trip.base && !end;
        trip.left = TRIP_TICKS;
        GREF(int32_t, HERO + HERO_TRIP_LEFT) = trip.left;
        GREF(int32_t, HERO + HERO_TELEPORTS) = 1;
    }
}

/* A bot that stands on a teleporter at tick `start` goes through it once and walks on. */
static void check_teleporter(unsigned start) {
    begin(1);
    memset(&trip, 0, sizeof trip);
    trip.on = 1;
    mind.tick = start;
    mind.task_until = start + SECONDS(100);
    memcpy(mind.goal, beyond, sizeof mind.goal);
    memcpy(mind.at, ends[0], sizeof mind.at);

    for (int i = 0; i < SECONDS(15); i++) {
        mind.use = 0;
        tick();
        teleport();

        /* The goal ends the walk. */
        if (mind_distance(mind.at, beyond) < 4) {
            break;
        }
    }

    assert(trip.trips == 1);
    assert(mind_distance(mind.at, beyond) < 4);
    trip.on = 0;
}

/* A node on top of a wall that no way goes up is given up at once. */
static void check_wall(void) {
    const float height = WALL_HEIGHT;

    begin(1);
    wall.on = 1;
    wall.pushes = 0;
    mind.at[0] = WALL_X;

    /* The node and its wheel. */
    for (int moby = 0; moby < 2 * NODES; moby += NODES) {
        GREF(float, moby_of(moby) + MOBY_POSITION + 8) = height;
    }

    play(SECONDS(30));
    assert(wall.pushes < PRESS_TICKS);
    assert(wheels[0].grabs == 0);
    assert(*owner_of(1) == 1);
    wall.on = 0;
}

/* The planning interval of the first bot in mp_bot_goal.c. */
enum {
    kPlanTicks = 45
};

/* Runs the next planning pass with the same positions, as for a standing hero. */
static void decide(void) {
    /* The first bot plans every 45 ticks. */
    mind.tick += kPlanTicks - mind.tick % kPlanTicks;
    mind.task_until = 0;
    mind_goal();
}

/* The teleporter never answers. The bot must stop waiting and mark the entrance. */
static void test_broken_pad(void) {
    begin(0);
    trip.on = 1;
    avoided_pad = 0;
    memcpy(mind.at, ends[0], sizeof mind.at);
    memcpy(mind.goal, beyond, sizeof mind.goal);
    /* The original task could hold the bot here for much longer than the timeout. */
    mind.task_until = mind.tick + SECONDS(100);
    play(SECONDS(7));
    assert(avoided_pad);
    assert(mind.task == TASK_CRANK);
    trip.on = 0;
}

/* Two bots starting halfway between the nodes should go to different cranks. */
static void test_spread(void) {
    for (int rank = 0; rank < NODES; rank++) {
        begin(0);
        mind.team_size = NODES;
        mind.rank = rank;
        /* The nodes are at 10 and 70. */
        mind.at[0] = 40;
        decide();
        assert(mind.task == TASK_CRANK && mind.object == moby_of(rank + NODES));
    }
}

/* Base links and health (seen in game code: mp_node_send_events, base_core_think,
 * vehicle_pad_update). */
enum {
    kAirFrames = 0x2DE,
    kBaseTeam = 0x88,
    kGate = 0x40,
    kGenerator = 0xB4,
    kHealth = 0x30,
    kLightClass = 0xCBE,
    kCoreClass = 0x1C57,
    kPadClass = 0x10C3,
    kPadBase = 0x1C
};

/* Places a closed enemy base in two consecutive slots within shooting distance. */
static void place_base(int light) {
    const int core = light + 1;

    GREF(int32_t, TEAMS + TEAMS_BASE) = light;
    GREF(int32_t, TEAMS + kBaseTeam) = 1;
    GREF(gaddr, moby_of(light) + MOBY_VARIABLES) = variables_of(light);
    GREF(uint16_t, moby_of(light) + MOBY_CLASS) = kLightClass;
    GREF(int32_t, variables_of(light) + kGenerator) = core;
    GREF(gaddr, moby_of(core) + MOBY_VARIABLES) = variables_of(core);
    GREF(uint16_t, moby_of(core) + MOBY_CLASS) = kCoreClass;
    GREF(float, variables_of(core) + kHealth) = 1;
}

/* Checks that a base light directs an attack and only its unlocked generator takes fire. */
static void test_generator(void) {
    begin(0);
    mind.nodes = 0;
    place_base(0);
    decide();
    assert(mind.task == TASK_CORE && mind.object == moby_of(0));
    assert(!mind_raids_core());

    /* The structure group fell. */
    GREF(int32_t, variables_of(0) + kGate) = 1;
    decide();
    assert(mind.task == TASK_CORE && mind.object == moby_of(1));
}

/* Checks that a raider breaks off a trip to a node to shoot an exposed generator. */
static void test_open_generator(void) {
    /* The columns and their cranks fill the first two groups of slots. */
    const int light = 2 * NODES;
    const int core = light + 1;

    begin(0);
    place_base(light);
    decide();
    assert(mind.task == TASK_CRANK && !mind.fire);

    /* The gate opens before the current errand expires. */
    GREF(int32_t, variables_of(light) + kGate) = 1;
    mind.tick += kPlanTicks;
    mind_goal();
    assert(mind.task == TASK_CORE && mind.object == moby_of(core) && mind.fire);

    /* A different attacker lands the last shot before the next decision. */
    GREF(float, variables_of(core) + kHealth) = 0;
    mind.fire = 0;
    ++mind.tick;
    mind_goal();
    assert(!mind.fire && !mind.task_until);
    decide();
    assert(mind.task == TASK_CRANK && !mind.fire);
}

/* Checks that a raider walks on instead of shooting the floor above a nearby generator. */
static void test_hidden_generator(void) {
    begin(0);
    place_base(0);
    GREF(int32_t, variables_of(0) + kGate) = 1;
    /* Half the wall height along each axis puts a separate floor within shooting range. */
    const float offset = WALL_HEIGHT / 2;

    GREF(float, moby_of(1) + MOBY_POSITION) = offset;
    mind.at[2] = offset;
    hidden = 1;
    decide();
    assert(mind.task == TASK_CORE && !mind.fire);
    assert(mind.move[0] > 0);
}

/* Starts a raid directly above the core and returns its health in the test's guest memory. */
static float* start_generator_trip(void) {
    /* The two pads take the nodes' slots, the base follows both wheels. */
    const int light = 2 * NODES;
    const int core = light + 1;
    const int ends_count = sizeof ends / sizeof ends[0];

    begin(0);
    mind.nodes = 0;
    memset(&trip, 0, sizeof trip);
    trip.on = 1;
    trip.grows = 1;
    place_base(light);
    GREF(int32_t, variables_of(light) + kGate) = 1;
    memcpy(mind.at, ends[0], sizeof mind.at);

    /* Replace the two columns with the entrance and the unrestricted return pad. */
    for (int i = 0; i < ends_count; i++) {
        GREF(uint16_t, moby_of(i) + MOBY_CLASS) = kPadClass;
        memcpy(G(moby_of(i) + MOBY_POSITION), ends[i], sizeof ends[i]);
        GREF(int32_t, variables_of(i)) = 1 - i;
        /* Only the surface pad belongs to the base. */
        GREF(int32_t, variables_of(i) + kPadBase) = i == 0 ? light : -1;
    }

    /* The core lies under the surface pad, within range of the lower pad. */
    const float target[3] = {ends[0][0], ends[0][1], ends[1][2]};

    memcpy(G(moby_of(core) + MOBY_POSITION), target, sizeof target);
    decide();
    assert(trip.base && !mind.fire);
    assert(mind_raids_core());
    trip.grows = 0;

    return &GREF(float, variables_of(core) + kHealth);
}

/* Checks that leaving a raid for a short errand does not change the open gate. */
static void test_raid_detour(void) {
    start_generator_trip();

    /* Start two seconds out on the graph, then flee for half a planning interval. */
    mind.at[0] -= WALK * SECONDS(2);
    decide();
    assert(trip.base && mind.move[0] > 0);
    mind_flee(ends[0]);
    mind.tick += kPlanTicks / 2;
    tick();
    assert(mind.task == TASK_ROAM && mind.move[0] < 0 && trip.base && !trip.raid);

    /* Neither way should be followed after a change of task, even on the very next tick. */
    decide();
    assert(mind.task == TASK_CORE && mind.move[0] > 0 && trip.base && trip.raid);
    mind_flee(ends[0]);
    tick();
    assert(mind.task == TASK_ROAM && mind.move[0] < 0 && trip.base && !trip.raid);
    trip.on = 0;
}

/* Checks that a saved graph arriving during the walk can replace a way to the roof. */
static void test_raid_roof(void) {
    start_generator_trip();

    /* Put the core three seconds to the left of the entrance, beyond its direct approach. */
    mind.at[0] -= WALK * SECONDS(2);
    mind.goal[0] -= WALK * SECONDS(3);
    memcpy(G(mind.object + MOBY_POSITION), mind.goal, sizeof mind.goal);
    trip.grows = 1;
    decide();
    assert(mind.move[0] < 0);

    /* Half a planning interval later the pad is reachable and the roof still lies ahead. */
    trip.grows = 0;
    mind.tick += kPlanTicks / 2;
    tick();
    assert(mind.move[0] > 0 && trip.raid);
    trip.on = 0;
}

/* Runs one tick with fresh buttons and checks that only the room sees any shots. */
static void raid_tick(void) {
    mind.use = 0;
    mind.fire = 0;
    /* The game reports the pad underfoot before it accepts Triangle. */
    GREF(gaddr, HERO + HERO_GROUND) = mind_distance(mind.at, ends[0]) < PAD_REACH ? moby_of(0) : 0;
    tick();
    assert(!mind.fire || (trip.trips == 1 && !upstairs(mind.at)));
    teleport();
}

/* Checks that the raider heals on the way and never turns back once at the base. */
static void test_raid_health(void) {
    start_generator_trip();
    mind.at[0] -= 95;
    mind_goal_reset();

    /* Two open health boxes, one behind and one ahead (seen in pickup_update). */
    for (int i = 0; i < NODES; i++) {
        const gaddr box = moby_of(NODES + i);

        GREF(uint16_t, box + MOBY_CLASS) = 0x1AF2;
        GREF(uint8_t, box + 0x20u) = 4;
        memcpy(G(box + MOBY_POSITION), mind.at, sizeof mind.at);
        GREF(float, box + MOBY_POSITION) += i ? 15 : -3;
    }

    decide();
    assert(mind.task == TASK_CORE);
    mind.health = 9;
    decide();
    assert(mind.task == TASK_FETCH && mind.object == moby_of(NODES + 1));
    mind.tick += kPlanTicks;
    mind_goal();
    assert(mind.task == TASK_FETCH && mind.object == moby_of(NODES + 1));

    /* Once healed, go straight back to the raid. */
    mind.health = 15;
    mind.tick += kPlanTicks;
    mind_goal();
    assert(mind.task == TASK_CORE);

    /* A pack can appear on the route and be taken by somebody else. */
    const gaddr pack = moby_of(NODES);

    GREF(uint16_t, pack + MOBY_CLASS) = 0x1AFC;
    GREF(uint8_t, pack + 0x20u) = 1;
    GREF(float, pack + MOBY_POSITION) = mind.at[0] + 5;
    mind.health = 8;
    decide();
    assert(mind.task == TASK_FETCH && mind.object == pack);
    GREF(uint8_t, pack + 0x20u) = 3;
    mind.tick += kPlanTicks;
    mind_goal();
    assert(mind.task == TASK_CORE && mind.move[0] > 0);

    /* Another hit in the open is no reason to go back for a box. */
    mind.health = 6;
    memcpy(mind.at, ends[0], sizeof mind.at);
    raid_tick();
    assert(mind.task == TASK_CORE && mind.use);
    trip.on = 0;
}

/* Checks that a raider runs all the way to the press even with a teammate far behind. */
static void test_run_to_pad(void) {
    start_generator_trip();
    /* One guard and two attackers. Six seconds of covered ground lead to the entrance. */
    mind.team_size = 3;
    mind.at[0] -= WALK * SECONDS(6);
    mind_goal_reset();
    hidden = 1;
    struct mind_foe* mate = &mind.foes[0];

    mate->friend_of = 1;
    mate->alive = 1;

    /* The teammate is several seconds behind and out of sight of the entrance. */
    for (int i = 0; i < MIND_TRAIL; i++) {
        memcpy(mate->trail[i], mind.at, sizeof mind.at);
        mate->trail[i][0] -= WALK * SECONDS(4);
    }

    decide();
    assert(mind.task == TASK_CORE && mind.move[0] > 0);

    /* Every tick advances, including the first one after a push away from the pad. */
    for (int i = 0; i < SECONDS(7); i++) {
        const float left = ends[0][0] - mind.at[0];

        /* The last second is in the open. */
        hidden = left > WALK * MIND_SECOND;
        raid_tick();

        /* Contact must take the very first press. */
        if (left < PAD_REACH) {
            assert(mind.use);
            break;
        }

        assert(!mind.use && mind.move[0] > 0);

        /* A bump in the last second must not send the bot back to an old waypoint. */
        if (i == SECONDS(5)) {
            mind.at[0] -= PAD_REACH;
        }
    }

    assert(mind.use && mind.task == TASK_CORE);
    trip.on = 0;
}

/* Checks that a raider can get past a missed step and a blocked ramp while shooting. */
static void test_raid_ramp(void) {
    start_generator_trip();
    mind.at[0] -= WALK * SECONDS(6);
    decide();
    assert(mind.move[0] > 0);

    /* A push past the first step calls for a new way from the landing point. */
    mind.at[0] += WALK * SECONDS(2);
    mind.tick += kPlanTicks / 2;
    tick();
    assert(mind.move[0] > 0);

    /* A raider bouncing off the same obstacle is stuck even with its eyes on a foe. */
    for (int i = 0; i < SECONDS(6); i++) {
        mind.tick++;
        mind.look_tense = 1;
        mind.at[1] = ends[0][1] + (i / MIND_SECOND % 2 ? PAD_REACH : -PAD_REACH);
        mind_goal();
    }

    assert(trip.stuck && mind.task == TASK_CORE);
    trip.on = 0;
}

/* Checks the gate before a fight can take the planning tick away from a nearby raider. */
static void test_gate_on_errand(void) {
    start_generator_trip();
    const gaddr core = mind.object;

    /* The last search for a pickup saw the gate closed. */
    mind_goal_reset();
    mind.task = TASK_FETCH;
    mind.ride.seat = CAR;
    mind.team_size = 3;
    mind.rank = 1;
    assert(!mind_choose_raid(1));
    mind.rank = 0;
    assert(mind_choose_raid(1));
    assert(mind.task == TASK_CORE && mind.object == core && !mind.ride.seat);
    assert(mind_raids_core());
    raid_tick();
    assert(mind.use);
    trip.on = 0;
}

/* Checks the lip of a raised entrance and a push away from the first press. */
static void test_pad_rim(void) {
    start_generator_trip();

    /* Half a second from the pad and below its top, the bot needs a hop. */
    mind.at[0] -= WALK * MIND_SECOND / 2;
    mind.at[2] -= MIND_CHEST;
    mind.tick += kPlanTicks;
    mind.jump = 0;
    raid_tick();
    assert(mind.jump && mind.move[0] > 0 && !mind.use);

    /* At the top of a double jump the pad is well below the hero. Keep steering to it. */
    mind.at[2] = ends[0][2] + 4 * PAD_REACH;
    mind.jump = 0;
    raid_tick();
    assert(mind.move[0] > 0 && !mind.use);

    /* The pad takes a press on contact. A missed one must be released before the next. */
    memcpy(mind.at, ends[0], sizeof mind.at);
    raid_tick();
    assert(mind.use && !mind.jump);
    mind.at[0] -= 2 * PAD_REACH;
    raid_tick();
    assert(!mind.use && mind.move[0] > 0 && !trip.left);

    /* Back on the pad, do not spend half a second waiting for a press. */
    memcpy(mind.at, ends[0], sizeof mind.at);

    /* Stop when the game accepts a fresh edge. */
    for (int i = 0; i < PRESS_TICKS && !trip.left; i++) {
        raid_tick();
    }

    assert(trip.left);
    trip.on = 0;
}

/* Checks that a broken entrance gets several presses before the bot gives up. */
static void test_failed_entrance(void) {
    start_generator_trip();
    GREF(gaddr, HERO + HERO_GROUND) = moby_of(0);
    avoided_pad = 0;
    int presses = 0;

    /* The game never answers. Count the attempts in the first second. */
    for (int i = 0; i < MIND_SECOND; i++) {
        mind.use = 0;
        tick();
        presses += mind.use;
    }

    assert(presses > 2 && !avoided_pad);
    play(SECONDS(5));
    assert(avoided_pad && !mind_choose_raid(1));
    trip.on = 0;
}

/* Checks the first step onto the entrance, between presses and off centre. */
static void test_entrance_press(void) {
    start_generator_trip();

    /* Halfway between presses, three quarters of the way to the rim. */
    mind.tick += PRESS_TICKS / 2;
    mind.at[0] -= 0.75f * PAD_REACH;

    /* Contact before the air counter clears cannot take a press. */
    GREF(int16_t, HERO + kAirFrames) = 14;
    raid_tick();
    assert(!mind.use);
    GREF(int16_t, HERO + kAirFrames)--;

    /* Standing on the rim is enough for the prompt (seen in game code: vehicle_pad_update). */
    raid_tick();
    assert(mind.use);
    raid_tick();
    assert(trip.left && !mind.use);

    /* Only the return trip may press Triangle again. */
    raid_tick();
    assert(!mind.use);
    trip.on = 0;
}

/* Checks a hit that ends the teleport state but leaves both pad fields set. */
static void test_interrupted_trip(void) {
    float* health = start_generator_trip();
    int hit = 0;

    /* Interrupt both crossings. Only another press can restart the stopped countdown. */
    for (int i = 0; i < SECONDS(5) && trip.trips < 2; i++) {
        raid_tick();

        /* The hit throws the hero off the entrance before it can finish the trip. */
        if (trip.trips == hit && trip.left == TRIP_TICKS / 2) {
            trip.left = 0;
            hit++;
            mind.at[0] -= 2 * PAD_REACH;
        }

        /* Once the event has reached the bot, it must leave a running trip alone. */
        if (trip.left > 0 && trip.left < TRIP_TICKS) {
            assert(!mind.use);
        }

        /* The first shot in the room sends the bot home. */
        if (mind.fire) {
            *health = 0;
        }
    }

    assert(hit == 2 && trip.trips == 2 && upstairs(mind.at));
    trip.on = 0;
}

/* Checks that the raider returns through the pad after the last hit. */
static void test_generator_trip(void) {
    float* health = start_generator_trip();

    /* Allow a press and a trip each way, with one planning interval to turn around. */
    for (int i = 0; i < 2 * (PRESS_TICKS + TRIP_TICKS) + kPlanTicks; i++) {
        raid_tick();

        /* The first shot destroys the core. */
        if (mind.fire) {
            assert(*health > 0);
            *health = 0;
        }
    }

    /* One entry and one return. */
    assert(!*health && trip.trips == 2 && upstairs(mind.at));
    trip.on = 0;
}

/* Checks that an ineffective shot brings the raider closer, then sends it back out. */
static void test_ineffective_raid(void) {
    start_generator_trip();
    int advanced = 0;

    /* Fifteen seconds cover both trips, a walk each way and the wait for damage. */
    for (int i = 0; i < SECONDS(15) && trip.trips < 2; i++) {
        raid_tick();
        advanced |= mind.fire && mind_distance(mind.at, ends[1]) > PAD_REACH;
    }

    assert(advanced && upstairs(mind.at));
    trip.on = 0;
}

/* Checks the guard's response to the home bar falling during an errand. */
static void test_base_alarm(void) {
    begin(0);
    mind.team_size = 2;
    mind.rank = 1;
    GREF(int32_t, TEAMS + TEAMS_BASE) = 0;
    GREF(uint16_t, moby_of(0) + MOBY_CLASS) = 0x0CBE;
    /* mp_node_update publishes the base bars in the team record. */
    GREF(float, TEAMS + 0x148u) = 100;
    decide();
    assert(mind.task == TASK_CRANK);
    GREF(float, TEAMS + 0x148u) = 80;
    mind.tick += 45;
    mind_goal();
    assert(mind.task == TASK_GUARD && mind.object == moby_of(0));
}

/* Places both flags on their stands, without nodes. */
static void flags(void) {
    begin(0);
    mind.mode = MODE_CTF;
    GREF(uint16_t, moby_of(0) + MOBY_CLASS) = 0x1C31;
    GREF(uint16_t, moby_of(1) + MOBY_CLASS) = 0x1C2F;

    /* flag_is_at_home checks the stand position and the carrier slot. */
    for (int i = 0; i < 2; i++) {
        memcpy(G(variables_of(i)), G(moby_of(i) + MOBY_POSITION), 3 * sizeof(float));
        GREF(int32_t, variables_of(i) + 0x10u) = -1;
    }
}

/* Checks both roles for every team size, including a lone raider. */
static void test_flag_roles(void) {
    /* Half a full room can have twelve bots. */
    for (int size = 1; size <= 12; size++) {
        int guards = 0;
        int groups[3] = {0};

        /* Give each bot the same view from the start. */
        for (int rank = 0; rank < size; rank++) {
            flags();
            mind.team_size = size;
            mind.rank = rank;
            decide();
            assert(
                (mind.task == TASK_GUARD && mind.object == moby_of(0))
                || (mind.task == TASK_FETCH && mind.object == moby_of(1))
            );
            guards += mind.task == TASK_GUARD;
            assert(mind.route.raid == (mind.task == TASK_FETCH));

            if (mind.route.raid) {
                assert(mind.route.flank >= -1 && mind.route.flank <= 1);
                groups[mind.route.flank + 1]++;
            }
        }

        assert(guards <= size / 3 && (size < 3 || guards > 0));

        /* No solo trip unless there is only one bot. */
        for (int group = 0; group < 3; group++) {
            assert(groups[group] <= 3 && (size == 1 || groups[group] != 1));
        }
    }
}

/* A drop waits for a possible delayed scoreboard update. */
static void test_flag_log(void) {
    flags();
    GREF(gaddr, MODE + 0x210u) = TEAMS;
    GREF(gaddr, HERO + HERO_FLAG) = moby_of(1);
    mind_flag_events();
    mind_flag_events();
    assert(events == 1 && strstr(last_line, "flag taken"));
    GREF(gaddr, HERO + HERO_FLAG) = 0;
    mind_flag_events();
    mind.tick += SECONDS(1);
    mind_flag_events();
    assert(events == 2 && strstr(last_line, "flag dropped"));

    GREF(gaddr, HERO + HERO_FLAG) = moby_of(1);
    mind_flag_events();
    GREF(gaddr, HERO + HERO_FLAG) = 0;
    mind_flag_events();
    GREF(int32_t, TEAMS + 8)++;
    mind.tick++;
    mind_flag_events();
    assert(events == 4 && strstr(last_line, "flag captured"));
}

/* Checks escort, theft beside the stand, a dropped flag and its return. */
static void test_flag_carrier(void) {
    flags();
    GREF(int32_t, variables_of(1) + 0x10u) = SLOT + 1;
    decide();
    assert(mind.task == TASK_GUARD && mind.object == moby_of(1));

    GREF(gaddr, HERO + HERO_FLAG) = moby_of(1);
    GREF(int32_t, variables_of(1) + 0x10u) = SLOT;
    mind_goal();
    assert(mind.task == TASK_CARRY);
    GREF(int32_t, variables_of(0) + 0x10u) = SLOT + 1;
    mind_goal();
    assert(mind.task == TASK_GUARD);

    /* The thief dropped it well outside the stand. */
    GREF(int32_t, variables_of(0) + 0x10u) = -1;
    GREF(float, moby_of(0) + MOBY_POSITION) += 5;
    decide();
    assert(mind.task == TASK_FETCH && mind.object == moby_of(0));
    GREF(float, moby_of(0) + MOBY_POSITION) -= 5;
    mind_goal();
    assert(mind.task == TASK_CARRY && mind.goal[0] == GREF(float, variables_of(0)));
}

/* Checks that the retreat leaves a tempting gun alone to reach health. */
static void test_deathmatch(void) {
    begin(0);
    mind.mode = MODE_DEATHMATCH;
    /* A weapon box and a health box in pickup_update's open state. */
    GREF(uint16_t, moby_of(0) + MOBY_CLASS) = 0x1ABA;
    GREF(int32_t, variables_of(0) + 0x7Cu) = WEAPON_ROCKET;
    GREF(uint16_t, moby_of(1) + MOBY_CLASS) = 0x1AF2;
    GREF(uint8_t, moby_of(0) + 0x20u) = 4;
    GREF(uint8_t, moby_of(1) + 0x20u) = 4;
    decide();
    assert(mind.task == TASK_FETCH && mind.object == moby_of(0));

    /* One fifth of full health. */
    mind.health = 3;
    mind_flee(beyond);
    assert(mind.task == TASK_FETCH && mind.object == moby_of(1));
}

/* Puts a vehicle in reach of a healthy bot at the beginning of a long trip. */
static void offer_vehicle(int type) {
    static const struct mind_traits skilled = {.boots = 1, .half_view = 1};

    begin(0);
    mind.traits = &skilled;
    mind.teams_play = 1;
    mind.team_size = 2;
    mind.goal[0] = 80;
    mind.task_until = mind.tick + SECONDS(20);
    GREF(int32_t, CAR_COUNT) = 1;
    /* vehicle_update_seats offers a live vehicle within a few steps. */
    GREF(gaddr, CAR + 0x2D0u) = moby_of(0);
    GREF(int16_t, CAR + 0x2FCu) = (int16_t)type;
    GREF(float, CAR + 0x308u) = 100;
    GREF(float, moby_of(0) + MOBY_POSITION) = 2;
}

/* Puts another player on foot at x, visible to the team on radar. */
static void teammate(int slot, float x) {
    struct mind_foe* f = &mind.foes[slot];

    f->hero = DRIVER;
    f->friend_of = f->alive = 1;

    /* This player stays still. */
    for (int i = 0; i < MIND_TRAIL; i++) {
        f->trail[i][0] = x;
    }
}

/* Use the map 40 pass-by and stand positions on the test's flat floor. The
 * slider is outside the old ten-unit scan, off to the side of the flag route. */
static void test_pass_by(void) {
    const float stands[2][3] = {{219, 254, 200}, {580, 275, 200}};
    const float slider[3] = {341, 305, 200};
    const float player[3] = {337, 318, 200};

    flags();
    mind.teams_play = 1;
    mind.team_size = 12;
    mind.rank = 4;
    memcpy(mind.at, player, sizeof player);

    for (int i = 0; i < 2; i++) {
        memcpy(G(variables_of(i)), stands[i], sizeof stands[i]);
        memcpy(G(moby_of(i) + MOBY_POSITION), stands[i], sizeof stands[i]);
    }

    GREF(int32_t, CAR_COUNT) = 1;
    GREF(gaddr, CAR + 0x2D0u) = moby_of(2);
    GREF(float, CAR + 0x308u) = 100;
    GREF(uint32_t, CAR + 0x2F8u) = 0x8000508;
    GREF(uint16_t, moby_of(2) + MOBY_CLASS) = 0x107C;
    GREF(uint8_t, moby_of(2) + 0x20u) = 1;
    memcpy(G(moby_of(2) + MOBY_POSITION), slider, sizeof slider);
    memcpy(G(CAR + 0x290u), slider, sizeof slider);
    decide();
    assert(mind.route.raid && mind.goal[0] == stands[1][0]);
    assert(mind.ride.seat == CAR && mind.move[1] < -0.9f);

    /* The same stop would lose time if the flag were already close. */
    mind.goal[0] = 360;
    mind.goal[1] = 318;
    assert(!mind_board());
}

/* Places one captured node on the flag road and one neutral node on a flank.
 * The two original node slots hold flags, so the wheels follow the new nodes. */
static void forward_spawn(int rank) {
    flags();
    mind.team_size = 4;
    mind.rank = rank;
    mind.daring = 0;
    mind.teams_play = 1;
    mind.at[0] = 60;
    GREF(float, variables_of(1)) = GREF(float, moby_of(1) + MOBY_POSITION) = 260;

    /* The second node is a hundred units off the road. */
    for (int i = 0; i < NODES; i++) {
        const int node = NODES + i, crank = 2 * NODES + i;
        const float place[3] = {60, i ? 100 : 0, 0};

        GREF(uint16_t, moby_of(node) + MOBY_CLASS) = NODE_CLASS;
        GREF(int32_t, variables_of(node) + NODE_INDEX) = i;
        GREF(int32_t, variables_of(node) + NODE_CRANK) = crank;
        GREF(uint16_t, moby_of(crank) + MOBY_CLASS) = CRANK_CLASS;
        GREF(gaddr, moby_of(crank) + MOBY_VARIABLES) = variables_of(crank);
        GREF(int32_t, variables_of(crank) + CRANK_HOLDER) = -1;
        memcpy(G(moby_of(node) + MOBY_POSITION), place, sizeof place);
        memcpy(G(moby_of(crank) + MOBY_POSITION), place, sizeof place);
        *owner_of(i) = i ? -1 : mind.team;
    }
}

/* Checks that a partner, a threat or the five-second deadline releases a respawn wave. */
static void test_wave(void) {
    forward_spawn(1);
    assert(mind_spawn_node() == 0);
    decide();
    assert(mind.route.raid && mind.route.flank == -1 && mind.move[0] == 0);
    /* A new arrival releases the pair. */
    teammate(2, 61);
    mind.foes[2].here_since = mind.tick + 1;
    tick();
    assert(mind.move[0] > 0);

    forward_spawn(1);
    assert(mind_spawn_node() == 0);
    /* The sentry already at the post is no reason to set out alone. */
    teammate(3, 62);
    decide();
    play(SECONDS(5) - 1);
    assert(mind.at[0] == 60);
    tick();
    assert(mind.at[0] > 60);

    forward_spawn(1);
    assert(mind_spawn_node() == 0);
    decide();
    mind.foe = 0;
    tick();
    assert(mind.move[0] > 0);

    /* A teammate running ahead can be caught without waiting for a third. */
    forward_spawn(1);
    assert(mind_spawn_node() == 0);
    teammate(2, 68);
    decide();
    assert(mind.move[0] == 0);
    mind.foes[2].trail[(mind.tick + 1) % MIND_TRAIL][0] = 70;
    tick();
    assert(mind.move[0] > 0);
}

/* Checks that a guard moves out, escorts a carrier and pursues a thief.
 * During a double theft the scout helps recover the flag and the carrier waits off the stand. */
static void test_support(void) {
    forward_spawn(3);
    assert(mind_spawn_node() == -1);
    decide();
    assert(mind.task == TASK_GUARD && mind.object == moby_of(NODES));
    GREF(int32_t, variables_of(1) + 0x10u) = SLOT + 1;
    decide();
    assert(mind.task == TASK_GUARD && mind.object == moby_of(1));
    GREF(int32_t, variables_of(0) + 0x10u) = SLOT + 2;
    decide();
    assert(mind.task == TASK_FETCH && mind.object == moby_of(0));
    mind.rank = 0;
    decide();
    assert(mind.task == TASK_FETCH && mind.object == moby_of(0));

    GREF(gaddr, HERO + HERO_FLAG) = moby_of(1);
    GREF(int32_t, variables_of(1) + 0x10u) = SLOT;
    decide();
    assert(mind.task == TASK_GUARD && mind.goal[0] == 60);
    GREF(int32_t, variables_of(0) + 0x10u) = -1;
    mind_goal();
    assert(mind.task == TASK_CARRY && mind.goal[0] == 10);
}

/* Checks the scout's second trip to a side node and its newly available ship. */
static void test_ship_route(void) {
    forward_spawn(0);
    mind.fallen[mind.slot].tick = mind.tick;
    decide();
    assert(mind.route.raid);

    /* A ship pad close to the side node, currently locked to the enemy. */
    const float pad[3] = {62, 100, 0};
    GREF(int32_t, CAR_COUNT) = 1;
    GREF(gaddr, CAR + 0x2D0u) = moby_of(6);
    GREF(int16_t, CAR + 0x2FCu) = 1;
    GREF(float, CAR + 0x308u) = 100;
    GREF(uint32_t, CAR + 0x2F8u) = 0x600;
    memcpy(G(CAR + 0x290u), pad, sizeof pad);
    memcpy(G(moby_of(6) + MOBY_POSITION), pad, sizeof pad);
    decide();
    assert(mind.task == TASK_CRANK && mind.goal[1] == 100 && !mind.ride.seat);

    /* When the node changes hands the normal seat planner can press Triangle. */
    *owner_of(1) = mind.team;
    mind.at[1] = 100;
    GREF(uint32_t, CAR + 0x2F8u) = 0x500;
    decide();
    assert(mind.route.raid && mind.use && mind.ride.seat == CAR);
}

/* Checks that a straight crossing permits a boot charge and a gap forbids it. */
static void test_charge(void) {
    static const struct mind_traits skilled = {.boots = 1};

    /* Compare the same stretch with and without the gap. */
    for (int path = 1; path <= 2; path++) {
        flags();
        mind.traits = &skilled;
        crossing = path;
        /* Equipped Charge Boots (seen in game code: hero_attack_input_mp). */
        GREF(int32_t, HERO + 0x18D4u) = 15;
        decide();
        assert(mind.route.raid && mind.charge == (path == 1));
    }
}

/* The leading raider waits near home for a partner, with a hard deadline. */
static void test_rally(void) {
    flags();
    mind.team_size = 3;
    mind.at[0] = 15;
    teammate(2, 0);
    decide();
    assert(mind.route.raid && mind.move[0] == 0);
    teammate(2, 12);
    tick();
    assert(mind.move[0] > 0);

    /* Even if the partner goes back, the group cannot wait forever. */
    teammate(2, 0);
    play(SECONDS(2));
    assert(mind.move[0] > 0);
}

/* Replay the same team from each slot. Even the nearest player has a walk of
 * over sixty units to a slider hidden behind a wall on its spawn pad. */
static void test_team_ride(void) {
    int takers = 0;

    for (int slot = 0; slot < 12; slot++) {
        offer_vehicle(0);
        mind.slot = mind.rank = slot;
        mind.team_size = 12;
        mind.at[0] = (float)slot;
        mind.goal[0] = 240;
        mind.yaw = (float)M_PI;
        hidden = 1;
        /* Map 40's idle slider. st=1 is the moby state at 0x20. */
        GREF(uint16_t, moby_of(0) + MOBY_CLASS) = 0x107C;
        GREF(uint8_t, moby_of(0) + 0x20u) = 1;
        GREF(uint32_t, CAR + 0x2F8u) = 0x8000508;
        GREF(float, CAR + 0x290u) = GREF(float, moby_of(0) + MOBY_POSITION) = 80;

        for (int i = 0; i < 12; i++) {
            if (i != slot) {
                teammate(i, (float)i);
            }
        }

        mind_goal();

        /* Everyone else continues towards the original objective. */
        if (!mind.ride.seat) {
            assert(!mind.use && slot != 11);
            continue;
        }

        assert(mind.move[0] > 0 && !mind.use && slot == 11);
        mind.task_until = mind.tick + 1;

        /* Walk through ordinary planning ticks, even past a task expiry. */
        for (int i = 0; i < SECONDS(12) && !mind.use; i++) {
            tick();
        }

        assert(mind.use && mind.at[0] > 75 && mind.goal[0] == 240);
        GREF(gaddr, CAR + 0x2D8u) = HERO;
        GREF(gaddr, HERO + HERO_VEHICLE) = CAR;
        assert(mind_drive() && mind.ride.current == CAR);
        assert(events == 1 && strstr(last_line, "vehicle enter index=0 type=0 seat=driver"));
        takers++;
    }

    assert(takers == 1);
}

/* Checks the actual seat exclusions, a nearer human and a friendly driver's gun. */
static void test_seats(void) {
    offer_vehicle(0);
    /* A moved vehicle behind a wall is unknown. */
    GREF(float, CAR + 0x290u) = 50;
    hidden = 1;
    assert(!mind_board());
    hidden = 0;
    GREF(gaddr, HERO + HERO_FLAG) = moby_of(1);
    assert(!mind_board());
    GREF(gaddr, HERO + HERO_FLAG) = 0;
    GREF(uint32_t, CAR + 0x2F8u) = 0x8000608;
    assert(!mind_board());
    GREF(uint32_t, CAR + 0x2F8u) = 0x8000000;
    teammate(0, 1);
    assert(!mind_board());
    teammate(0, 0);
    assert(!mind_board());
    teammate(0, -1);

    /* Only these class bytes skip the game's seat update. */
    const int blocked[] = {7, 8, 10};

    for (int i = 0; i < 3; i++) {
        GREF(uint8_t, moby_of(0) + 0xBCu) = (uint8_t)blocked[i];
        assert(!mind_board());
    }

    GREF(uint8_t, moby_of(0) + 0xBCu) = 1;
    /* A teleporter has the prompt until the hero steps off it. */
    GREF(gaddr, HERO + 0x2CCu) = moby_of(1);
    GREF(uint16_t, moby_of(1) + MOBY_CLASS) = 0x10C3;
    assert(mind_board() && !mind.use);
    GREF(gaddr, HERO + 0x2CCu) = 0;
    assert(mind_board() && mind.use);

    /* Yield to a human who arrived before the game accepted the request. */
    mind.use = 0;
    teammate(0, 1);
    assert(!mind_board() && !mind.use && !mind.ride.seat);

    offer_vehicle(1);
    mind.rank = 1;
    mind.task_until = 0;
    /* A gunner joins a friendly driver without waiting to see a foe. */
    GREF(gaddr, CAR + 0x2D8u) = DRIVER;
    GREF(int32_t, DRIVER + 0x2548u) = 1;
    assert(!mind_board());
    GREF(int32_t, DRIVER + 0x2548u) = 0;
    GREF(uint32_t, CAR + 0x2F8u) = 0x100000;
    assert(!mind_board());
    GREF(uint32_t, CAR + 0x2F8u) = 0x1000000;
    GREF(float, moby_of(0) + MOBY_POSITION) = 4;
    assert(mind_board() && mind.use);
}

/* Checks acceleration, climb, one reverse attempt and the actual exit. */
static void test_ride(void) {
    for (int type = 0; type <= 1; type++) {
        offer_vehicle(type);
        corner = hidden = 1;
        mind.at[2] = 10;
        GREF(gaddr, CAR + 0x2D8u) = HERO;
        GREF(gaddr, HERO + HERO_VEHICLE) = CAR;
        assert(mind_drive() && mind.jump);
        assert(type == 1 ? mind.move[1] < 0 : mind.move[0] < 0);
        mind.tick += SECONDS(3);
        mind.jump = 0;
        assert(mind_drive() && !mind.use && !mind.jump);
        assert(type == 1 ? mind.move[1] > 0 : mind.wrench);
        mind.tick += SECONDS(4);
        assert(mind_drive() && mind.use);
        GREF(gaddr, HERO + HERO_VEHICLE) = 0;
        mind.use = 0;
        assert(!mind_drive() && !mind_board());
        assert(events == 2 && strstr(last_line, "reason=stuck"));
    }

    offer_vehicle(0);
    GREF(gaddr, CAR + 0x2D8u) = HERO;
    GREF(gaddr, HERO + HERO_VEHICLE) = CAR;
    assert(mind_drive());
    mind.tick += SECONDS(1);
    GREF(float, moby_of(0) + MOBY_POSITION) = mind.at[0] = 74;
    assert(mind_drive() && mind.use);
    GREF(gaddr, HERO + HERO_VEHICLE) = 0;
    assert(!mind_drive() && strstr(last_line, "reason=goal distance=72.0"));
}

/* A gunner or turret operator fires on sight, then leaves a damaged seat. */
static void test_mounted_gun(void) {
    /* The two passenger seats and the manned turret. */
    for (int type = 0; type <= 2; type++) {
        offer_vehicle(type);
        GREF(gaddr, CAR + 0x2D8u) = type == 2 ? HERO : DRIVER;
        GREF(gaddr, CAR + 0x2DCu) = type == 2 ? 0 : HERO;
        GREF(gaddr, HERO + HERO_VEHICLE) = CAR;
        mind.foe = 0;
        mind.foes[0].place[0] = 10;
        assert(mind_drive() && !mind.fire);
        mind.foes[0].visible = 1;
        mind.tick++;
        assert(mind_drive() && mind.fire && !mind.jump);
        /* Only a tenth of the original health remains. */
        GREF(float, CAR + 0x308u) = 10;
        mind.tick += MIND_SECOND - 1;
        assert(mind_drive() && mind.use);
    }
}

/* Runs the goal and vehicle checks on the same block of guest memory. */
int main(void) {
    openrac_guest_base = calloc(1, MEMORY);
    assert(openrac_guest_base != NULL);

    for (int team = 0; team < 2; team++) {
        check_turns(team);
        check_stuck(team);
    }

    test_seats();
    test_team_ride();
    test_pass_by();
    test_ride();
    test_mounted_gun();
    test_broken_pad();
    test_spread();
    test_generator();
    test_open_generator();
    test_hidden_generator();
    test_raid_detour();
    test_raid_roof();
    test_raid_health();
    test_run_to_pad();
    test_raid_ramp();
    test_gate_on_errand();
    test_pad_rim();
    test_failed_entrance();
    test_entrance_press();
    test_interrupted_trip();
    test_generator_trip();
    test_ineffective_raid();
    test_base_alarm();
    test_flag_roles();
    test_rally();
    test_wave();
    test_support();
    test_ship_route();
    test_charge();
    test_flag_log();
    test_flag_carrier();
    test_deathmatch();
    check_slow();
    check_stops();
    check_no_capture();
    check_turned_back();
    check_flees();
    check_wall();

    for (unsigned start = 0; start < PRESS_TICKS; start++) {
        check_teleporter(SECONDS(10) + start);
    }

    free(openrac_guest_base);

    return 0;
}
