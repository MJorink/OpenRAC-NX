/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A bot on its way to a flag, and a foe in a manned turret whose own body is around it. The bot sees
 * and shoots that foe, and turns to it when it is hit from behind. A foe on foot is still run past,
 * and who carries the flag runs on. */
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "mouse_cameras.h"
#include "mp_bot_mind.h"
#include "mp_map_tables.h"
#include "mp_ping.h"
#include "mp_wide.h"
#include "openrac/game_host.h"

#define MEMORY 0x10000u
#define SLOT 1
#define FOE 0

/* The second defender occupies the slot after the bot. */
enum {
    kGuard = 2
};

/* The two heroes, what the net says of them, the turret and its moby. */
#define HEROES 0x1000u
#define HERO_BYTES 0x3000u
#define NETS 0x8000u
#define DATAS 0x8100u
#define TURRET 0x9000u
#define TURRET_MOBY 0xA000u
/* A base's gun, which nobody sits in (seen in game code: gatling_turret_update). */
#define GUN_MOBY 0xB000u
#define GUN_BYTES 0x100u
#define GUN_VARIABLES 0xC000u
#define GUN_CLASS 0x1AD6
#define GUN_HEALTH 0x30u
#define MOBY_POSITION 0x10u
#define MOBY_VARIABLES 0x68u
#define MOBY_CLASS 0xAAu
/* The heroes' fields (seen in game code: hero_record_attacker_mp, vehicle_update_seats). */
#define HERO_POSITION 0xA0u
#define HERO_VEHICLE 0x2528u
#define HERO_TEAM 0x2548u
#define HERO_NET 0x2558u
#define NET_DATA 0x4u
#define DATA_HEALTH 0x44u
#define VEHICLE_MOBY 0x2D0u
#define FOE_UID 0xD

#define AWAY 25.0f
#define HEALTH 15.0f

uint8_t* openrac_guest_base;
struct mind mind;

static const struct mind_traits traits =
    {.reaction = 17,
     .delay = 9,
     .lead = 0.7f,
     .half_view = 0.85f,
     .hearing = 13.0f,
     .memory = 300,
     .hops = 0.4f,
     .weave = 1.5f,
     .burst = 36,
     .pause = 20};

static gaddr hero_of(int slot) {
    return HEROES + (gaddr)slot * HERO_BYTES;
}

/* ---- The rest of the game and of the bot ---- */

int openrac_game_loaded_overlay(void) {
    return 40;
}

gaddr mp_map_moby(int map, unsigned index, int cls) {
    (void)map, (void)index, (void)cls;
    return 0;
}

gaddr rac3_mp_wide_hero(int slot) {
    return slot == SLOT || slot == FOE || slot == kGuard ? hero_of(slot) : 0;
}

/* The turret's body is in every line to who sits in it. */
int mp_nav_clear_past(const float from[3], const float to[3], uint32_t skip) {
    (void)from, (void)to;
    return GREF(gaddr, hero_of(FOE) + HERO_VEHICLE) == 0 || skip == TURRET_MOBY;
}

int mp_nav_clear(const float from[3], const float to[3]) {
    return mp_nav_clear_past(from, to, 0);
}

int mp_nav_step(const float from[3], const float to[3], float fall) {
    (void)from, (void)to, (void)fall;
    return 1;
}

