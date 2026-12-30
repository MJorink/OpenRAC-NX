/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Where a bot goes and why. It reads the map's objects as a player reads the map screen: the nodes
 * and their owners, the bases, the flags, the ammunition. The bots share jobs by team position
 * and distance. Each walks there by the floors of mp_bot_nav.c. */
#include <math.h>
#include <string.h>

#include "mouse_cameras.h"
#include "mp_bot_mind.h"
#include "mp_log.h"
#include "mp_map_tables.h"
#include "mp_wide.h"
#include "openrac/game_host.h"
#include "rac3_version.h"

/* The classes of the objects (seen in game code: node_net_event_capture, crank_net_event,
 * ctf_flag_update, base_core_net_event, ammo_pickup_net_event). */
#define NODE_CLASS 0x1A47
#define FLAG_OF_TEAM_1 0x1C2F
#define FLAG_OF_TEAM_0 0x1C31

/* A moby's fields and those classes' variables. */
#define MOBY_POSITION 0x10u
#define MOBY_STATE 0x20u
#define MOBY_VARIABLES 0x68u
#define MOBY_CLASS 0xAAu
#define NODE_INDEX 0x2Cu
#define NODE_CRANK 0x3Cu
#define CRANK_PROGRESS 0x0u
#define CRANK_HOLDER 0x50u
#define FLAG_CARRIER 0x10u
#define FLAG_TEAM 0x14u
#define FLAG_HOME 0x0u
/* Both teams' scores, as copied by mp_world.c from the match. */
#define MATCH_CAPTURES 0x210u
#define CAPTURES_FIRST 0x8u
/* The light holds the gate and the generator index (seen in game code: mp_node_send_events). */
#define BASE_LIGHT 0x0CBE
#define BASE_GENERATOR 0x1C57
#define BASE_CORE_INDEX 0xB4u
#define CORE_HEALTH 0x30u
/* Current base strength on the team bars (seen in game code: mp_node_update). */
#define BASE_STRENGTH 0x148u
/* One defender in each group of four, the first seat leading the attack. */
#define ROLE_GROUP 4
/* A flag must be closer than two units with no carrier (seen in game code: flag_is_at_home). */
#define FLAG_RADIUS 2.0f
#define AMMO_TAKEN 3
/* The boxes of the map: closed until shot, then open until somebody stands in it for a second (seen
 * in game code: pickup_update). The pack is what a dead player drops (weapon_pickup_handle_event). */
#define HEALTH_CLASS 0x1AF2
#define PACK_CLASS 0x1AFC
#define PACK_TAKEN 3
#define BOX_CLOSED 1
#define BOX_OPENS 3
#define BOX_OPEN 4
#define BOX_GIVES 5
#define BOX_ITEM 0x7Cu
#define BOX_SHOT 12.0f
#define FULL_HEALTH 15.0f
/* The bits of the ammunition that are weapons: 1 to 7 and 9. */
#define WEAPON_BITS 0x2FEu
/* A jump pad and where it aims: a box of the level's list or a moby (seen in game code:
 * moby_link_position_get, swing_anchor_update_mp). */
#define LEAP_CLASS 0x10C4
#define LEAP_BOX 0x0u
#define LEAP_TARGET 0x4u
#define LEVEL_BOXES RAC3_LADDR(39, 0x0024C000u)
#define BOX_BYTES 0x80u
#define BOX_PLACE 0x30u
/* How near to its place a leap ends. */
#define LEAP_RING 5.0f
/* A teleporter: the other one, and the base whose team may use it, with the base's team and whether
 * everybody may (seen in game code: vehicle_pad_update, vehicle_pad_net_event). */
#define TELEPORT_CLASS 0x10C3
#define TELEPORT_TARGET 0x0u
#define TELEPORT_BASE 0x1Cu
#define CORE_TEAM 0x1Cu
#define CORE_OPEN 0x40u
/* How near to a pad's middle to stand, and how often its button is pressed. */
#define PAD_NEAR 0.5f
#define PAD_EVERY 30
/* Leave time to release Triangle, but retry six times a second under fire. */
#define ENTRY_EVERY (MIND_SECOND / 6)
/* A hit can leave the flag set after the countdown stops (seen in game code:
 * player_start_vehicle_board, hero_take_hit_mp, hero_update_state_mp). */
#define HERO_TELEPORTS 0x13D4u
#define HERO_TRIP_LEFT 0x13D8u
/* Air time limit at 60 Hz (vehicle_pad_update, mp/pal60_c.tsv). */
#define HERO_AIR_FRAMES 0x2DEu
#define PAD_AIR_FRAMES 14
#define STATE_GONE 0xFD

/* The match's teams (seen in game code: mp_match_update). */
#define MATCH_TEAMS 0x20Cu
#define TEAMS_BASE 0x40u
#define TEAMS_BASE_TEAM 0x88u
#define TEAMS_OWNERS 0xA8u
#define NODES 8
#define BASES 2

/* The objects of the map, found again now and then. */
#define NODES_MOST 8
#define THINGS_MOST 96

/* Ticks between two looks at the objects, between two thoughts about the task, and how long a way
 * is kept. */
#define OBJECTS_EVERY 240
#define THINK_EVERY 45
#define WAY_KEPT 150

/* The crank: how near to stand, how near a foe stops it (seen in game code: crank_update), and how
 * long the wrench's button is up and down. */
#define CRANK_NEAR 1.9f
#define CRANK_FOE 4.5f
#define CRANK_PRESS 3
#define CRANK_EVERY 40
/* How long a bot turns a wheel that comes no nearer to its team's end, and how much is nearer. A
 * wheel at its end lets go of the hero after about a second. */
#define CRANK_IDLE (3 * MIND_SECOND)
#define CRANK_STEP 0.001f

/* How often a bot with nothing to do goes where the radar shows a foe, and how wrong it reads it. */
#define RADAR_CHANCE 0.8f
#define RADAR_ERROR 14.0f

/* How a friend nearer to an object weighs, in units. */
#define FRIEND_COST 35.0f
/* A bot stands this far from a base that it shoots. */
#define CORE_NEAR 16.0f

/* Run the last ten seconds to the entrance. After two seconds without damage try a closer shot.
 * After eight, leave and try again later. */
enum {
    kRaidSeconds = 10,
    kCloseIn = 2 * MIND_SECOND,
    kLeaveCore = 8 * MIND_SECOND
};

/* How many things it remembers not to go for again. */
#define GIVEN_UP 4
/* How far a hurt bot runs. */
#define FLEE_FAR 35.0f
/* The Charge Boots' number, their box and the word of the hero that holds what it wears (seen in game
 * code: hero_attack_input_mp), how many cells of the way have to be straight and even
 * for them, and how straight and even. */
#define BOOTS 15
#define BOOTS_CLASS 0x1B09
#define HERO_BOOTS 0x18D4u
#define BOOTS_POINTS 16
/* The cells for a dash through the other base, and how good a bot is that thinks of it. */
#define DASH_POINTS 6
#define DASH_SKILL 0.5f
#define BOOTS_SLOPE 0.6f
#define BOOTS_ANGLE 0.22f
/* The longest jump of a way. */
#define JUMP_REACH 7.0f
/* The tolerance for a missed step or destination. */
#define WAY_MISSES 5.0f
/* A place this much higher than the end of the way is on top of a wall. */
#define OVER_WALL 3.2f

/* A bot that moved less than this in the time is stuck. */
#define STUCK_TICKS 40
#define STUCK_LENGTH 0.8f
/* How far a bot next to death walks for health. */
#define HEALTH_WORTH 110.0f
/* How soon a wound is worth that whole way, and the share of health that is enough for a raid. */
#define HEALTH_HASTE 1.6f
#define RAID_HEALTH 0.75f
/* And how far one goes that has the first gun only. */
#define FIRST_WEAPON_WORTH 150.0f
/* A turret this near to a thing guards it, and what that costs in units of the way. */
#define GUARD_LENGTH 12.0f
#define GUARD_COST 25.0f
/* A bot this near to a thing does not turn away when its time is over. */
#define NEARLY_THERE 25.0f
/* The longest detour for a node on the way to the flag. */
#define NODE_DETOUR 45.0f
/* This near to the other team's flag or open core nothing else matters. */
#define COMMIT_LENGTH 60.0f
/* The share of a thing's distance that counts even when it lies on the way. */
#define ON_THE_WAY 0.4f
/* Count five seconds from respawn, even when a pickup comes first. */
#define WAVE_WAIT (5 * MIND_SECOND)
/* How far a player runs in a second (measured). */
#define WALK_SPEED 7.0f
/* One that walks but stays this near to a place for the time runs in circles: what is ahead of it is
 * no way. */
#define CIRCLE_SECONDS 5
#define CIRCLE_LENGTH 9.0f
#define CIRCLE_RADIUS 2.0f

static struct {
    gaddr nodes[NODES_MOST], flags[2], things[THINGS_MOST];
    int node_count, thing_count;
    gaddr pads[MP_NAV_LINKS]; /* Jump pads and teleporters. */
    int pad_count;
    unsigned closed_until[NODES_MOST]; /* A node no way led to is left alone until then. */
    unsigned looked;
    float strength;        /* Last reading of the home base's bar. */
    unsigned defend_until; /* How long to respond to a loss of strength. */
    unsigned base_again;   /* Try a different objective after a failed route. */
    unsigned core_since;   /* First tick in range or last damage to the generator. */
    float core_health;     /* Health when that timer started. */
    gaddr entrance;        /* Surface pad of the base under attack. */
    unsigned enter_again;  /* Release Triangle between attempts at the entrance. */
    int trip_left;         /* Updates remaining in the teleport state. */
    unsigned trip_changed; /* Last tick the countdown advanced. */
    unsigned pad_since;    /* Time spent waiting for one pad to work. */
    float pad[3];
    float pad_left;       /* Moving closer is progress even on a long approach. */
    int carrying;         /* A change of carrier cancels the previous errand. */
    unsigned rally_until; /* One short wait for company per life. */
    int regroup;          /* The next departure is from a respawn, possibly at a node. */
    int waiting;          /* Carrying while the home flag is away. */

    gaddr wheel;       /* The wheel it turned last. */
    unsigned wheel_at; /* The last tick it had that wheel. */
    float wheel_left;  /* The least that was left to turn, 0 to 1. */
    int wheel_idle;    /* The ticks it turned without getting nearer. */

    struct mp_nav_point way[MP_NAV_POINTS];
    int length, at;
    float to[3];
    unsigned made;

    float stuck_at[3];
    unsigned stuck_since;
    int stuck; /* How often in a row. */
    float circle_at[3];
    unsigned circle_since;

