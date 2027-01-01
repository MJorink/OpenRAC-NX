/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A bot's choice of a seat and its driving. Triangle lets vehicle_update_seats handle the same
 * requests, delays and exits as a player. Only the pad moves a vehicle or fires its gun. */
#include <math.h>
#include <string.h>

#include "mp_bot_mind.h"
#include "mp_log.h"
#include "mp_map_tables.h"
#include "openrac/game_host.h"

/* The map's vehicle records and occupants (seen in game code: vehicle_update_seats,
 * vehicle_update_all and vehicle_type0_drive). The snapshot in mp_world.c has the same bound. */
#define VEHICLE_BYTES 0x340u
#define VEHICLES_MAX 32
#define VEHICLE_MOBY 0x2D0u
#define VEHICLE_DRIVER 0x2D8u
#define VEHICLE_GUNNER 0x2DCu
#define VEHICLE_HOME 0x290u
#define VEHICLE_FLAGS 0x2F8u
#define VEHICLE_TYPE 0x2FCu
#define VEHICLE_HEALTH 0x308u
#define HERO_TEAM 0x2548u
#define MOBY_CLASS 0xAAu
#define TELEPORT_CLASS 0x10C3
/* A passenger aims independently of the driver (seen in game code: hover_vehicle_gunner_update). */
#define HERO_CAMERA 0x2530u
#define CAMERA_YAW 0x18u
#define CAMERA_PITCH 0x14u
#define MOBY_POSITION 0x10u
#define MOBY_STATE 0x20u
#define MOBY_GONE 0xFDu
#define MOBY_ACTION 0xBCu
#define MOBY_YAW 0xF8u
#define PAD_TEAM 0x400u
#define PAD_BLUE 0x100u
#define PAD_RED 0x200u
#define ONE_SEAT 0x100000u
#define CLOSE_SEAT 0x1000000u

/* Types in the game's vehicle callback table. */
enum {
    SLIDER,
    SHIP,
    TURRET,
    LAST_TYPE = 3
};

/* Review a claim six times a second. Give a moving gunner seat only a short chase. */
#define SCAN_TICKS 10
#define NEAR_SEAT 16.0f
#define RETRY_TICKS (4 * MIND_SECOND)
/* Allow for seat animation, obstacles, a long crossing and a quiet gun post. */
#define EXIT_TICKS 30
#define STALL_TICKS (3 * MIND_SECOND)
#define RIDE_TICKS (40 * MIND_SECOND)
#define QUIET_TICKS (6 * MIND_SECOND)
#define WALK_LAST 9.0f
#define RIDE_MIN 32.0f

int mind_near_ship_pad(const float place[3]) {
    const struct mp_map_tables* map = mp_map_tables_of(openrac_game_loaded_overlay());

    /* A map without vehicles offers no reason to take a side road. */
    if (!map || !map->vehicles || !map->vcount) {
        return 0;
    }

    const int count = GREF(int32_t, map->vcount);

    /* Only the pad is known from the map. Ignore where a pilot took the ship. */
    for (int i = 0; i < count && i < VEHICLES_MAX; i++) {
        const gaddr vehicle = map->vehicles + (unsigned)i * VEHICLE_BYTES;

        /* A slot without a vehicle has no known pad. */
        if (GREF(uint16_t, vehicle + VEHICLE_TYPE) == SHIP && GREF(gaddr, vehicle + VEHICLE_MOBY)) {
            float pad[3];

            mind_read_place(vehicle + VEHICLE_HOME, pad);

            /* Allow a few seconds on foot between the crank and the pad. */
            if (mind_distance(place, pad) < 25) {
                return 1;
            }
        }
    }

    return 0;
}

/* Returns whether the game can offer the bot the driver or the gunner seat. */
static int free_seat(gaddr vehicle, gaddr driver) {
    const unsigned flags = GREF(uint32_t, vehicle + VEHICLE_FLAGS);
    const gaddr gunner = GREF(gaddr, vehicle + VEHICLE_GUNNER);

    /* A captured pad can lock the vehicle to a team. */
    if ((flags & PAD_TEAM) && !(mind.team == 0 && (flags & PAD_BLUE))
        && !(mind.team == 1 && (flags & PAD_RED))) {
        return 0;
    }

    /* There are no friendly riders in free for all. */
    if (!mind.teams_play && (driver || gunner)) {
        return 0;
    }

    /* A gunner rides only beside a friendly driver. */
    if (driver) {
        return !gunner && !(flags & ONE_SEAT) && GREF(int32_t, driver + HERO_TEAM) == mind.team;
    }

    return !gunner || GREF(int32_t, gunner + HERO_TEAM) == mind.team;
}