int openrac_rac3_mp_equip(int id) {
    mind.held = id;
    return 1;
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

int mind_commits(void) {
    return 1;
}

/* Starts the Siege trials on the approach to an open base. */
int mind_raids_core(void) {
    return mind.mode == MODE_SIEGE && mind.task == TASK_CORE;
}

int mind_board(void) {
    return 0;
}

int mind_dashes(void) {
    return 0;
}

void mind_flee(const float from[3]) {
    (void)from;
}

int mind_walk(const float place[3], float near_enough) {
    (void)place, (void)near_enough;
    return 0;
}

/* ---- The matches ---- */

/* Starts a match: the bot has `task`, looks along +x, and the foe is at the angle `angle` from that,
 * in the turret with `seated`. */
static void begin(enum mind_task task, float angle, int seated) {
    memset(openrac_guest_base, 0, MEMORY);
    memset(&mind, 0, sizeof mind);

    mind.traits = &traits;
    mind.tick = MIND_SECOND;
    mind.hero = hero_of(SLOT);
    mind.slot = SLOT;
    mind.team = 1;
    mind.mode = MODE_CTF;
    mind.teams_play = 1;
    mind.held = WEAPON_N60;
    mind.ammo = 1u << WEAPON_N60;
    mind.daring = 0.9f;
    mind.task = task;
    mind.hurt_by = -1;
    mind.grudge = -1;
    mind.health = HEALTH;
    mind.health_before = HEALTH;

    for (int i = 0; i < 3; i++) {
        mind.at[i] = 100;
    }

    const float foe[3] = {100 + AWAY * cosf(angle), 100 + AWAY * sinf(angle), 100};

    memcpy(G(hero_of(FOE) + HERO_POSITION), foe, sizeof foe);
    GREF(int32_t, hero_of(FOE)) = FOE_UID;
    GREF(int32_t, hero_of(SLOT) + HERO_TEAM) = 1;
    GREF(int32_t, hero_of(SLOT) + HERO_ATTACKER) = -1;
    GREF(gaddr, hero_of(FOE) + HERO_NET) = NETS;
    GREF(gaddr, NETS + NET_DATA) = DATAS;
    GREF(float, DATAS + DATA_HEALTH) = HEALTH;
    GREF(gaddr, TURRET + VEHICLE_MOBY) = TURRET_MOBY;
    GREF(gaddr, hero_of(FOE) + HERO_VEHICLE) = seated ? TURRET : 0;

    mind_sense_reset();
    mind_fight_reset();
}

/* Plays one tick. The view stays, as nothing here turns it. Returns 1 when the feet are used. */
static int tick(void) {
    mind.tick++;
    mind.fire = 0;
    mind.look_tense = 0;
    mind_sense();
    mind.health_before = mind.health;

    return mind_fight();
}

/* The foe hits the bot in this tick. */
static int tick_hit(void) {
    GREF(int32_t, hero_of(SLOT) + HERO_ATTACKER) = FOE_UID;
    mind.health -= 3;

    return tick();
}

/* A foe in a turret ahead is seen and shot at. */
static void test_sees_gunner(void) {
    int shots = 0;

    begin(TASK_FETCH, 0, 1);

    for (int i = 0; i < 2 * MIND_SECOND; i++) {
        tick();
        shots += mind.fire;
    }

    assert(mind.foe == FOE && mind.foes[FOE].visible);
    assert(mind.look_tense && shots > 0);
}

/* A hit from behind makes a raider turn round, and later it goes on. */
static void test_turns_to_gunner(void) {
    begin(TASK_FETCH, (float)M_PI, 1);

    for (int i = 0; i < MIND_SECOND; i++) {
        assert(!tick() && !mind.look_tense);
    }

    tick_hit();
    assert(!mind.foes[FOE].visible && mind.hurt_by == FOE);
    assert(mind.look_tense && mind.look[0] < mind.at[0] - AWAY / 2);

    for (int i = 0; i < 4 * MIND_SECOND; i++) {
        tick();
    }

    assert(!tick() && !mind.look_tense);
}

/* A far foe on foot does not stop a raid, and no gun stops who has the flag. */
static void test_runs_on(void) {
    begin(TASK_FETCH, (float)M_PI, 0);
    tick();
    assert(!tick_hit() && !mind.look_tense);

    begin(TASK_CARRY, (float)M_PI, 1);
    tick();
    assert(!tick_hit() && !mind.look_tense);
}

/* A fallen teammate leaves a temporary warning on the last live radar position. */
static void test_loss(void) {
    begin(TASK_FETCH, 0, 0);
    GREF(int32_t, hero_of(FOE) + HERO_TEAM) = mind.team;
    tick();
    GREF(float, hero_of(FOE) + HERO_POSITION) = 0;
    GREF(float, DATAS + DATA_HEALTH) = 0;
    tick();
    assert(mind.fallen[FOE].tick == mind.tick);
    assert(mind.fallen[FOE].place[0] == 100 + AWAY);
    tick();
    assert(mind.fallen[FOE].tick < mind.tick);
}

/* Replays the meeting of slots 3 and 2 from seconds 40 to 48 of the eight-bot map 40 log.
 * Interpolates the missing sample at 44 and tests the controls on a flat road without hits. */
static void test_crossing(void) {
    static const float path[][3] =
        {{431.6f, 369.7f, 201.5f},
         {426, 370.2f, 200.9f},
         {421.9f, 370.9f, 200.6f},
         {418.4f, 371, 202.2f},
         {417.85f, 374.1f, 201.4f},
         {417.3f, 377.2f, 200.6f},
         {418.1f, 379.6f, 200.5f},
         {420.6f, 380.8f, 202},
         {421.9f, 381.4f, 200.5f}};
    const float start[3] = {396.9f, 371.7f, 200.5f};
    int aimed = 0, fired = 0, jumped = 0;

    begin(TASK_FETCH, 0, 0);
    memcpy(mind.at, start, sizeof start);
    mind.route.raid = 1;
    mind.daring = 0;
    mind.goal[0] = 580;
    mind.goal[1] = 275;
    mind.goal[2] = 200;

    /* One second between probes. */
    for (unsigned i = 1; i < sizeof path / sizeof path[0]; i++) {
        /* Interpolate to one position per tick. */
        for (unsigned j = 0; j < MIND_SECOND; j++) {
            const float fraction = (float)j / MIND_SECOND;

            /* The other player comes towards the runner and passes. */
            for (unsigned k = 0; k < 3; k++) {
                GREF(float, hero_of(FOE) + HERO_POSITION + k * sizeof(float)) =
                    path[i - 1][k] + fraction * (path[i][k] - path[i - 1][k]);
            }

            mind.jump = 0;
            mind.move[0] = mind.move[1] = 0;

            /* A free runner heads east. Combat can still turn the stick after the route. */
            if (!tick()) {
                mind.move[0] = 1;
                mind_weave();
            }

            aimed += mind.look_tense;
            fired += mind.fire;
            jumped += mind.jump;

            /* Six units per second at full stick on the test road. */
            mind.at[0] += mind.move[0] * 6.0f / MIND_SECOND;
            mind.at[1] += mind.move[1] * 6.0f / MIND_SECOND;
        }
    }

    /* Keep moving past the death site at x=420.5, with a short burst on approach. */
    assert(mind.at[0] > 440 && fabsf(mind.at[1] - start[1]) < 1 && fired && jumped);
    assert(aimed <= MIND_SECOND / 2 && !mind.look_tense);
}

/* Checks the jump past a close opponent and the carrier's uninterrupted run. */
static void test_raid(void) {
    begin(TASK_FETCH, 0, 1);
    mind.route.raid = 1;
    mind.daring = 0;
    mind.goal[0] = 250;
    mind.goal[1] = mind.at[1];
    GREF(float, hero_of(FOE) + HERO_POSITION) = mind.at[0] + 4;
    int jumped = 0, aimed = 0;

    /* The runner can fire while moving. Being hit does not extend the burst. */
    for (int i = 0; i < MIND_SECOND; i++) {
        mind.jump = 0;
        assert(!tick());
        jumped |= mind.jump;
        aimed += mind.look_tense;
    }

    assert(jumped && aimed > 0 && aimed <= MIND_SECOND / 2);
    assert(!tick_hit() && !mind.look_tense);

    begin(TASK_CARRY, 0, 0);
    mind.carrying = 1;

    /* The flag goes home even with a clear shot. */
    for (int i = 0; i < MIND_SECOND; i++) {
        assert(!tick() && !mind.look_tense);
    }

    /* Every mode still fights a gunner when roaming. */
    for (int mode = MODE_SIEGE; mode <= MODE_DEATHMATCH; mode++) {
        begin(TASK_ROAM, 0, 1);
        mind.mode = mode;

        /* Allow a second to notice the gunner. */
        for (int i = 0; i < MIND_SECOND; i++) {
            tick();
        }

        assert(tick() && mind.look_tense);
    }
}

/* Checks that the route keeps the feet while the raider turns and returns fire. */
static void test_raid_under_fire(void) {
    begin(TASK_CORE, (float)M_PI, 0);
    mind.mode = MODE_SIEGE;
    mind.held = WEAPON_WRENCH;
    tick();

    /* A hit from behind gives a direction, but no blind shot. */
    assert(!tick_hit() && mind.hurt_by == FOE);
    assert(mind.look_tense && mind.look[0] < mind.at[0] && !mind.fire);

    mind.yaw = (float)M_PI;
    int fired = 0;

    /* Remember the attacker throughout the turn, still taking time to react. */
    for (int i = 1; i < traits.reaction; i++) {
        assert(!tick() && mind.foe == FOE && !mind.fire);
    }

    /* Once ready, trade the wrench for the loaded rifle without waiting for a weapon check. */
    assert(!tick() && mind.foes[FOE].visible && mind.held == WEAPON_N60);

    /* Give the weapon time to fire, still leaving the stick free for the entrance. */
    for (int i = 0; i < MIND_SECOND; i++) {
        assert(!tick() && mind.look_tense);
        fired |= mind.fire;
    }

    assert(fired);

    /* The room gets the next shot even if the guard is still in the last sight sample. */
    GREF(uint8_t, mind.hero + kHeroInBase) = 1;
    assert(!tick() && !mind.look_tense && !mind.fire);
}

/* An exposed gun can be shot before the bot crosses into its range. */
static void test_raid_gun(void) {
    begin(TASK_CORE, 0, 0);
    mind.mode = MODE_SIEGE;
    mind.turrets[mind.turret_count++] = TURRET_MOBY;
    /* A small hostile turret in its firing state (seen in node_turret_update). */
    GREF(uint16_t, TURRET_MOBY + 0xAAu) = 0x1A63;
    GREF(uint8_t, TURRET_MOBY + 0x20u) = 4;
    GREF(gaddr, TURRET_MOBY + 0x68u) = TURRET;
    GREF(float, TURRET + 0x30u) = 20;
    GREF(float, TURRET + 0x250u) = 16;
    const float place[3] = {mind.at[0] + 20, mind.at[1] + 2, mind.at[2]};

    memcpy(G(TURRET_MOBY + 0x10u), place, sizeof place);
    int fired = 0;

    /* A guard in sight must not draw the shots meant for the gun. */
    for (int i = 0; i < MIND_SECOND; i++) {
        assert(!tick());
        fired |=
            i > MIND_SECOND / 2 && mind.fire && mind.foes[FOE].visible && mind.look[1] == place[1];
    }

    assert(fired);
    mind.at[0] += 10;
    assert(!tick() && mind.look[1] == place[1]);

    /* A direct hit from the guard still gets an answer. */
    assert(!tick_hit() && mind.look[1] == mind.at[1]);

    /* A hit without a player must not renew the guard's claim on the shot. */
    GREF(int32_t, mind.hero + HERO_ATTACKER) = -1;
    mind.health--;
    assert(!tick() && mind.look[1] == place[1]);

    /* A passing Ranger is closer, but the gun still covers the pad. */
    const gaddr ranger = TURRET_MOBY + 0x100u;
    const float closer[3] = {mind.at[0] + 5, mind.at[1], mind.at[2]};

    mind.turrets[mind.turret_count++] = ranger;
    GREF(uint16_t, ranger + 0xAAu) = 0x109F;
    GREF(gaddr, ranger + 0x68u) = TURRET;
    memcpy(G(ranger + 0x10u), closer, sizeof closer);

    /* Allow a new turret scan. */
    for (int i = 0; i < MIND_SECOND; i++) {
        assert(!tick() && mind.turret == TURRET_MOBY);
    }

    /* A folded gun has no body to hit. */
    GREF(uint8_t, TURRET_MOBY + 0x20u) = 1;
    assert(!tick() && mind.look[1] == mind.at[1]);
}

/* Checks that a nearer guard does not distract the raider from a visible attacker. */
static void test_raid_target(void) {
    begin(TASK_CORE, 0, 0);
    mind.mode = MODE_SIEGE;
    const gaddr guard = hero_of(kGuard);
    const float place[3] = {mind.at[0] + AWAY / 2, mind.at[1], mind.at[2]};

    /* Both guards are alive and in sight. */
    GREF(gaddr, guard + HERO_NET) = NETS;
    memcpy(G(guard + HERO_POSITION), place, sizeof place);

    /* Give the nearer guard time to draw fire. */
    for (int i = 0; i < MIND_SECOND; i++) {
        tick();
    }

    assert(mind.foe == kGuard);
    assert(!tick_hit() && mind.foe == FOE);
    assert(mind.look[0] > place[0]);

    /* A fallen attacker is no target. */
    GREF(gaddr, hero_of(FOE) + HERO_NET) = 0;
    assert(!tick() && mind.foe == kGuard);
}

/* Checks the range and target tiebreaker. A distant rider is beyond rocket range. */
static void test_armour(void) {
    begin(TASK_ROAM, 0, 1);
    mind.foe = FOE;
    mind.foes[FOE].visible = 1;
    mind.foes[FOE].seat = hero_of(FOE);
    mind.ammo |= (1u << WEAPON_FLUX) | (1u << WEAPON_ROCKET);
    mind.favourite = WEAPON_FLUX;

    /* At medium range both guns reach. */
    mind.tick = 120;
    mind_take_weapon(22);
    assert(mind.held == WEAPON_ROCKET);

    /* Wait for the switch delay and move beyond the rocket's reach. */
    mind.tick += 120;
    mind_take_weapon(60);
    assert(mind.held == WEAPON_FLUX);
}

/* A turret whose map is gone, its memory cleared, is let go in the same tick. */
static void test_turret_gone(void) {
    const float place[3] = {100 + AWAY, 100, 100};

    begin(TASK_ROAM, (float)M_PI, 0);
    memcpy(G(GUN_MOBY + MOBY_POSITION), place, sizeof place);
    GREF(uint16_t, GUN_MOBY + MOBY_CLASS) = GUN_CLASS;
    GREF(gaddr, GUN_MOBY + MOBY_VARIABLES) = GUN_VARIABLES;
    GREF(float, GUN_VARIABLES + GUN_HEALTH) = HEALTH;
    mind.turrets[0] = GUN_MOBY;
    mind.turret_count = 1;

    /* It is found within a second. */
    for (int i = 0; i < MIND_SECOND && !mind.turret; i++) {
        tick();
    }

    assert(mind.turret == GUN_MOBY);

    memset(G(GUN_MOBY), 0xEE, GUN_BYTES);

    /* Longer than from one look at the turrets to the next. */
    for (int i = 0; i < MIND_SECOND; i++) {
        tick();
        assert(!mind.turret);
    }
}

int main(void) {
    openrac_guest_base = calloc(1, MEMORY);
    assert(openrac_guest_base != NULL);
    test_armour();
    test_sees_gunner();
    test_turns_to_gunner();
    test_runs_on();
    test_raid();
    test_raid_under_fire();
    test_raid_gun();
    test_raid_target();
    test_crossing();
    test_loss();
    test_turret_gone();
    free(openrac_guest_base);

    return 0;
}