    unsigned boots_at; /* No boots before this tick. */
    int lost;          /* No floor leads to the place. */
    int nowhere;       /* The last search found no step that leads nearer to it. */
    gaddr flag_left;   /* A flag that no way led to, left alone for a while. */
    unsigned flag_left_until;
    unsigned radar_again;     /* No walk to a foe on the radar before this tick. */
    gaddr given_up[GIVEN_UP]; /* The last things it went for, or could not reach. */
    unsigned given_next;
    gaddr extended; /* The thing that got more time. */

    float post[3]; /* Where a guard stands, and until when. */
    unsigned post_until;
    unsigned guard_again; /* No guarding before this tick. */
    unsigned glance_at, glance_until;
    float glance;
} go;

void mind_goal_reset(void) {
    memset(&go, 0, sizeof go);
    mind.route.raid = 0;
    mind.route.core = 0;
    mind.task = TASK_ROAM;
    mind.task_until = 0;
    mind.object = 0;
}

static gaddr variables(gaddr moby) {
    return GREF(gaddr, moby + MOBY_VARIABLES);
}

/* Returns 1 for a class of ammunition (seen in game code: ammo_pickup_update). */
static int is_ammo(int kind) {
    return (kind >= 0x189C && kind <= 0x189F) || (kind >= 0x1B02 && kind <= 0x1B05);
}

/* Returns 1 for a box of the map: a weapon or health (seen in game code: pickup_update). */
static int is_box(int kind) {
    return (kind >= 0x1ABA && kind <= 0x1AC1) || kind == HEALTH_CLASS || kind == 0x1B09
           || kind == 0x1B0A || kind == 0x1B0B || kind == 0x1F1E;
}

/* Returns 1 for a thing worth a walk. */
static int is_thing(int kind) {
    return is_ammo(kind) || is_box(kind) || kind == PACK_CLASS;
}

/* Returns 1 for a class of turret (seen in game code: node_turret_update, gatling_turret_update). */
static int is_turret(int kind) {
    return kind == 0x1A63 || kind == 0x1BBD || kind == 0x16FE || kind == 0x1AD6 || kind == 0x109F;
}

/* Finds the map's objects. */
static void find_objects(void) {
    const int map = openrac_game_loaded_overlay();
    gaddr moby;

    go.node_count = 0;
    go.thing_count = 0;
    go.pad_count = 0;
    mind.turret_count = 0;
    mind.turret = 0;
    go.flags[0] = 0;
    go.flags[1] = 0;
    go.looked = mind.tick;

    /* Every object of the map is looked at once. */
    for (unsigned i = 0; (moby = mp_map_moby(map, i, 0)) != 0; i++) {
        const int kind = GREF(uint16_t, moby + MOBY_CLASS);

        /* An object that is gone, or has no data, has no use. */
        if (GREF(uint8_t, moby + MOBY_STATE) >= STATE_GONE || variables(moby) == 0) {
            continue;
        }

        /* Each class goes to its own list. */
        if (kind == NODE_CLASS && mind.nodes && go.node_count < NODES_MOST) {
            go.nodes[go.node_count++] = moby;
        } else if (kind == FLAG_OF_TEAM_0 || kind == FLAG_OF_TEAM_1) {
            go.flags[kind == FLAG_OF_TEAM_1] = moby;
        } else if (is_turret(kind) && mind.turret_count < MIND_TURRETS) {
            mind.turrets[mind.turret_count++] = moby;
        } else if ((kind == LEAP_CLASS || kind == TELEPORT_CLASS) && go.pad_count < MP_NAV_LINKS) {
            go.pads[go.pad_count++] = moby;
        } else if (is_thing(kind) && go.thing_count < THINGS_MOST) {
            go.things[go.thing_count++] = moby;
        }
    }
}

/* Tells the graph which ground the small turrets of other teams watch. */
static void watch_ground(void) {
    struct mp_nav_watcher watchers[MIND_TURRETS + MIND_SLOTS];
    int count = 0;

    /* A Ranger walks on, and a base's gun sees everything, so neither can be walked around. */
    for (int i = 0; i < mind.turret_count; i++) {
        const float reach = mind_turret_reach(mind.turrets[i]);

        /* One of those that sleep until somebody is near. */
        if (reach > 0 && mind_turret_hostile(mind.turrets[i])) {
            mind_read_place(mind.turrets[i] + MOBY_POSITION, watchers[count].at);
            watchers[count++].reach = reach;
        }
    }

    /* Treat each loss in the last fifteen seconds like a turret with a reach
     * of twelve units. Repeated losses at a crossing add up. */
    for (int i = 0; i < MIND_SLOTS; i++) {
        const unsigned fell = mind.fallen[i].tick;

        if (fell && mind.tick - fell < 15 * MIND_SECOND) {
            memcpy(watchers[count].at, mind.fallen[i].place, sizeof watchers[count].at);
            watchers[count++].reach = 12;
        }
    }

    mp_nav_watch(watchers, count);
}

/* ---- The pads ---- */

/* Returns where jump pad `moby` throws a player (seen in game code: moby_link_position_get). */
static void leap_end(gaddr moby, float out[3]) {
    const int box = GREF(int32_t, variables(moby) + LEAP_BOX);
    const int target = GREF(int32_t, variables(moby) + LEAP_TARGET);

    const gaddr aim =
        target >= 0 ? mp_map_moby(openrac_game_loaded_overlay(), (unsigned)target, 0) : 0;
    const gaddr boxes = GREF(gaddr, OPENRAC_LDATA(39, LEVEL_BOXES));

    mind_read_place(
        aim != 0 ? aim + MOBY_POSITION : boxes + (unsigned)box * BOX_BYTES + BOX_PLACE, out
    );
    out[2] = fmaxf(out[2], GREF(float, moby + MOBY_POSITION + 8)) + 1.0f;
}

/* Returns the team's Base Light. Its position is the approach to the base. */
static gaddr base_light(int team);

/* Returns the pad that `moby` leads to, or 0 for a locked pad, and marks base landings on `link`
 * (seen in game code: vehicle_pad_update, vehicle_pad_net_event). */
static gaddr teleport_end(gaddr moby, struct mp_nav_link* link) {
    const int map = openrac_game_loaded_overlay();
    const int target = GREF(int32_t, variables(moby) + TELEPORT_TARGET);
    const int base = GREF(int32_t, variables(moby) + TELEPORT_BASE);
    const gaddr light = base >= 0 ? mp_map_moby(map, (unsigned)base, 0) : 0;

    /* Nobody carries a flag through one. */
    if (target < 0 || GREF(gaddr, mind.hero + HERO_FLAG) != 0) {
        return 0;
    }

    const gaddr end = mp_map_moby(map, (unsigned)target, TELEPORT_CLASS);

    /* A missing destination must not mark the next link as a base entrance. */
    if (!end) {
        return 0;
    }

    /* A base's own teleporter serves its team, but in Deathmatch everybody. */
    if (light && variables(light) && (mind.mode == MODE_CTF || mind.mode == MODE_SIEGE)) {
        const gaddr teams = GREF(gaddr, rac3_mp_wide_mode() + MATCH_TEAMS);
        const int number = GREF(int32_t, variables(light) + CORE_TEAM);
        const int open = mind.mode == MODE_SIEGE && GREF(int32_t, variables(light) + CORE_OPEN);

        /* A closed teleporter works only for the team that holds its base. */
        if (!open
            && (teams == 0 || number < 0 || number >= BASES
                || GREF(int32_t, teams + TEAMS_BASE_TEAM + 4u * (unsigned)number) != mind.team)) {
            return 0;
        }

        /* Keep the landing and the walk out on the graph even during another errand.
         * Allow one firing distance to the generator and one beyond it. */
        if (open && light == base_light(1 - mind.team)) {
            go.entrance = moby;
            link->base_radius = 2 * CORE_NEAR;
        }
    }

    return end;
}

/* Tells the graph which pads the bot can use now. */
static void offer_pads(void) {
    struct mp_nav_link links[MP_NAV_LINKS];
    int count = 0;

    memset(links, 0, sizeof links);

    /* Each pad becomes a way of the graph. */
    for (int i = 0; i < go.pad_count; i++) {
        const gaddr moby = go.pads[i];

        struct mp_nav_link* link = &links[count];

        mind_read_place(moby + MOBY_POSITION, link->from);

        /* A jump pad throws the hero, and a teleporter needs its end to exist. */
        if (GREF(uint16_t, moby + MOBY_CLASS) == LEAP_CLASS) {
            leap_end(moby, link->to);
            link->step = MP_NAV_LEAP;
            count++;
            continue;
        }

        const gaddr end = teleport_end(moby, link);

        /* The place is a little above the end, so that the floor under it is found. */
        if (end != 0) {
            mind_read_place(end + MOBY_POSITION, link->to);
            link->to[2] += 1.0f;
            link->step = MP_NAV_TELEPORT;
            count++;
        }
    }

    /* A list with an unused, half-written last row would look new each time. */
    memset(&links[count < MP_NAV_LINKS ? count : 0], 0, count < MP_NAV_LINKS ? sizeof *links : 0);
    mp_nav_links(links, count);
}

/* Returns 1 while the pad is taking the hero. Only state 0x66 counts down. */
static int teleporting(void) {
    /* The game clears the flag on arrival. */
    if (!GREF(int32_t, mind.hero + HERO_TELEPORTS)) {
        go.trip_left = 0;
        return 0;
    }

    /* Keep the ordinary pad rules outside Siege. */
    if (mind.mode != MODE_SIEGE) {
        return 1;
    }

    const int left = GREF(int32_t, mind.hero + HERO_TRIP_LEFT);

    /* Allow one repeated sample between hero updates. */
    if (left != go.trip_left) {
        go.trip_left = left;
        go.trip_changed = mind.tick;
    }

    return mind.tick - go.trip_changed <= 1;
}