/* All copies can see teammates on the radar. Give a tie to the lower slot. */
static int nearest(const float place[3], float distance) {
    /* A person on foot has exactly the same claim as a bot. */
    for (int i = 0; i < MIND_SLOTS; i++) {
        const struct mind_foe* f = &mind.foes[i];

        /* Riders and flag carriers already have a job. */
        if (!f->hero || !f->friend_of || !f->alive || f->seat || GREF(gaddr, f->hero + HERO_FLAG)) {
            continue;
        }

        const float other = mind_distance(f->trail[mind.tick % MIND_TRAIL], place);

        /* Yield as soon as a nearer teammate appears. */
        if (other < distance || (other == distance && i < mind.slot)) {
            return 0;
        }
    }

    return 1;
}

/* An empty vehicle still at its spawn is known from the map. Match the idle distance
 * in vehicle_update_all. A vehicle that moved has to be seen. */
static int known_seat(gaddr vehicle, gaddr moby, const float place[3]) {
    if (!GREF(gaddr, vehicle + VEHICLE_DRIVER) && !GREF(gaddr, vehicle + VEHICLE_GUNNER)) {
        float home[3];

        mind_read_place(vehicle + VEHICLE_HOME, home);
        const float distance = mind_distance(place, home);

        if (distance * distance <= 10) {
            return 1;
        }
    }

    const float eyes[3] = {mind.at[0], mind.at[1], mind.at[2] + MIND_EYES};
    const float seat[3] = {place[0], place[1], place[2] + MIND_CHEST};

    return mind_distance(mind.at, place) < MIND_SIGHT && mp_nav_clear_past(eyes, seat, moby);
}

/* Compares the walk with a walk to the seat and a ride, in units of walking distance.
 * These are planning estimates. A novice wants more time saved before trying to drive. */
static float saving(int type, int gunner, const float place[3], float walk) {
    /* A nearby gunner can join even before a target appears. A fixed gun needs one. */
    if (gunner || type >= TURRET) {
        const int fight = mind.turret || (mind.foe >= 0 && mind.foes[mind.foe].visible);

        return (gunner || fight) ? NEAR_SEAT - walk : 0;
    }

    const float direct = mind_distance(mind.at, mind.goal);

    /* Allow a short-lived task to expire during an approach, keeping the destination. */
    if ((!mind.ride.seat && mind.tick >= mind.task_until) || direct < RIDE_MIN) {
        return 0;
    }

    const float speed = type == SHIP ? 3.0f : 2.5f;
    const float boarding = 12 + 18 * (1 - mind.traits->boots);

    return direct - walk - mind_distance(place, mind.goal) / speed - boarding;
}

/* Keeps the chosen approach until somebody else takes priority or it stops paying off. */
static gaddr choose_seat(void) {
    const struct mp_map_tables* map = mp_map_tables_of(openrac_game_loaded_overlay());

    if (!map || !map->vehicles || !map->vcount) {
        return 0;
    }

    const int count = GREF(int32_t, map->vcount);
    gaddr best = 0;
    float most = 0;
    int passenger = 0;

    /* vehicle_update_all skips seats for respawn, disabled and wrecked vehicles.
     * This is class_byte, separate from the state printed by probe veh. */
    for (int i = 0; i < count && i < VEHICLES_MAX; i++) {
        const gaddr vehicle = map->vehicles + (unsigned)i * VEHICLE_BYTES;
        const gaddr moby = GREF(gaddr, vehicle + VEHICLE_MOBY);

        if (!moby || GREF(uint8_t, moby + MOBY_STATE) >= MOBY_GONE
            || (mind.ride.seat && vehicle != mind.ride.seat)) {
            continue;
        }

        const int action = GREF(uint8_t, moby + MOBY_ACTION);
        const gaddr driver = GREF(gaddr, vehicle + VEHICLE_DRIVER);
        const int type = GREF(uint16_t, vehicle + VEHICLE_TYPE);

        /* The game checks health and team locks again on the actual press. */
        if (action == 7 || action == 8 || action == 10 || type > LAST_TYPE
            || GREF(float, vehicle + VEHICLE_HEALTH) <= 0 || !free_seat(vehicle, driver)) {
            continue;
        }

        float place[3];

        mind_read_place(moby + MOBY_POSITION, place);
        const float walk = mind_distance(mind.at, place);
        const float gain = saving(type, driver != 0, place, walk);

        /* An open gunner seat nearby takes priority over a second vehicle. */
        const int gunner = driver != 0;

        if (gain > 0 && (gunner > passenger || (gunner == passenger && gain > most))
            && nearest(place, walk) && known_seat(vehicle, moby, place)) {
            passenger = gunner;
            most = gain;
            best = vehicle;
        }
    }

    return best;
}