/* Stands on a pad and uses it. */
static void use_pad(const float pad[3], enum mp_nav_step step, int entrance) {
    const float x = pad[0] - mind.at[0], y = pad[1] - mind.at[1];
    const float away = hypotf(x, y);

    /* A pad on another floor or one that never fires must not hold the bot forever. */
    if (!go.pad_since || mind_distance(go.pad, pad) > PAD_NEAR || away < go.pad_left - PAD_NEAR) {
        memcpy(go.pad, pad, sizeof go.pad);
        go.pad_since = mind.tick;
        go.pad_left = away;
    } else if (mind.tick - go.pad_since > CIRCLE_SECONDS * MIND_SECOND) {
        /* Mark the approach as blocked and try a different objective. */
        mp_nav_avoid(pad, CIRCLE_RADIUS);
        go.lost = 1;
        go.length = 0;
        go.pad_since = 0;
        return;
    }

    /* Press on first contact even at the rim (seen in game code: vehicle_pad_update).
     * Release between presses and let the game finish the trip. */
    const int on_pad = entrance && GREF(gaddr, mind.hero + HERO_GROUND) == go.entrance;

    /* An attack must not compete with the press. */
    if (on_pad) {
        mind.fire = 0;
        mind.wrench = 0;

        /* A hit may have interrupted the previous attempt. */
        if (mind.tick >= go.enter_again
            && GREF(int16_t, mind.hero + HERO_AIR_FRAMES) < PAD_AIR_FRAMES) {
            mind.use = 1;
            go.enter_again = mind.tick + ENTRY_EVERY;
        }
    }

    /* A leap carries the hero by itself. A hop onto a base pad still needs steering. */
    if (!entrance && fabsf(mind.at[2] - pad[2]) > 1.5f) {
        go.stuck_since = mind.tick;
        return;
    }

    /* Keep moving towards the middle even after a press at the rim. */
    if (away > PAD_NEAR) {
        mind.move[0] = x / away;
        mind.move[1] = y / away;

        /* Hop over a raised rim with three quarters of a second of running left. */
        if (entrance && !on_pad && away < 0.75f * WALK_SPEED && pad[2] - mind.at[2] > PAD_NEAR) {
            mind.jump = 1;
        }

        return;
    }

    /* Standing over the pad is not enough. Try to land on it if the floor took the contact. */
    if (entrance) {
        mind.jump = !on_pad && mind.tick - go.pad_since == STUCK_TICKS;
        return;
    }

    /* Jump, or press the teleporter's button, again and again until it takes. */
    if (step == MP_NAV_LEAP) {
        mind.jump = 1;
        mind.leap = 1;
    } else if (!teleporting()) {
        /* A press at the end of the trip would count on the other teleporter and lead back. */
        mind.use = mind.tick % PAD_EVERY < CRANK_PRESS;
    }
}

/* ---- The way ---- */

/* Notices that the feet get nowhere: first a jump, then another way. */
static void watch_feet(void) {
    /* The bot moved, so it is not stuck. */
    if (mind_distance(mind.at, go.stuck_at) > STUCK_LENGTH) {
        memcpy(go.stuck_at, mind.at, sizeof go.stuck_at);
        go.stuck_since = mind.tick;
        go.stuck = 0;
        return;
    }

    /* A short stop is normal. */
    if (mind.tick - go.stuck_since < STUCK_TICKS) {
        return;
    }

    go.stuck_since = mind.tick;
    go.stuck++;
    mind.jump = !mind.climb && !mind.held_fast;

    /* The jump did not help: this place is no way. */
    if (go.stuck >= 2 && go.at < go.length) {
        mp_nav_avoid(go.way[go.at].at, 1.0f);
        go.length = 0;
    }

    /* Nothing helps: another task. */
    if (go.stuck >= 5) {
        go.lost = 1;
        mind.task_until = 0;
        go.stuck = 0;
    }
}

/* Notices a bot that runs to and fro before what it cannot pass. */
static void watch_circles(void) {
    /* Most fights explain a stop. A raider shooting on the run still needs to make progress. */
    if (mind_distance(mind.at, go.circle_at) > CIRCLE_LENGTH
        || (mind.look_tense && !mind_raids_core())) {
        memcpy(go.circle_at, mind.at, sizeof go.circle_at);
        go.circle_since = mind.tick;
        return;
    }

    /* Enough time passed to tell a walk from a circle. */
    if (mind.tick - go.circle_since < CIRCLE_SECONDS * MIND_SECOND || go.at >= go.length) {
        return;
    }

    mp_nav_avoid(go.way[go.at].at, CIRCLE_RADIUS);
    go.circle_since = mind.tick;
    go.length = 0;
}

/* Returns 1 when the bot wears the Charge Boots. */
static int has_boots(void) {
    return GREF(int32_t, mind.hero + HERO_BOOTS) == BOOTS;
}

int mind_dashes(void) {
    return has_boots() && mind.traits->boots > DASH_SKILL
           && (mind.task == TASK_CARRY || mind_commits());
}

/* Returns 1 while running for the other flag or carrying it back. */
static int flag_run(void) {
    return mind.mode == MODE_CTF && (mind.route.raid || mind.carrying);
}

/* Starts the Charge Boots on a long straight piece of the way, as good players cross a map. */
static void use_boots(void) {
    /* A short straight on the crossing is enough to break contact. */
    const int running = flag_run();
    const int points = running || mind_dashes() ? DASH_POINTS : BOOTS_POINTS;
    float place[3];

    /* Aiming takes the eyes off the route. */
    if (mind.tick < go.boots_at || !has_boots() || mind.look_tense) {
        return;
    }

    memcpy(place, mind.at, sizeof place);

    /* The boots run where the body looks, and past no corner. */
    for (int i = go.at; i < go.at + points; i++) {
        /* A jump or slope ahead would end the charge badly. */
        if (i >= go.length || go.way[i].step != MP_NAV_WALK
            || fabsf(go.way[i].at[2] - place[2]) > BOOTS_SLOPE) {
            return;
        }

        memcpy(place, go.way[i].at, sizeof place);
        const float x = place[0] - mind.at[0], y = place[1] - mind.at[1];

        /* A grid point beside the runner can make a straight path look
         * like a bend. Allow one unit of lateral error on intermediate steps. */
        if (running && i + 1 < go.at + points) {
            /* Reject a turn back or a step outside the straight strip. */
            if (x * cosf(mind.yaw) + y * sinf(mind.yaw) <= 0
                || fabsf(y * cosf(mind.yaw) - x * sinf(mind.yaw)) > 1) {
                return;
            }
        } else if (fabsf(mind_wrap(atan2f(y, x) - mind.yaw)) > BOOTS_ANGLE) {
            /* The end of a dash must be straight ahead. */
            return;
        }
    }

    go.boots_at = mind.tick + mind_ticks(1.2f, 2.0f);
    mind.charge = mind_chance() < mind.traits->boots;

    /* Keep both taps on the ground when a combat hop is due too. */
    if (running && mind.charge) {
        mind.jump = 0;
    }
}

/* Finds the way to a place when it is due, and passes the points the bot has reached. */
static void follow_way(const float place[3]) {
    const int core = place == mind.goal && mind.task == TASK_CORE && mind.object
                     && GREF(uint16_t, mind.object + MOBY_CLASS) == BASE_GENERATOR;
    /* Another bot's graph can arrive mid-walk. Retry a short way to the wrong floor soon,
     * but give a long way cut at MP_NAV_POINTS its usual time. */
    const int wrong_floor = core && go.length > 0 && go.length < MP_NAV_POINTS
                            && fabsf(go.way[go.length - 1].at[2] - place[2]) > WAY_MISSES;
    /* After a push or charge, find a way from here instead of running back up the ramp. */
    const int pushed = core && go.at < go.length && go.way[go.at].step == MP_NAV_WALK
                       && mind_distance(mind.at, go.way[go.at].at) > WAY_MISSES;

    /* A new way for a new place, and now and then, as the map grows. The bots of one machine search
     * at different ticks. */
    const int old =
        mind_distance(go.to, place) > 3.0f || go.at >= go.length || mind.tick - go.made > WAY_KEPT;

    /* Keep twelve ticks between searches unless the bot starts or leaves a raid.
     * An errand must never follow the old way into the base. */
    if (core != mind.route.core || ((old || wrong_floor || pushed) && mind.tick - go.made > 12)) {
        offer_pads();
        mind.route.core = core;
        const struct mp_nav_route* route = place == mind.goal ? &mind.route : NULL;

        go.length = mp_nav_way(mind.at, place, go.way, route, 0);
        go.nowhere = mp_nav_grown() && go.length == 0;
        go.at = 0;
        go.made = mind.tick;
        memcpy(go.to, place, sizeof go.to);

        /* A whole way that ends elsewhere: the place is on no floor one can walk to. */
        go.lost = mp_nav_grown() && go.length > 0 && go.length < MP_NAV_POINTS
                  && mind_distance(go.way[go.length - 1].at, place) > WAY_MISSES;
    }

    /* A leap ends somewhere around its place. */
    if (go.at < go.length && go.way[go.at].step == MP_NAV_LEAP
        && mind_distance(go.way[go.at].at, mind.at) < LEAP_RING) {
        go.at++;
    }

    /* A point is passed when it is near, or when the next one is nearer than it is. */
    while (go.at < go.length) {
        const float* p = go.way[go.at].at;
        const float left = hypotf(p[0] - mind.at[0], p[1] - mind.at[1]);

        /* This point is not reached yet. */
        if (left > 1.1f || p[2] - mind.at[2] > 1.2f) {
            break;
        }

        go.at++;
    }
}

int mind_walk(const float place[3], float near_enough) {
    const float away = hypotf(place[0] - mind.at[0], place[1] - mind.at[1]);

    /* The bot is there. */
    if (away < near_enough && fabsf(place[2] - mind.at[2]) < 3.0f) {
        go.length = 0;
        go.stuck_since = mind.tick;
        go.circle_since = mind.tick;
        return 1;
    }

    /* It is under or over the bot, and no way led to its floor. */
    if (away < near_enough && go.length == 0) {
        go.lost = 1;
    }

    follow_way(place);

    /* The place is on top of a wall that has no way up: whoever runs on only runs into the wall. */
    if (go.nowhere && go.at >= go.length && place[2] - mind.at[2] > OVER_WALL) {
        go.lost = 1;
        go.stuck_since = mind.tick;
        go.circle_since = mind.tick;
        return 0;
    }

    const float* next = go.at < go.length ? go.way[go.at].at : place;
    const float x = next[0] - mind.at[0], y = next[1] - mind.at[1];
    const float length = fmaxf(0.01f, hypotf(x, y));

    mind.move[0] = x / length;
    mind.move[1] = y / length;

    /* The next step is a pad, which has its own way to be used. */
    if (go.at < go.length && go.way[go.at].step >= MP_NAV_LEAP) {
        mind.move[0] = 0;
        mind.move[1] = 0;
        use_pad(go.way[go.at].pad, go.way[go.at].step, 0);
        watch_circles();
        return 0;
    }

    go.pad_since = 0;

    /* The foot of a ledge, or the edge of a gap. */
    if (go.at < go.length && go.way[go.at].step == MP_NAV_JUMP && length < JUMP_REACH) {
        mind.jump = 1;
        mind.leap = 1;
    }

    /* Magneboots walk up a wall by themselves, as long as the stick points at it. */
    mind.climb = go.at < go.length && go.way[go.at].step == MP_NAV_CLIMB;

    use_boots();
    watch_feet();
    watch_circles();

    return 0;
}

/* Looks along the way, with a glance to the side or back now and then. */
static void look_ahead(void) {
    const int far = go.at + 4 < go.length ? go.at + 4 : go.length - 1;

    /* A foe that is watched has the eyes. */
    if (mind.look_tense) {
        return;
    }

    const int running = flag_run();

    /* Keep a runner facing the route for a charge. */
    if (!running && mind.tick > go.glance_at) {
        go.glance = (mind_chance() - 0.5f) * 1.4f * (float)M_PI;
        go.glance_until = mind.tick + mind_ticks(0.3f, 0.8f);
        go.glance_at = go.glance_until + mind_ticks(2, 6);
    }

    float angle = atan2f(mind.move[1], mind.move[0]);
    float down = 0;

    /* The view goes along the way, not to its next point. */
    if (far >= 0 && go.at < go.length) {
        const float* p = go.way[far].at;

        angle = atan2f(p[1] - mind.at[1], p[0] - mind.at[0]);
        down = p[2] - mind.at[2];
    }

    /* The glance goes on for a moment. */
    if (!running && mind.tick < go.glance_until) {
        angle += go.glance;
        down = 0;
    }

    mind.look[0] = mind.at[0] + cosf(angle) * 12.0f;
    mind.look[1] = mind.at[1] + sinf(angle) * 12.0f;
    mind.look[2] = mind.at[2] + MIND_EYES + fmaxf(-4.0f, fminf(4.0f, down));
}

/* ---- The task ---- */

/* Sets the task for the next `least` to `most` seconds. */
static void set_task(
    enum mind_task task, gaddr object, const float place[3], float least, float most
) {
    /* A new post needs a new patrol point, especially when the flag moves. */
    if ((task == TASK_GUARD || task == TASK_CORE)
        && (mind.object != object || mind_distance(mind.goal, place) > 1)) {
        go.post_until = 0;
    }

    mind.route.raid = 0;
    mind.task = task;
    mind.object = object;
    memcpy(mind.goal, place, sizeof mind.goal);
    mind.task_until = mind.tick + mind_ticks(least, most);
}

/* Returns what the friends nearer to `place` than the bot weigh. */
static float friends_there(const float place[3]) {
    const float away = mind_distance(mind.at, place);
    float cost = 0;

    /* Each friend near that place makes it less needed. */
    for (int i = 0; i < MIND_SLOTS; i++) {
        const struct mind_foe* f = &mind.foes[i];

        /* This one is alive and near. */
        if (f->hero != 0 && f->friend_of && f->alive
            && mind_distance(f->trail[mind.tick % MIND_TRAIL], place) < away) {
            cost += FRIEND_COST;
        }
    }

    return cost;
}

/* Returns the owner of node `moby`, or -1 for nobody. */
static int node_owner(gaddr moby) {
    const gaddr teams = GREF(gaddr, rac3_mp_wide_mode() + MATCH_TEAMS);
    const int node = GREF(int32_t, variables(moby) + NODE_INDEX);

    return teams != 0 && node >= 0 && node < NODES
               ? GREF(int32_t, teams + TEAMS_OWNERS + 4u * (unsigned)node)
               : -1;
}

/* Returns the crank of node `moby`, or 0. */
static gaddr node_crank(gaddr moby) {
    const int index = GREF(int32_t, variables(moby) + NODE_CRANK);

    return index >= 0 ? mp_map_moby(openrac_game_loaded_overlay(), (unsigned)index, 0) : 0;
}

static gaddr base_light(int team) {
    const gaddr teams = GREF(gaddr, rac3_mp_wide_mode() + MATCH_TEAMS);

    /* Both bases use the same table, whichever colour starts here. */
    for (unsigned i = 0; teams && i < BASES; i++) {
        const int index = GREF(int32_t, teams + TEAMS_BASE + 4 * i);

        /* Only a placed base has a moby. */
        if (index >= 0 && GREF(int32_t, teams + TEAMS_BASE_TEAM + 4 * i) == team) {
            const gaddr light = mp_map_moby(openrac_game_loaded_overlay(), (unsigned)index, 0);

            /* A custom map may leave a slot empty. */
            if (light && variables(light) && GREF(uint16_t, light + MOBY_CLASS) == BASE_LIGHT) {
                return light;
            }
        }
    }

    return 0;
}

/* Checks both the health and the replicated destruction event (seen in game code:
 * base_core_think, base_core_net_event). */
static int live_generator(gaddr core) {
    const int destroyed = 2;

    return core && variables(core) && GREF(uint8_t, core + MOBY_STATE) != destroyed
           && GREF(float, variables(core) + CORE_HEALTH) > 0;
}

/* Returns the live generator behind an open gate (seen in game code: mp_node_send_events). */
static gaddr generator(gaddr light) {
    /* The structure group must fall first. */
    if (!light || !GREF(int32_t, variables(light) + CORE_OPEN)) {
        return 0;
    }

    const int index = GREF(int32_t, variables(light) + BASE_CORE_INDEX);

    /* A base without a generator offers no target. */
    if (index < 0) {
        return 0;
    }

    const gaddr core = mp_map_moby(openrac_game_loaded_overlay(), (unsigned)index, BASE_GENERATOR);

    /* The gate stays open after destruction. */
    return live_generator(core) ? core : 0;
}

/* Keep pairs and trios together by assigning the last slots to home defence. */
static int raiders(void) {
    return mind.team_size - (mind.team_size + 1) / ROLE_GROUP;
}

/* Siege keeps a second bot on defence, then one more for every four. */
static int defender(void) {
    /* Keep the last quarter at home in CTF, starting with teams of three. */
    if (mind.mode == MODE_CTF) {
        return mind.team_size > 0 && mind.rank >= raiders();
    }

    return mind.team_size > 1 && mind.rank % ROLE_GROUP == 1;
}

/* Reacts to a falling home bar. The same loss is visible to the team on its HUD. */
static int defend_base(void) {
    const gaddr home = base_light(mind.team);

    /* One bot can fall back between attacks. Larger teams keep the attackers moving. */
    if (!home || (mind.team_size > 1 && !defender())) {
        return 0;
    }

    const unsigned index = GREF(uint32_t, variables(home) + CORE_TEAM);

    /* A light still starting has no bar to follow. */
    if (index >= BASES) {
        return 0;
    }

    const gaddr teams = GREF(gaddr, rac3_mp_wide_mode() + MATCH_TEAMS);
    const float strength = GREF(float, teams + BASE_STRENGTH + index * sizeof(float));

    /* Give reinforcements time to reach the base. */
    if (strength < go.strength) {
        go.defend_until = mind.tick + mind_ticks(12, 18);
    }

    go.strength = strength;

    /* In quiet periods the guards can take or hold nodes. */
    if (mind.tick >= go.defend_until) {
        return 0;
    }

    float place[3];

    mind_read_place(home + MOBY_POSITION, place);
    set_task(TASK_GUARD, home, place, 1, 2);

    return 1;
}

/* Stays at a node of its team for a while, or returns 0. */
static int guard_node(gaddr node) {
    float place[3];

    /* A careful bot does this: a team that leaves all its nodes loses them. */
    if (node == 0 || (!defender() && mind.daring >= 0.3f) || mind.tick <= go.guard_again) {
        return 0;
    }

    mind_read_place(node + MOBY_POSITION, place);

    /* One guard at a node is enough. */
    if (friends_there(place) >= FRIEND_COST) {
        return 0;
    }

    set_task(TASK_GUARD, node, place, 10, 20);
    go.guard_again = mind.task_until + mind_ticks(30, 60);

    return 1;
}

/* Returns the wheel of node `i` when the bot can take that node now, or 0. */
static gaddr free_crank(int i) {
    const gaddr crank = node_crank(go.nodes[i]);

    /* An occupied wheel is already being worked. */
    if (!crank || !variables(crank) || mind.tick < go.closed_until[i]) {
        return 0;
    }

    const int holder = GREF(int32_t, variables(crank) + CRANK_HOLDER);

    return node_owner(go.nodes[i]) != mind.team && (holder < 0 || holder == mind.slot) ? crank : 0;
}

/* Returns the node that wheel `crank` belongs to, or -1. */
static int node_of_crank(gaddr crank) {
    /* Each node knows its wheel. */
    for (int i = 0; i < go.node_count; i++) {
        /* This is its node. */
        if (node_crank(go.nodes[i]) == crank) {
            return i;
        }
    }

    return -1;
}

/* Leaves the node of the task's wheel alone for a while. */
static void close_node(void) {
    const int node = node_of_crank(mind.object);

    /* The wheel has a node on every map. */
    if (node >= 0) {
        go.closed_until[node] = mind.tick + mind_ticks(40, 80);
    }
}

/* Siege: the nearest node that is not the team's and has no friend nearer; then the base. */
static int think_siege(void) {
    float least = INFINITY, place[3];
    gaddr best = 0, own = 0;
    int ours = 0;

    /* Each node is a goal or a thing to guard. */
    for (int i = 0; i < go.node_count; i++) {
        const gaddr crank = free_crank(i);

        /* The bot's team has this one. */
        if (node_owner(go.nodes[i]) == mind.team) {
            ours++;
            /* Split guard posts in the same order as the capture routes. */
            if (!own || i == mind.rank % go.node_count) {
                own = go.nodes[i];
            }
            continue;
        }

        /* One without a wheel now, or that no way led to. */
        if (crank == 0) {
            continue;
        }

        mind_read_place(crank + MOBY_POSITION, place);

        /* Prefer a different opening node for each teammate, before anyone has moved. */
        const float detour = i == mind.rank % go.node_count ? 0 : NODE_DETOUR;
        const float cost = mind_distance(mind.at, place) * mind_whim(crank) + friends_there(place)
                           + detour + (crank == mind.object ? -20.0f : 0.0f);

        /* The cheapest one so far. */
        if (cost < least) {
            least = cost;
            best = crank;
        }
    }

    /* The node has its guard for now, and it is this bot. */
    if (guard_node(own)) {
        return 1;
    }

    const gaddr light = base_light(1 - mind.team);
    const gaddr core = generator(light);
    /* Attrition rewards holding nodes. Keep one raider advancing while the others capture. */
    const int raid = !defender() && (mind.rank == 0 || (!mind.variant && mind.daring > 0.6f));

    /* Without a node to hold, send a guard home while others work on the gate. */
    const gaddr home = !best && defender() && !own ? base_light(mind.team) : 0;

    if (home) {
        mind_read_place(home + MOBY_POSITION, place);
        set_task(TASK_GUARD, home, place, 3, 5);
        return 1;
    }

    /* With nodes disabled or unreachable the way to the base is still useful. */
    if (light && mind.tick >= go.base_again && (!best || (raid && ours * 2 >= go.node_count))) {
        /* On approach the ordinary sight and combat code picks off the visible turrets. */
        const gaddr target = core ? core : light;

        mind_read_place(target + MOBY_POSITION, place);
        set_task(TASK_CORE, target, place, 3, 5);
        return 1;
    }

    /* Every node is held, or none can be reached. */
    if (best == 0) {
        return 0;
    }

    mind_read_place(best + MOBY_POSITION, place);
    set_task(TASK_CRANK, best, place, 6, 12);

    return 1;
}