/* Takes the walking route to a seat, releasing Triangle between requests. */
int mind_board(void) {
    /* A flag, a wheel or the run to an open base has first claim on the pad. */
    if (mind.tick < mind.ride.again || GREF(gaddr, mind.hero + HERO_FLAG) || mind.wrench
        || mind_raids_core()) {
        mind.ride.seat = 0;
        return 0;
    }

    const int scan = mind.tick % SCAN_TICKS == 0;

    /* Check other players' claims again on every tick that can press Triangle. */
    if (scan) {
        const gaddr seat = choose_seat();

        /* Allow detours at an estimated five walking units per second. */
        if (seat && !mind.ride.seat) {
            float place[3];

            mind_read_place(GREF(gaddr, seat + VEHICLE_MOBY) + MOBY_POSITION, place);
            const float walk = mind_distance(mind.at, place);

            mind.ride.try_until = mind.tick + (unsigned)((3 + walk / 5) * MIND_SECOND);
        }

        mind.ride.seat = seat;
    }

    const gaddr vehicle = mind.ride.seat;

    if (!vehicle) {
        return 0;
    }

    const gaddr moby = GREF(gaddr, vehicle + VEHICLE_MOBY);

    /* Bound the chase and any rejected requests. */
    if (!moby || mind.tick >= mind.ride.try_until) {
        mind.ride.again = mind.tick + RETRY_TICKS;
        mind.ride.seat = 0;
        return 0;
    }

    float place[3];

    mind_read_place(moby + MOBY_POSITION, place);
    const float x = place[0] - mind.at[0], y = place[1] - mind.at[1], z = mind.at[2] - place[2];
    /* vehicle_update_seats uses the smaller radius only for the driver. */
    const int close = !GREF(gaddr, vehicle + VEHICLE_DRIVER)
                      && (GREF(uint32_t, vehicle + VEHICLE_FLAGS) & CLOSE_SEAT);
    const float range = close ? 8 : 20;

    const gaddr ground = GREF(gaddr, mind.hero + HERO_GROUND);
    const int on_pad = ground && GREF(uint16_t, ground + MOBY_CLASS) == TELEPORT_CLASS;

    /* Keep walking if on another floor or on top of a teleporter. */
    if (!mind.held_fast && !on_pad && x * x + y * y < range && z >= -2.5f && z <= 3) {
        /* Even after a long walk, spend at most two seconds on the prompt. */
        if (mind.ride.try_until > mind.tick + 2 * MIND_SECOND) {
            mind.ride.try_until = mind.tick + 2 * MIND_SECOND;
        }

        mind.use = scan;
        mind.move[0] = mind.move[1] = 0;
        mind.charge = 0;
    } else {
        mind_walk(place, on_pad ? 0.1f : 1.0f);
    }

    return 1;
}

/* Reports actual seat changes, including ejection before a requested exit. */
static void log_ride(const char* event, const char* reason) {
    rac3_mp_log(
        "[info] rac3: bot %d vehicle %s index=%d type=%d seat=%s reason=%s distance=%.1f\n",
        mp_bot_number() + 1,
        event,
        mind.ride.index,
        mind.ride.type,
        mind.ride.driver ? "driver" : "gunner",
        reason,
        (double)mind.ride.distance
    );
}

void mind_dismount(const char* reason) {
    /* An unanswered request is not a ride. */
    if (mind.ride.current) {
        log_ride("exit", mind.ride.reason ? mind.ride.reason : reason);
        mind.task_until = 0;
    }

    memset(&mind.ride, 0, sizeof mind.ride);
    mind.ride.again = mind.tick + RETRY_TICKS;
}