/* Secures a forward spawn first. After a loss the scout can try a side node with a ship pad. */
static int think_node(const float home[3], const float flag[3], int flank) {
    const float straight = mind_distance(mind.at, flag);
    const float crossing = mind_distance(home, flag);
    /* A side trip can cost at most half the distance between the flags. */
    float least = flank ? crossing / 2 : NODE_DETOUR, goal[3];
    gaddr best = 0;

    /* The one that costs the shortest detour. */
    for (int i = 0; i < go.node_count; i++) {
        const gaddr crank = free_crank(i);
        float place[3];

        /* It is the team's, or has no wheel now. */
        if (crank == 0) {
            continue;
        }

        mind_read_place(crank + MOBY_POSITION, place);

        const float detour = mind_distance(mind.at, place) + mind_distance(place, flag) - straight;

        float cost = detour * mind_whim(crank) + friends_there(place)
                     + (crank == mind.object ? -20.0f : 0.0f);

        /* Try a nearby pad on the friendly side of the map. */
        if (flank) {
            const float from_home = mind_distance(place, home);
            const float to_flag = mind_distance(place, flag);

            /* Skip the main road and nodes without a nearby ship pad. */
            if (from_home > to_flag || from_home + to_flag < crossing + NODE_DETOUR
                || !mind_near_ship_pad(place)) {
                continue;
            }

            cost = mind_distance(mind.at, place);
        }

        /* The best so far. */
        if (cost < least) {
            least = cost;
            best = crank;
            memcpy(goal, place, sizeof goal);
        }
    }

    /* None is worth it. */
    if (best == 0) {
        return 0;
    }

    set_task(TASK_CRANK, best, goal, 6, 12);

    return 1;
}

int mind_spawn_node(void) {
    float least = INFINITY, aim[3];
    int best = -1;

    find_objects();

    const gaddr target = mind.mode == MODE_CTF     ? go.flags[mind.team != 1]
                         : mind.mode == MODE_SIEGE ? base_light(1 - mind.team)
                                                   : 0;

    /* Send the next wave to the same forward spawn. Siege keeps its
     * original split between the bold and the careful. */
    const int guard = defender();
    go.regroup = mind.mode == MODE_CTF && !guard;

    /* Guards respawn at home even with a captured node. */
    if (!target || guard || (!go.regroup && mind.daring <= MIND_RAID)) {
        return -1;
    }

    mind_read_place(target + MOBY_POSITION, aim);

    /* The team's node nearest to the target. */
    for (int i = 0; i < go.node_count; i++) {
        float place[3];

        mind_read_place(go.nodes[i] + MOBY_POSITION, place);

        /* The nearest so far. */
        if (node_owner(go.nodes[i]) == mind.team && mind_distance(place, aim) < least) {
            least = mind_distance(place, aim);
            best = GREF(int32_t, variables(go.nodes[i]) + NODE_INDEX);
        }
    }

    return best;
}

/* A flag disappearing from the hand can also mean death or a return. Allow
 * one second for the scoreboard to confirm a capture before reporting a drop. */
void mind_flag_events(void) {
    if (mind.mode != MODE_CTF || (mind.team != 0 && mind.team != 1)) {
        return;
    }

    const gaddr mode = rac3_mp_wide_mode();
    const gaddr scores = mode ? GREF(gaddr, mode + MATCH_CAPTURES) : 0;
    const int count =
        scores ? GREF(int32_t, scores + CAPTURES_FIRST + 4u * (unsigned)mind.team) : -1;
    const int carrying = GREF(gaddr, mind.hero + HERO_FLAG) != 0;

    /* Score and ownership can arrive on different ticks. */
    if (mind.carrying && !carrying) {
        mind.dropped = mind.tick;
    }

    const int scored = mind.captures >= 0 && count > mind.captures;

    if (mind.dropped && (scored || carrying || mind.tick - mind.dropped >= MIND_SECOND)) {
        rac3_mp_log(
            "[info] rac3: bot %d flag %s team=%d captures=%d\n",
            mp_bot_number() + 1,
            scored ? "captured" : "dropped",
            mind.team,
            count
        );
        mind.dropped = 0;
    }

    /* Count a pickup once, including a pickup of a loose flag. */
    if (!mind.carrying && carrying) {
        mind.captures = count;
        rac3_mp_log(
            "[info] rac3: bot %d flag taken team=%d captures=%d\n",
            mp_bot_number() + 1,
            mind.team,
            count
        );
    }

    mind.carrying = carrying;
}

/* Returns 1 for a flag that no way led to a moment ago. */
static int flag_left(gaddr flag) {
    return flag == go.flag_left && mind.tick < go.flag_left_until;
}

/* Tests the same carrier and two-unit radius as flag_is_at_home, even beside the stand. */
static int flag_away(gaddr flag, float home[3], float lies[3]) {
    mind_read_place(variables(flag) + FLAG_HOME, home);
    mind_read_place(flag + MOBY_POSITION, lies);

    return GREF(int32_t, variables(flag) + FLAG_CARRIER) >= 0
           || mind_distance(home, lies) >= FLAG_RADIUS;
}

/* Returns the captured post nearest home, outside the scoring area. */
static gaddr held_node(const float home[3]) {
    float least = INFINITY;
    gaddr best = 0;

    /* A guard can meet an escort here, and a carrier can wait here. */
    for (int i = 0; i < go.node_count; i++) {
        float place[3];

        mind_read_place(go.nodes[i] + MOBY_POSITION, place);
        const float away = mind_distance(home, place);

        /* Leave twenty units for the patrol and the scoring area. */
        if (away > 20 && away < least && node_owner(go.nodes[i]) == mind.team) {
            least = away;
            best = go.nodes[i];
        }
    }

    return best;
}

/* Chooses between carrying, recovering, stealing and guarding the flag. */
static int think_flags(void) {
    const gaddr own = go.flags[mind.team == 1], other = go.flags[mind.team != 1];
    float place[3];

    /* The mode has no flags yet. */
    if (own == 0 || other == 0) {
        return 0;
    }

    const int thief = GREF(int32_t, variables(own) + FLAG_CARRIER);

    float home[3], lies[3];

    const int away = flag_away(own, home, lies);

    /* Hold away from the scoring point until the team brings its own flag back. */
    if (GREF(gaddr, mind.hero + HERO_FLAG) != 0) {
        go.waiting = away;

        /* A loose home flag can be returned on the way. */
        if (away && thief < 0) {
            set_task(TASK_FETCH, own, lies, 1, 2);
        } else if (away) {
            /* Get out of the enemy base during a double theft. Wait with the
             * team at a captured post, with no scoring attempt while away. */
            const gaddr post = held_node(home);

            /* With no captured node the carrier stays near its current position. */
            if (post) {
                mind_read_place(post + MOBY_POSITION, place);
                set_task(TASK_GUARD, other, place, 1, 2);
            } else {
                set_task(TASK_GUARD, other, mind.at, 1, 2);
            }
        } else {
            set_task(TASK_CARRY, other, home, 1, 2);
        }

        return 1;
    }

    const int escort = GREF(int32_t, variables(other) + FLAG_CARRIER) >= 0;

    /* During a double theft send the scout after the thief too. Leave the
     * other raiders to protect the friendly carrier. */
    const int recover = defender() || mind.team_size <= 1 || (escort && mind.rank == 0);

    /* Leave a loose flag to the nearest teammate unless recovery is this bot's job. */
    if (away && !flag_left(own) && (recover || (thief < 0 && friends_there(lies) < FRIEND_COST))) {
        mind_read_place(variables(other) + FLAG_HOME, place);

        /* A second guard can cut off a thief. The first always pursues,
         * even when neither carrier can score. */
        if (thief >= 0 && mind.rank > raiders()
            && mind_distance(mind.at, place) < mind_distance(lies, place)) {
            set_task(TASK_GUARD, own, place, 1, 2);
            return 1;
        }

        set_task(TASK_FETCH, own, lies, 1, 2);
        return 1;
    }

    mind_read_place(other + MOBY_POSITION, place);

    /* One guard moves out to meet the carrier when the home flag is safe. */
    const int cover = mind.rank == raiders() && !away;

    /* Meet the carrier on the way home. */
    if ((!defender() || cover) && escort) {
        set_task(TASK_GUARD, other, place, 1, 1);
        return 1;
    }

    /* Patrol the approach to the stand at a friendly node on this half
     * of the map. Additional guards stay at home. */
    if (defender()) {
        const gaddr post = cover ? held_node(home) : 0;

        /* The nearest post may still be too far from the stand to cover it. */
        if (post) {
            float at[3];

            mind_read_place(post + MOBY_POSITION, at);

            /* Stay between the crossing and home. */
            if (mind_distance(at, home) < mind_distance(at, place)) {
                set_task(TASK_GUARD, post, at, 1, 2);
                return 1;
            }
        }

        set_task(TASK_GUARD, own, home, 1, 2);
        return 1;
    }

    /* The careful ones stay at home for a while, but nobody turns back halfway for it. */
    if (mind.team_size == 0 && mind.daring < 0.35f && mind.tick > go.guard_again
        && friends_there(home) < FRIEND_COST
        && mind_distance(mind.at, home) < 0.5f * mind_distance(mind.at, place)) {
        set_task(TASK_GUARD, own, home, 10, 25);
        go.guard_again = mind.task_until + mind_ticks(30, 60);
        return 1;
    }

    /* Leave a pair on the flag run when the scout tries the flank.
     * A loose enemy flag takes priority over either node. */
    if (mind.rank == 0 && !mind_commits() && !away) {
        float stand[3], loose[3];
        const int flank = held_node(home) != 0;
        const int retry = raiders() >= 3 && mind.fallen[mind.slot].tick;

        /* Once the team has a spawn, try the side road only after a loss. */
        if ((!flank || retry) && !flag_away(other, stand, loose)
            && think_node(home, place, flank)) {
            return 1;
        }
    }

    /* It lies where no way leads. */
    if (flag_left(other)) {
        return 0;
    }

    set_task(TASK_FETCH, other, place, 1, 3);

    /* Split the attackers into pairs and trios. On a full team three groups
     * approach from different sides. A lone attacker takes the short road. */
    const int count = raiders();
    const int groups = (count + 2) / 3;
    const int group = count ? mind.rank * groups / count : 0;

    /* Both first groups keep right to pass each other even with one trio per side. */
    mind.route.raid = 1;
    mind.route.flank = 0;

    /* The second group keeps left. Solos and later groups take the middle. */
    if (count >= 2 && group < 2) {
        mind.route.flank = group == 0 ? -1 : 1;
    }

    memcpy(mind.route.home, home, sizeof home);

    return 1;
}