/* Measures the path of the vehicle itself, excluding the hero's entry and exit animations. */
static void track(gaddr vehicle, gaddr moby, int driver, int firing) {
    float place[3];

    mind_read_place(moby + MOBY_POSITION, place);

    /* A change from passenger to driver begins a new trip. */
    if (mind.ride.current != vehicle || mind.ride.driver != driver) {
        const struct mp_map_tables* map = mp_map_tables_of(openrac_game_loaded_overlay());

        mind_dismount("switch");
        mind.ride.current = vehicle;
        mind.ride.index = map ? (int)((vehicle - map->vehicles) / VEHICLE_BYTES) : -1;
        mind.ride.type = GREF(int16_t, vehicle + VEHICLE_TYPE);
        mind.ride.driver = driver;
        mind.ride.since = mind.ride.progress = mind.ride.action = mind.tick;
        mind.ride.health = GREF(float, vehicle + VEHICLE_HEALTH);
        memcpy(mind.ride.last, place, sizeof place);
        memcpy(mind.ride.passed, place, sizeof place);
        log_ride("enter", "boarded");
    }

    mind.ride.distance += mind_distance(place, mind.ride.last);
    memcpy(mind.ride.last, place, sizeof place);

    /* A bend can take the driver away from the goal. Ignore small rocking motions. */
    if (hypotf(place[0] - mind.ride.passed[0], place[1] - mind.ride.passed[1]) > 4) {
        memcpy(mind.ride.passed, place, sizeof place);
        mind.ride.progress = mind.tick;
    }

    /* A gunner stays while the gun has work. */
    if (firing) {
        mind.ride.action = mind.tick;
    }
}

/* Backs away once to get a fresh line on a corner, then gives up on another stall. */
static const char* leave(int drives) {
    const float health = GREF(float, mind.ride.current + VEHICLE_HEALTH);

    /* Bail out after losing most of the health seen at entry. */
    if (health <= mind.ride.health * 0.35f) {
        return "damage";
    }

    /* Bound even a ride in circles. */
    if (mind.tick - mind.ride.since >= RIDE_TICKS) {
        return "timeout";
    }

    /* A fixed gun or gunner needs a target. */
    if (!drives) {
        return mind.tick - mind.ride.action >= QUIET_TICKS ? "quiet" : NULL;
    }

    const float left = hypotf(mind.goal[0] - mind.at[0], mind.goal[1] - mind.at[1]);

    /* Walk the last few steps to reach the wheel or flag. */
    if (left < WALK_LAST) {
        return "goal";
    }

    /* Allow one second for braking and reversing before trying the route again. */
    if (mind.tick >= mind.ride.progress + STALL_TICKS) {
        if (mind.ride.reverse_until) {
            return "stuck";
        }

        mind.ride.reverse_until = mind.tick + MIND_SECOND;
        mind.ride.progress = mind.ride.reverse_until;
        mind.ride.length = 0;
    }

    return NULL;
}

/* Follows the ground graph a few units ahead, without foot-only shortcuts. */
static const float* road(void) {
    /* Refresh after a missed corner. A fast slider can pass a point off to
     * the side and otherwise keep circling back to it. */
    if (mind.ride.at < mind.ride.length && mind.tick - mind.ride.searched >= MIND_SECOND) {
        const float* next = mind.ride.way[mind.ride.at].at;

        if (hypotf(next[0] - mind.at[0], next[1] - mind.at[1]) > WALK_LAST) {
            mind.ride.length = 0;
        }
    }

    /* Refill a used segment, limiting searches when the road ends at a wall. */
    if (mind.ride.at >= mind.ride.length
        && (!mind.ride.searched || mind.tick - mind.ride.searched >= MIND_SECOND)) {
        mind.ride.length = mp_nav_way(mind.at, mind.goal, mind.ride.way, &mind.route, 1);
        mind.ride.at = 0;
        mind.ride.searched = mind.tick;
    }

    /* Discard points within steering distance. */
    while (mind.ride.at < mind.ride.length) {
        const float* point = mind.ride.way[mind.ride.at].at;

        if (hypotf(point[0] - mind.at[0], point[1] - mind.at[1]) > 4) {
            return point;
        }

        mind.ride.at++;
    }

    return NULL;
}

/* Tests the flight path at the current altitude, ignoring the ship itself. */
static int obstacle(gaddr moby) {
    const float x = mind.goal[0] - mind.at[0], y = mind.goal[1] - mind.at[1];
    /* Look up to sixteen units ahead. */
    const float scale = 16 / fmaxf(16, hypotf(x, y));
    const float ahead[3] = {mind.at[0] + x * scale, mind.at[1] + y * scale, mind.at[2]};

    return !mp_nav_clear_past(mind.at, ahead, moby);
}