/* Returns how many of its weapons have ammunition. */
static int weapons_loaded(void) {
    return __builtin_popcount(mind.ammo & WEAPON_BITS);
}

/* Returns how far the bot would walk for `thing`, 0 for one it does not want. */
static float thing_worth(gaddr thing) {
    const int kind = GREF(uint16_t, thing + MOBY_CLASS);
    const int state = GREF(uint8_t, thing + MOBY_STATE);
    const float hurt = 1.0f - mind.health / FULL_HEALTH;
    const int armed = weapons_loaded();
    const float poor = armed < 3 ? 1.0f : 0.3f;

    /* A pack gives health and ammo. */
    if (kind == PACK_CLASS) {
        return state < PACK_TAKEN ? 30.0f : 0;
    }

    /* Ammo is worth more when there is little of it. */
    if (is_ammo(kind)) {
        return state != AMMO_TAKEN ? 40.0f * poor : 0;
    }

    /* A box is there while it is closed or open. */
    if (state != BOX_CLOSED && state != BOX_OPEN) {
        return 0;
    }

    /* Good players heal before the next fight, not after it. */
    if (kind == HEALTH_CLASS) {
        return hurt > 1 - RAID_HEALTH ? HEALTH_WORTH * fminf(1.0f, HEALTH_HASTE * hurt) : 0;
    }

    /* One pair of boots is enough. */
    if (kind == BOOTS_CLASS) {
        return has_boots() ? 0 : 60.0f;
    }

    const int item = GREF(int32_t, variables(thing) + BOX_ITEM);

    /* A weapon it has not. */
    return item > 0 && item < WEAPONS && !(mind.ammo & (1u << item))
               ? (armed < 2 ? FIRST_WEAPON_WORTH : 80.0f * poor)
               : 0;
}

/* Returns 1 for one of the last things it went for. */
static int given_up(gaddr thing) {
    /* A thing no way leads to is left alone for a while. */
    for (int i = 0; i < GIVEN_UP; i++) {
        /* It is on the list. */
        if (go.given_up[i] == thing) {
            return 1;
        }
    }

    return 0;
}

/* Returns how much the turrets of others around `place` make it worse. */
static float guards_there(const float place[3]) {
    float cost = 0;

    /* A Ranger walks away, so only what stands there counts. */
    for (int i = 0; i < mind.turret_count; i++) {
        float turret[3];

        mind_turret_place(mind.turrets[i], turret);

        /* It would shoot at whoever comes for the thing. */
        if (mind_distance(turret, place) < GUARD_LENGTH && !mind_turret_walks(mind.turrets[i])
            && mind_turret_hostile(mind.turrets[i])) {
            cost += GUARD_COST;
        }
    }

    return cost;
}

/* Returns what the way to a thing at `place` costs. In Capture the Flag a thing on the way to the
 * flag is nearly free, and one behind the bot costs its way back too. */
static float way_cost(const float place[3]) {
    const float away = mind_distance(mind.at, place);
    const gaddr flag = go.flags[mind.team != 1];
    float aim[3];

    /* Without a flag to fetch only the thing itself counts. */
    if (mind.mode != MODE_CTF || flag == 0) {
        return away;
    }

    mind_read_place(flag + MOBY_POSITION, aim);

    return ON_THE_WAY * away
           + (1 - ON_THE_WAY) * (away + mind_distance(place, aim) - mind_distance(mind.at, aim));
}

/* Covers the last sixty units to the core and the approach to a pad far above it. */
static int near_base(const float core[3]) {
    /* An exposed generator can have no entrance at all. */
    if (mind_distance(mind.at, core) <= COMMIT_LENGTH) {
        return 1;
    }

    /* Only a known entrance extends the run beyond that distance. */
    if (!go.entrance) {
        return 0;
    }

    float pad[3];

    mind_read_place(go.entrance + MOBY_POSITION, pad);

    return mind_distance(mind.at, pad) < kRaidSeconds * WALK_SPEED;
}

int mind_raids_core(void) {
    /* A closed gate also uses TASK_CORE. Its guns still need a fight. */
    return mind.mode == MODE_SIEGE && mind.task == TASK_CORE && mind.object && !defender()
           && GREF(uint16_t, mind.object + MOBY_CLASS) == BASE_GENERATOR
           && (GREF(uint8_t, mind.hero + kHeroInBase) || near_base(mind.goal));
}

int mind_commits(void) {
    const gaddr flag = go.flags[mind.team != 1];
    float place[3];

    /* Only a bold one, and only where there is a flag to take. */
    if (mind.mode != MODE_CTF || flag == 0 || mind.daring <= MIND_RAID) {
        return 0;
    }

    mind_read_place(flag + MOBY_POSITION, place);

    return mind_distance(mind.at, place) < COMMIT_LENGTH;
}

/* Goes for a weapon, ammunition or health that is worth the way. A raid only takes supplies
 * that bring the bot closer to the open base. */
static int think_things(int healing, const float core[3]) {
    float most = 0, best[3];
    gaddr found = 0;

    const int commits = mind.route.raid || mind_commits();

    /* The other team's base is no place to shop. */
    if (commits && mind.health >= RAID_HEALTH * FULL_HEALTH) {
        return 0;
    }

    /* The best thing is worth much and lies near. */
    for (int i = 0; i < go.thing_count; i++) {
        float place[3];

        /* One that could not be reached is left for a while. */
        if (given_up(go.things[i])) {
            continue;
        }

        /* A hurt raider only looks for health: the guns of the base need a whole life. */
        const int kind = GREF(uint16_t, go.things[i] + MOBY_CLASS);

        /* A retreat must not turn into a detour for ammunition. */
        if ((commits || healing) && kind != HEALTH_CLASS && kind != PACK_CLASS) {
            continue;
        }

        mind_read_place(go.things[i] + MOBY_POSITION, place);

        /* Leave anything behind the raider for the next wave. */
        if (core && mind_distance(place, core) >= mind_distance(mind.at, core)) {
            continue;
        }

        /* Leave together. Only stop to gear up within two seconds of the group. */
        if (mind.mode == MODE_CTF && !healing && mind_distance(mind.at, place) > 2 * WALK_SPEED) {
            continue;
        }

        /* A way up or down is longer than it looks. */
        const float worth = thing_worth(go.things[i]);

        /* Whoever has the first gun only takes what is near, whatever it likes. */
        const float whim = mind_whim(go.things[i]);

        const float left = worth * (worth == FIRST_WEAPON_WORTH ? 0.75f + 0.25f * whim : whim)
                           - way_cost(place) - 2.0f * fabsf(place[2] - mind.at[2])
                           - 0.3f * friends_there(place) - guards_there(place);

        /* The best so far. */
        if (left > most) {
            most = left;
            found = go.things[i];
            memcpy(best, place, sizeof best);
        }
    }

    /* Nothing is worth the way. */
    if (found == 0) {
        return 0;
    }

    /* Time enough to get there, by a way that is longer than the straight line. */
    const float walk = mind_distance(mind.at, best) / WALK_SPEED;

    set_task(TASK_FETCH, found, best, 6 + 1.5f * walk, 8 + 2.0f * walk);
    go.given_up[go.given_next++ % GIVEN_UP] = found;

    return 1;
}

void mind_flee(const float from[3]) {
    const float x = mind.at[0] - from[0], y = mind.at[1] - from[1];
    const float length = fmaxf(0.1f, hypotf(x, y));
    const float turn = (mind_chance() - 0.5f) * 1.6f;
    const float ahead = cosf(turn) * FLEE_FAR / length, side = sinf(turn) * FLEE_FAR / length;

    const float to[3] =
        {mind.at[0] + x * ahead - y * side, mind.at[1] + y * ahead + x * side, mind.at[2]};

    /* Health on the way is the better place. */
    if (think_things(1, NULL)) {
        return;
    }

    set_task(TASK_ROAM, 0, to, 3, 5);
}

/* Reads the radar and the map as a player does: about where the nearest foe is. Returns 0 when no
 * foe lives. */
static int radar(float out[3]) {
    float least = INFINITY;

    /* The nearest foe. */
    for (int i = 0; i < MIND_SLOTS; i++) {
        const struct mind_foe* f = &mind.foes[i];

        /* Friends and dead foes do not count. */
        if (f->hero == 0 || f->friend_of || !f->alive) {
            continue;
        }

        const float* now = f->trail[mind.tick % MIND_TRAIL];
        const float away = mind_distance(mind.at, now);

        /* The nearest so far. */
        if (away < least) {
            least = away;
            memcpy(out, now, 3 * sizeof *out);
        }
    }

    /* A blip is a side to go to, not a place to aim at. */
    out[0] += (mind_chance() - 0.5f) * 2.0f * RADAR_ERROR;
    out[1] += (mind_chance() - 0.5f) * 2.0f * RADAR_ERROR;

    return least < INFINITY;
}

/* Chooses what to do next. */
static void think(void) {
    /* Objects do not move, so they are looked up rarely. */
    if (mind.tick - go.looked > OBJECTS_EVERY || go.looked == 0) {
        find_objects();
        watch_ground();
    }

    const int carries = GREF(gaddr, mind.hero + HERO_FLAG) != 0;

    /* A flag in the hand comes first, then things to pick up, then the goal of the mode. */
    if ((carries && think_flags()) || think_things(mind.health < FULL_HEALTH * 0.3f, NULL)
        || (mind.mode == MODE_CTF && think_flags()) || (mind.mode == MODE_SIEGE && think_siege())) {
        return;
    }

    float place[3];

    /* A player looks at the radar and goes where the foes are. */
    if (mind.tick >= go.radar_again && mind_chance() < RADAR_CHANCE && radar(place)) {
        set_task(TASK_ROAM, 0, place, 5, 10);
        return;
    }

    /* Deathmatch, or nothing else to do: any place of the map, the nearest foe's side of it when
     * one is remembered. */
    if (mp_nav_random((unsigned)(mind_chance() * 1e6f), place)) {
        set_task(TASK_ROAM, 0, place, 8, 20);
    }
}

/* ---- What a task does ---- */

/* Returns 1 when the bot has the wheel `crank`. */
static int has_wheel(gaddr crank) {
    const gaddr vars = crank != 0 ? variables(crank) : 0;

    return vars != 0 && GREF(int32_t, vars + CRANK_HOLDER) == mind.slot;
}

/* Takes a health box or a fallen player's pack before the last run. */
static int raid_health(const float core[3]) {
    /* Give a box time to open and give its health. A pack can disappear in one tick. */
    if (mind.task == TASK_FETCH && mind.object && mind.tick < mind.task_until) {
        const int kind = GREF(uint16_t, mind.object + MOBY_CLASS);

        /* Keep walking until the pickup, a failed route or the usual time limit. */
        if (kind == HEALTH_CLASS || (kind == PACK_CLASS && thing_worth(mind.object) > 0)) {
            return 1;
        }
    }

    /* A player may have dropped a pack since the last search. */
    if (mind.tick - go.looked > OBJECTS_EVERY) {
        find_objects();
    }

    return think_things(1, core);
}

int mind_choose_raid(int nearby) {
    /* Keep home guards and the delay after a failed approach. */
    if (mind.mode != MODE_SIEGE || defender() || mind.tick < go.base_again) {
        return 0;
    }

    /* Finish the turn in hand. */
    if (mind.task == TASK_CRANK && has_wheel(mind.object)) {
        return 0;
    }

    const gaddr core = generator(base_light(1 - mind.team));

    if (!core) {
        return 0;
    }

    const int underway = mind.task == TASK_CORE && mind.object == core;
    const int heal = !nearby && mind.health < RAID_HEALTH * FULL_HEALTH;

    /* Only a planning tick can interrupt the approach for health. */
    if (underway && !heal) {
        return 1;
    }

    /* An already open base can take priority before the first ordinary task scans the pads. */
    if (!go.looked) {
        find_objects();
    }

    /* A bot on another errand may have last checked the pads before the gate opened. */
    if (!go.entrance && go.pad_count) {
        offer_pads();
    }

    float place[3];

    mind_read_place(core + MOBY_POSITION, place);

    const int close = near_base(place);

    /* Distant objectives still wait for the planning tick. */
    if (nearby && !close) {
        return 0;
    }

    /* Without health on the way, press on. Never turn back under the guns. */
    if ((heal && !close && raid_health(place)) || underway) {
        return 1;
    }

    /* A failed errand or a seat on the way to it must not cancel the new three to five
     * second assignment. */
    go.lost = 0;
    mind.ride.seat = 0;
    set_task(TASK_CORE, core, place, 3, 5);

    return 1;
}

/* Presses the wrench's button now and then: it takes the wrench out, takes a wheel, and lets go of
 * one (seen in game code: crank_update). */
static void press_wrench(void) {
    mind.wrench = mind.tick % CRANK_EVERY < CRANK_PRESS;
}

/* Lets go of a wheel that is not the task's: the hero could not walk away from it. */
static void leave_wheel(void) {
    /* Only one of them can be in its hands. */
    for (int i = 0; i < go.node_count; i++) {
        const gaddr crank = node_crank(go.nodes[i]);

        /* It has this one, and something else to do. */
        if (has_wheel(crank) && (mind.task != TASK_CRANK || mind.object != crank)) {
            press_wrench();
        }
    }
}

/* Returns 1 when the wheel the bot holds has not come nearer to its team's end for a while. */
static int wheel_is_stuck(float progress) {
    /* Team 0 turns a wheel down to 0, the other one up to 1 (seen in game code: crank_net_event,
     * node_crank_poll). */
    const float left = mind.team == 0 ? progress : 1.0f - progress;
    const int again = mind.tick != go.wheel_at + 1;

    /* Another wheel, or a foe turned it back before the bot took it again. */
    if (mind.object != go.wheel || (again && left > go.wheel_left + CRANK_STEP)) {
        go.wheel = mind.object;
        go.wheel_left = left;
        go.wheel_idle = 0;
    }

    go.wheel_at = mind.tick;
    go.wheel_idle++;

    /* The wheel turns. */
    if (left < go.wheel_left - CRANK_STEP) {
        go.wheel_left = left;
        go.wheel_idle = 0;
    }

    return go.wheel_idle > CRANK_IDLE;
}

/* Takes a node: to the crank, the wrench out, a press, and the stick held while it turns. */
static void turn_crank(void) {
    const int held = has_wheel(mind.object);
    const int node = node_of_crank(mind.object);

    /* A wheel that does not turn is no use: another node is, or a fight. */
    if (held && wheel_is_stuck(GREF(float, variables(mind.object) + CRANK_PROGRESS))) {
        go.wheel = 0;
        close_node();
    }

    /* The bot gave this one up: it lets go, and the task is over. */
    if (node >= 0 && mind.tick < go.closed_until[node]) {
        mind.task_until = 0;

        /* The task ends with free hands. */
        if (held) {
            press_wrench();
            mind.task_until = mind.tick + MIND_SECOND;
        }

        return;
    }

    /* The team has the node, so its full wheel is not taken again. */
    if (node >= 0 && !held && node_owner(go.nodes[node]) == mind.team) {
        mind.task_until = 0;
        return;
    }

    /* The bot has it: any steady stick turns the wheel. */
    if (held) {
        mind.move[0] = cosf(mind.yaw);
        mind.move[1] = sinf(mind.yaw);
        mind.fire = 0;
        go.stuck_since = mind.tick;
        mind.task_until = mind.tick + MIND_SECOND;
        return;
    }

    /* The bot is still on its way to the wheel. */
    if (!mind_walk(mind.goal, CRANK_NEAR)) {
        return;
    }

    /* It has to face the wheel with the wrench in its hand, and no foe near. The first press takes
     * the wrench out, the next one takes the wheel. */
    memcpy(mind.look, mind.goal, sizeof mind.look);
    mind.look_tense = 1;
    mind.fire = 0;

    press_wrench();

    /* A small push turns the body to the wheel. */
    const float x = mind.goal[0] - mind.at[0], y = mind.goal[1] - mind.at[1];
    const float length = fmaxf(0.01f, hypotf(x, y));

    /* The wheel turns while the hero stands at it, so a small step keeps the hero there. */
    if (mind.tick % CRANK_EVERY > CRANK_EVERY - 8) {
        mind.move[0] = 0.5f * x / length;
        mind.move[1] = 0.5f * y / length;
    }
}

/* Stays around a place and looks where foes come from. */
static void guard(void) {
    /* A post is a few steps from the flag, another one every few seconds. */
    if (mind.tick > go.post_until) {
        const float angle = mind_chance() * 2.0f * (float)M_PI, far = 3.0f + 7.0f * mind_chance();

        go.post[0] = mind.goal[0] + cosf(angle) * far;
        go.post[1] = mind.goal[1] + sinf(angle) * far;
        go.post[2] = mind.goal[2];
        go.post_until = mind.tick + mind_ticks(3, 8);
    }

    /* A guard looks around. */
    if (mind_walk(go.post, 1.5f) && mind.tick > go.glance_at) {
        go.glance = mind_chance() * 2.0f * (float)M_PI;
        go.glance_at = mind.tick + mind_ticks(1, 3);
        mind.look[0] = mind.at[0] + cosf(go.glance) * 12.0f;
        mind.look[1] = mind.at[1] + sinf(go.glance) * 12.0f;
        mind.look[2] = mind.at[2] + MIND_EYES;
    }

    /* The flag's ways are mined, which only the better players think of. */
    if (mind.traits->cycle > 0) {
        mind_lay_mine();
    }
}

/* The pad event sets the base byte immediately. Only arrival clears the trip flag. */
static int in_base(void) {
    return GREF(uint8_t, mind.hero + kHeroInBase) && !GREF(int32_t, mind.hero + HERO_TELEPORTS);
}

/* Sends a raider inside the room back to the entrance it came through. */
static void leave_core(void) {
    mind.task_until = 0;
    go.core_since = 0;

    /* An interrupted entry needs no way out. */
    if (!go.entrance || !in_base()) {
        return;
    }

    float surface[3];

    /* Leave time for the walk back and the return press before trying another attack. */
    mind_read_place(go.entrance + MOBY_POSITION, surface);
    go.lost = 0;
    set_task(TASK_ROAM, 0, surface, CIRCLE_SECONDS, CIRCLE_SECONDS);
    go.base_again = mind.task_until;
}

/* Runs straight onto the pad over the last few clear steps, even after a push. */
static int enter_base(const float eyes[3]) {
    /* A trip already under way needs no more presses or surface waypoints. */
    if (teleporting()) {
        go.length = 0;
        go.pad_since = 0;
        return 1;
    }

    /* A hit can leave the hero upstairs with the base byte already set. Retry the entrance. */
    if (!go.entrance || in_base()) {
        return 0;
    }

    float pad[3];

    mind_read_place(go.entrance + MOBY_POSITION, pad);
    const float above[3] = {pad[0], pad[1], pad[2] + MIND_EYES};
    /* A jump already aimed at this pad can rise higher than a wall. */
    const int landing = go.pad_since && mind_distance(go.pad, pad) <= PAD_NEAR;

    /* Stay on the path until within a short hop. Do not cut through walls or between floors. */
    if (GREF(gaddr, mind.hero + HERO_GROUND) != go.entrance
        && (mind_distance(mind.at, pad) > JUMP_REACH || pad[2] - mind.at[2] > MIND_EYES
            || (!landing && mind.at[2] - pad[2] > OVER_WALL) || !mp_nav_clear(eyes, above))) {
        return 0;
    }

    use_pad(pad, MP_NAV_TELEPORT, 1);

    return 1;
}