/* Steers a driver toward the objective and gives a gunner the whole view for aiming. */
static void steer(gaddr moby, int type, int drives, int firing) {
    float yaw = GREF(float, moby + MOBY_YAW);
    const gaddr view = drives ? 0 : GREF(gaddr, mind.hero + HERO_CAMERA);

    /* A gunner can face away from the hull. Use the hull until the seat camera starts. */
    if (view) {
        yaw = GREF(float, view + CAMERA_YAW);
    }

    mind.yaw = yaw;
    const float x = mind.look[0] - mind.at[0], y = mind.look[1] - mind.at[1];
    const float aim = mind_wrap(atan2f(y, x) - yaw);
    /* The right stick aims the guns. Full deflection at half a radian. */
    mind.ride.rx = -2 * aim;
    const float pitch = view ? GREF(float, view + CAMERA_PITCH) : 0;

    mind.ride.ry = 2 * (atan2f(mind.at[2] + MIND_EYES - mind.look[2], hypotf(x, y)) - pitch);
    /* Release between bursts for weapons which fire on a press. */
    mind.fire = firing && fabsf(aim) < 0.35f && mind.tick % SCAN_TICKS != 0;

    /* Reverse with Square in a slider and pull back on the ship's stick. */
    if (mind.tick < mind.ride.reverse_until) {
        mind.wrench = type == SLIDER;
        mind.move[1] = type == SHIP ? 1 : 0;
        mind.ride.rx = 0;
        return;
    }

    const float* target = drives && type == SLIDER ? road() : mind.goal;

    /* Without a road, wait for a new segment or the stall timer. */
    if (!target) {
        return;
    }

    const float turn = mind_wrap(atan2f(target[1] - mind.at[1], target[0] - mind.at[0]) - yaw);

    /* vehicle_type0_drive reads the steering stick and Cross for acceleration. */
    if (drives && type == SLIDER) {
        mind.move[0] = -2 * turn;
        mind.jump = 1;
    } else if (drives && type == SHIP) {
        /* hover_vehicle_drift takes yaw on the right stick, thrust on the left. */
        /* Keep the nose on course when the target is off to the side. */
        mind.ride.rx = firing && fabsf(mind_wrap(turn - aim)) < 0.35f ? -2 * aim : -2 * turn;
        mind.move[1] = fabsf(turn) < 1 ? -1 : 0;
        /* Keep a few units above the destination until the final approach. */
        const float height = mind.goal[2] + 4 - mind.at[2];

        const int blocked = obstacle(moby);

        mind.jump = blocked || height > 1;
        mind.wrench = !blocked && height < -1;
    }
}

int mind_drive(void) {
    const gaddr vehicle = GREF(gaddr, mind.hero + HERO_VEHICLE);

    /* After dismounting, find a fresh path from here and walk a while. */
    if (!vehicle) {
        /* A rejected request never counted as a ride. */
        if (mind.ride.current) {
            mind_dismount("ejected");
        }

        return 0;
    }

    const gaddr moby = GREF(gaddr, vehicle + VEHICLE_MOBY);
    const int driver = GREF(gaddr, vehicle + VEHICLE_DRIVER) == mind.hero;

    /* The game owns the transition between seats. */
    if (!moby || (!driver && GREF(gaddr, vehicle + VEHICLE_GUNNER) != mind.hero)) {
        return 1;
    }

    const int type = GREF(int16_t, vehicle + VEHICLE_TYPE);
    const int drives = driver && (type == SLIDER || type == SHIP);
    const int sees = mind.foe >= 0 && mind.foes[mind.foe].visible;
    const int firing = sees || mind.turret;

    track(vehicle, moby, driver, firing);

    /* Shoot only at a target already seen by the usual senses. */
    if (sees) {
        mind_judge(mind.foe, 0, mind.look);
        mind.look[2] += MIND_CHEST;
    } else if (mind.turret) {
        mind_turret_place(mind.turret, mind.look);
    } else {
        memcpy(mind.look, mind.goal, sizeof mind.look);
    }

    /* Keep the first reason until the game confirms the dismount. */
    if (!mind.ride.reason) {
        mind.ride.reason = leave(drives);
    }

    /* Triangle needs a fresh press after the game's initial seat delay. */
    if (mind.ride.reason) {
        mind.use = mind.tick > mind.ride.since && (mind.tick - mind.ride.since) % EXIT_TICKS == 0;
        return 1;
    }

    steer(moby, type, drives, firing);
    return 1;
}