/* Shoots the other base from where it can be seen. */
static void shoot_core(void) {
    const float eyes[3] = {mind.at[0], mind.at[1], mind.at[2] + MIND_EYES};
    const float core[3] = {mind.goal[0], mind.goal[1], mind.goal[2] + MIND_EYES};

    /* The gate itself takes no shots. Circle it to bring the next turret into view. */
    if (GREF(uint16_t, mind.object + MOBY_CLASS) == BASE_LIGHT) {
        /* A destroyed group opens the way to the real generator. */
        if (generator(mind.object)) {
            mind.task_until = 0;
        } else {
            guard();
        }

        return;
    }

    /* A different attacker may have finished the raid between planning ticks. */
    if (!live_generator(mind.object)) {
        leave_core();
        return;
    }

    /* A raider directly above the core still needs a route while the room joins the graph. */
    if (mind_distance(mind.at, core) > CORE_NEAR) {
        go.core_since = 0;

        /* Follow the graph around obstacles until the entrance is in reach. */
        if (!enter_base(eyes)) {
            mind_walk(mind.goal, 0);
        }

        return;
    }

    const float health = GREF(float, variables(mind.object) + CORE_HEALTH);

    /* The first shot and each hit give the current position a chance. */
    if (!go.core_since || health < go.core_health) {
        go.core_since = mind.tick;
        go.core_health = health;
    }

    const unsigned idle = mind.tick - go.core_since;

    /* A blocked shot or an empty gun must not keep a raider here forever. */
    if (idle >= kLeaveCore) {
        go.lost = 1;
        leave_core();
        return;
    }

    /* The generator itself can stop the ray. A floor or wall must still stop the shot. */
    const int clear = mp_nav_clear_past(eyes, core, mind.object);

    /* A short-range weapon may need a few steps off the pad. */
    if (!clear || idle >= kCloseIn) {
        mind_walk(mind.goal, PAD_NEAR);
    }

    /* Keep firing on the way in while the shot is clear. */
    if (clear) {
        mind_shoot_at(core);
    }
}

/* Walks to a thing; a closed box is shot open on the way. */
static void fetch(void) {
    const int box = mind.object != 0 && is_box(GREF(uint16_t, mind.object + MOBY_CLASS));
    const int state = mind.object != 0 ? GREF(uint8_t, mind.object + MOBY_STATE) : 0;
    const float there[3] = {mind.goal[0], mind.goal[1], mind.goal[2] + 0.5f};
    const int closed = box && state == BOX_CLOSED;

    /* Somebody else was faster. */
    if (box && state != BOX_CLOSED && state != BOX_OPEN && state != BOX_OPENS
        && state != BOX_GIVES) {
        mind.task_until = 0;
        return;
    }

    /* The place is reached, and there is no box to break. */
    if (mind_walk(mind.goal, closed ? 3.0f : 0.4f) && !box) {
        mind.task_until = 0;
    }

    /* A closed box opens with a shot. */
    if (closed && mind_distance(mind.at, there) < BOX_SHOT) {
        mind_shoot_at(there);
    }
}

/* Returns 1 when the thing the bot walks to is so near that it gets more time, once. */
static int nearly_there(void) {
    /* Only for a thing, and only when a way leads there. */
    if (mind.task != TASK_FETCH || !given_up(mind.object) || mind.object == go.extended
        || mind_distance(mind.at, mind.goal) > NEARLY_THERE) {
        return 0;
    }

    go.extended = mind.object;
    mind.task_until = mind.tick + mind_ticks(4, 7);

    return 1;
}

/* Ends the walk to a thing when the flag is near. */
static void drop_errand(void) {
    /* Next to the flag a healthy raider forgets what else it came for. */
    if (mind.task == TASK_FETCH && mind.object != go.flags[0] && mind.object != go.flags[1]
        && mind.health >= RAID_HEALTH * FULL_HEALTH && mind_commits()) {
        mind.task_until = 0;
    }
}

/* Gives up a flag or a foe that no way leads to, or the next thought would choose it again. */
static void leave_unreached(void) {
    /* A flag can be carried on, and a foe walks. */
    if (mind.task == TASK_ROAM) {
        go.radar_again = mind.tick + mind_ticks(8, 16);
    } else if (mind.object == go.flags[0] || mind.object == go.flags[1]) {
        go.flag_left = mind.object;
        go.flag_left_until = mind.tick + mind_ticks(8, 16);
    }
}

/* Returns whether to reconsider the current task after checking the route. */
static int review_route(void) {
    /* Keep the destination while finding the seat. A failed path belongs to
     * the vehicle, so it must not blacklist a flag or node. */
    if (mind.ride.seat) {
        /* Keep following a seat that is still on the way. */
        if (!go.lost && !GREF(gaddr, mind.hero + HERO_FLAG)) {
            return 0;
        }

        mind.ride.seat = 0;
        mind.ride.again = mind.tick + 4 * MIND_SECOND;
        go.lost = 0;
        go.length = 0;
    }

    /* A carrier cannot give up its flag. Find another path from the current position. */
    if (go.lost && mind.task == TASK_CARRY) {
        mp_nav_avoid(mind.at, CIRCLE_RADIUS);
        go.length = 0;
        go.lost = 0;
        mind.task_until = 0;
    }

    /* A failed walk inside the room needs the return pad before the next errand. */
    if (go.lost && mind.task == TASK_CORE) {
        leave_core();
    }

    /* A lost path to the base needs another approach, too. */
    if (go.lost && (mind.task == TASK_CORE || mind.task == TASK_GUARD)) {
        go.base_again = mind.tick + mind_ticks(4, 8);
        go.post_until = 0;
        mind.task_until = 0;
        go.lost = 0;
    }

    /* A thing or a random place out of reach is not worth a second try. */
    if (go.lost && (mind.task == TASK_FETCH || mind.task == TASK_ROAM)) {
        leave_unreached();
        go.lost = 0;
        mind.task_until = 0;
    }

    /* A node out of reach is tried again later: the graph may know more by then. */
    if (go.lost && mind.task == TASK_CRANK) {
        close_node();
        go.lost = 0;
        mind.task_until = 0;
    }

    return 1;
}

/* Chooses the next job. Offset each bot's planning ticks to spread path searches. */
static void plan(void) {
    /* A vehicle already on the way takes priority over a new errand. */
    if (!review_route()) {
        return;
    }

    /* Seven ticks between bots spread the path searches across planning intervals. */
    const int due = (mind.tick + 7u * (unsigned)mp_bot_number()) % THINK_EVERY == 0;

    drop_errand();

    /* A new carrier cannot finish an old pickup errand. Recheck before each scoring step. */
    const int carrying = mind.mode == MODE_CTF && GREF(gaddr, mind.hero + HERO_FLAG) != 0;

    /* A flag picked up beside the stand is already away. */
    if (carrying && go.flags[mind.team == 1]) {
        const gaddr flag = go.flags[mind.team == 1];
        float home[3], lies[3];

        const int away = flag_away(flag, home, lies);

        /* Return or theft changes the destination immediately. */
        if (away != go.waiting) {
            think_flags();
        }
    }

    /* A change of carrier always takes priority over a pickup. */
    if (carrying != go.carrying) {
        go.carrying = carrying;
        think();
    } else if (due && !(mind.mode == MODE_SIEGE && (mind_choose_raid(0) || defend_base()))
               && mind.tick >= mind.task_until && !nearly_there()) {
        /* Only ordinary errands wait for the last destination. */
        think();
    }
}

/* Forms a wave at the actual spawn, which may be well ahead of home.
 * Returns 1 while waiting for company. */
static int rally(void) {
    /* Only the first departure of this life can wait. */
    if (!mind.route.raid || raiders() < 2 || (go.rally_until && mind.tick >= go.rally_until)) {
        return 0;
    }

    float home[3], lies[3];

    /* A threat, a loose flag or a raid already underway rules out a stop. */
    if (mind.foe >= 0 || mind.turret || flag_away(mind.object, home, lies)
        || (!go.regroup && mind_distance(mind.at, mind.route.home) > 32)) {
        go.rally_until = mind.tick;
        return 0;
    }

    const float left = mind_distance(mind.at, mind.goal);
    int behind = 0;

    /* Go together if close, or catch up with a teammate already ahead. */
    for (int i = 0; i < MIND_SLOTS; i++) {
        const struct mind_foe* f = &mind.foes[i];

        /* Only living teammates on foot can travel with the runner. */
        if (f->friend_of && f->alive && !f->seat) {
            const float* other = f->trail[mind.tick % MIND_TRAIL];
            const float away = mind_distance(other, mind.at);

            /* Compare the oldest and newest points on the teammate's trail. */
            const float* before = f->trail[(mind.tick + 1) % MIND_TRAIL];
            const float ahead = mind_distance(other, mind.goal);

            /* Ignore a guard already at the post unless it advances a unit towards the flag. */
            if (go.regroup && f->here_since <= go.rally_until - WAVE_WAIT
                && mind_distance(before, mind.goal) <= ahead + 1) {
                continue;
            }

            /* Within a second's walk is company. Follow a runner up to
             * three seconds ahead instead of waiting for a third. */
            if (away < WALK_SPEED || (away < 3 * WALK_SPEED && ahead < left)) {
                go.rally_until = mind.tick;
                return 0;
            }

            behind |= away < 3 * WALK_SPEED;
        }
    }

    /* On the opening push give a known straggler two seconds. */
    if (!go.rally_until) {
        go.rally_until = mind.tick + (behind ? 2 * MIND_SECOND : 0);
    }

    return mind.tick < go.rally_until;
}

/* Follows the current plan after checking the path and flag ownership. */
void mind_goal(void) {
    /* A pickup or a ride must not postpone the wait until midfield. */
    if (go.regroup && !go.rally_until) {
        go.rally_until = mind.tick + WAVE_WAIT;
    }

    plan();

    /* A seat is a stop on the way. Keep the final goal for driving. */
    if (!(mind.task == TASK_CRANK && has_wheel(mind.object)) && mind_board()) {
        /* A seat starts the trip, so never wait after dismounting. */
        go.rally_until = mind.tick;
        leave_wheel();
        look_ahead();
        return;
    }

    /* Let the group form before taking the first step. */
    if (rally()) {
        return;
    }

    /* Each task has its own work. */
    switch (mind.task) {
        case TASK_CRANK:
            turn_crank();
            break;
        case TASK_CORE:
            shoot_core();
            break;
        case TASK_GUARD:
            guard();
            break;
        case TASK_FETCH:
            fetch();
            break;
        case TASK_ROAM:
        case TASK_CARRY:
            /* The place is reached, so the task is over. */
            if (mind_walk(mind.goal, mind.task == TASK_ROAM ? 3.0f : 0.4f)) {
                mind.task_until = 0;
            }

            break;
    }

    leave_wheel();

    /* A bot that walks looks where it goes. */
    if (hypotf(mind.move[0], mind.move[1]) > 0.1f) {
        look_ahead();
    }
}
