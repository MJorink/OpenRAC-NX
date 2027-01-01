/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The co-op screens on a server: the campaigns open there, the one this player is about to host, and
 * the room with its plan and its players (coop_room.h). */
#include <stdio.h>
#include <string.h>

#include "coop_online.h"
#include "mp_front_live.h"
#include "mp_net.h"
#include "mpui/words.h"
#include "openrac/net_frame.h"
#include "openrac/net_wire.h"
#include "openrac/social.h"
#include "rac4_version.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof(a)[0]))
/* CREATE2's flags. */
#define ROOM_VOICE 4
#define ROOM_HIDDEN 8
/* Every platform and every input device. */
#define EVERY_PLATFORM 31
#define EVERY_INPUT 63
/* The server's reasons that only a campaign has: both players need the same disc and build. */
#define DENIED_DISC 8
#define DENIED_BUILD 9
/* The campaign's levels for several players are the planets' numbers and this. */
#define LEVELS_APART (MP_COOP_LEVEL_FIRST - 1)
#define MISSIONS 8

enum {
    CHOICE_DIFFICULTY,
    CHOICE_MOST,
    CHOICE_ACCESS,
    CHOICES
};

static struct {
    int difficulty, most, access;
    int save; /* -1 for a new game */
} g_new = {.difficulty = 1, .most = MP_COOP_MOST, .access = COOP_ROOM_FRIENDS, .save = -1};

static openrac_front_coop_game g_games[MP_GAMES];
static openrac_front_mission g_missions[MISSIONS];
static openrac_front_option g_options[CHOICES];
static openrac_front_person g_people[COOP_ROOM_SEATS];

static void say_to(char* out, size_t size, const char* english) {
    rac4_front_copy(out, size, openrac_say(english));
}

/* ---- The open games ---- */

/* The name of mission `mission` of planet `planet`, "" for none. */
static void mission_name(char* out, size_t size, int planet, int mission) {
    openrac_front_mission list[MISSIONS];
    const int count = rac4_front_missions(list, MISSIONS, planet);

    out[0] = 0;

    for (int n = 0; n < count; n++) {
        if (list[n].id == mission) {
            rac4_front_copy(out, size, list[n].name);
        }
    }
}

static const char* why_closed(const struct rac4_front_listed* row) {
    if (row->rules.denial == DENIED_DISC) {
        return RAC4_DISC == 1 ? "Needs the American game" : "Needs the European game";
    }
    if (row->rules.denial == DENIED_BUILD) {
        return "Other version of OpenRAC";
    }
    if (row->rules.denial == 0) {
        /* A free seat can be taken while they play. */
        return row->game.players >= row->game.capacity ? "Game full." : "";
    }

    return openrac_listing_denial(&row->rules);
}

static void fill_games(openrac_front_coop* coop) {
    int count, shown = 0;
    const struct rac4_front_listed* rows = rac4_front_listed(&count);

    for (int n = 0; n < count; n++) {
        const struct rac4_front_listed* row = &rows[n];
        const char* reason = why_closed(row);
        openrac_front_coop_game* out = &g_games[shown];

        if (!row->campaign) {
            continue;
        }

        shown++;
        *out = (openrac_front_coop_game){
            .key = rac4_front_game_key(row->game.code),
            .flags = (rac4_front_friends_in(row->game.code) > 0 ? OPENRAC_FRONT_GAME_FRIENDS : 0u)
                     | (rac4_front_is_invited(row->game.code) ? OPENRAC_FRONT_GAME_INVITED : 0u)
                     | (row->rules.started ? OPENRAC_FRONT_GAME_STARTED : 0u)
                     | (row->rules.flags & OPENRAC_LISTING_VOICE ? OPENRAC_FRONT_GAME_VOICE : 0u)
                     | (reason[0] != 0 ? OPENRAC_FRONT_GAME_REFUSED : 0u),
            .ping = row->rules.ping >= 0 ? row->rules.ping : row->rules.host_ms,
            .difficulty = row->plays.difficulty,
            .players = row->game.players,
            .most = row->game.capacity
        };
        rac4_front_planet(&out->planet, row->plays.level - LEVELS_APART);
        rac4_front_bare_name(out->host, sizeof out->host, row->game.host);
        mission_name(out->mission, sizeof out->mission, out->planet.level, row->plays.mission);
        say_to(out->reason, sizeof out->reason, reason);
    }

    coop->games = g_games;
    coop->game_count = shown;
}

void rac4_front_say_coop(char* out, size_t size, const uint8_t* advert, size_t bytes) {
    struct mp_coop_advert game;
    openrac_front_planet planet;

    out[0] = 0;

    if (mp_coop_advert_read(&game, advert, bytes)) {
        rac4_front_planet(&planet, game.level - LEVELS_APART);
        snprintf(out, size, "%.31s, %.31s", planet.name, rac4_front_difficulty(game.difficulty));
    }
}

/* ---- The choices ---- */

static const char* access_name(int access) {
    static const char* const NAMES[] = {"Friends", "With the code", "Everyone"};

    return openrac_say(NAMES[access]);
}

static void choice(int id, const char* label, const char* value, const char* help) {
    openrac_front_option* out = &g_options[id];

    *out = (openrac_front_option){.id = id, .enabled = 1};
    say_to(out->label, sizeof out->label, label);
    rac4_front_copy(out->value, sizeof out->value, value);
    say_to(out->help, sizeof out->help, help);
}

static void fill_choices(openrac_front_coop* coop, const struct coop_room* room) {
    char most[4];

    choice(
        CHOICE_DIFFICULTY,
        "DIFFICULTY",
        rac4_front_difficulty(coop->difficulty),
        "How hard the campaign is for all of you. You can change it before every mission."
    );
    snprintf(most, sizeof most, "%d", g_new.most);
    choice(
        CHOICE_MOST,
        "PLAYERS",
        most,
        "How many can play, you included. A free seat can be taken later too."
    );
    choice(
        CHOICE_ACCESS,
        "WHO MAY JOIN",
        access_name(g_new.access),
        "Decides who sees your game in their list. Anyone with the code can join."
    );
    coop->options = g_options;
    /* The room keeps its size and its door. */
    coop->option_count = !room->in ? CHOICES : room->own == room->host ? 1 : 0;
}

/* The missions of the planet. A new game has only its first one yet, a saved one what it opened; the
 * host alone reads his `save`, -1 for none. */
static void fill_missions(openrac_front_coop* coop, int chosen, int is_new, int save) {
    coop->missions = g_missions;
    coop->mission_count = rac4_front_missions(g_missions, MISSIONS, coop->planet.level);
    coop->mission = -1;

    for (int n = 0; n < coop->mission_count; n++) {
        g_missions[n].open = !is_new || n == 0;
    }

    rac4_front_save_missions(save, g_missions, coop->mission_count);

    for (int n = 0; n < coop->mission_count; n++) {
        if (g_missions[n].id == chosen) {
            coop->mission = n;
        }
    }
}

/* ---- The room ---- */

/* The colour of a seat's HUD in the campaign (0x00498950, coop_menu.c), a team's number: red, blue, then
 * the next two. */
static const int SEAT_TEAM[COOP_ROOM_SEATS] = {1, 0, 2, 4};

static void fill_person(openrac_front_state* state, const struct coop_room* room, int seat) {
    const struct coop_room_seat* at = &room->seat[seat];
    const struct mp_client* c = room->client;
    const struct mp_member* member = mp_client_member(c, at->session);
    openrac_front_person* out = &g_people[state->people_count++];
    const int own = seat == room->own;
    /* The host says that he is ready with the start. */
    const int ready = seat == room->host || coop_room_is_ready(room, seat);

    rac4_front_person(out, at->session, member != NULL ? member->name : "");
    out->slot = seat;
    out->team = SEAT_TEAM[seat];
    out->skin = at->skin;
    rac4_front_copy(out->skin_name, sizeof out->skin_name, rac4_front_skin_name(at->skin));
    out->flags |= seat == room->host ? OPENRAC_FRONT_HOST : 0u;
    out->flags |= ready ? OPENRAC_FRONT_READY : 0u;
    out->flags |= at->away ? OPENRAC_FRONT_AWAY : 0u;
    state->match.ready += ready;

    if (!own && room->own == room->host && (c->features & FEATURE_KICK) != 0) {
        out->powers |= OPENRAC_FRONT_POWER_KICK;
    }
    if (own) {
        out->ping = out->ping < 0 && c->clock.known ? (int)c->clock.rtt : out->ping;
        state->me.team = state->match.my_team = SEAT_TEAM[seat];
        state->me.skin = at->skin;
        state->me.flags |= out->flags & OPENRAC_FRONT_READY;
    }
}

static void fill_room(openrac_front_state* state, const struct coop_room* room) {
    openrac_front_match* match = &state->match;
    const int left = coop_room_countdown(room, openrac_net_ms());

    static const char* names[MP_SKINS];
    static int32_t numbers[MP_SKINS];

    state->skin_count = 0;

    for (int n = 0; n < MP_SKINS; n++) {
        if (coop_room_look(n) >= 0) {
            names[state->skin_count] = rac4_front_skin_name(n);
            numbers[state->skin_count++] = n;
        }
    }

    state->skins = names;
    state->skin_ids = numbers;
    state->people = g_people;
    state->people_count = 0;

    for (int n = 0; n < COOP_ROOM_SEATS; n++) {
        if (room->seat[n].session != 0) {
            fill_person(state, room, n);
        }
    }

    match->host = room->own == room->host;
    match->can_start = coop_room_can_start(room);
    match->can_ready = !match->host && room->known && room->starts == 0;
    match->players = state->people_count;
    match->most = room->client->room.capacity;
    match->countdown = left < 0 ? -1 : (left + 999) / 1000;
    match->map_wait = OPENRAC_FRONT_MAP_HERE;

    for (int n = 0; n < state->people_count; n++) {
        if (g_people[n].slot == room->host) {
            rac4_front_copy(match->host_name, sizeof match->host_name, g_people[n].name);
        }
    }
}

void rac4_front_fill_coop(openrac_front_state* state) {
    const struct mp_client* c = rac4_mp_client();
    const struct coop_room* room = rac4_coop_room();
    openrac_front_coop* coop = &state->coop;

    coop->offered = c->campaigns && (c->offer & OFFER_FILTERS) != 0;
    coop->room = room->in;
    coop->searching = coop->offered && !rac4_front_is_listed();
    coop->saves = rac4_front_saves(&coop->save_count);

    /* The chosen one can go from the card. */
    if (rac4_front_save_level(g_new.save) == 0) {
        g_new.save = -1;
    }

    coop->save = g_new.save;
    fill_games(coop);

    const int planet = room->in          ? room->plan.level - LEVELS_APART
                       : g_new.save >= 0 ? rac4_front_save_level(g_new.save)
                                         : 1;

    rac4_front_planet(&coop->planet, planet);
    coop->difficulty = room->in ? room->plan.difficulty : g_new.difficulty;

    for (int n = 0; n < OPENRAC_FRONT_DIFFICULTIES; n++) {
        coop->difficulties[n] = rac4_front_difficulty(n);
    }

    rac4_front_difficulty_about(
        coop->difficulty_about, sizeof coop->difficulty_about, coop->difficulty
    );
    fill_choices(coop, room);
    const int save = room->in ? room->plan.slot : g_new.save;

    fill_missions(
        coop,
        room->in ? room->plan.mission : 0,
        save < 0,
        !room->in || room->own == room->host ? save : -1
    );

    if (room->in) {
        rac4_front_copy(coop->code, sizeof coop->code, c->room.code);
        rac4_front_copy(
            coop->access,
            sizeof coop->access,
            room->plan.access == COOP_ROOM_FRIENDS ? openrac_say("Friends only")
                                                   : access_name(room->plan.access)
        );
        fill_room(state, room);
    }
}

/* ---- Into a room ---- */

/* What every request about a campaign begins with, after its opcode. */
static void put_head(uint8_t* out, size_t* at) {
    openrac_net_put_u8(out, at, RAC4_FRONT_POLICY);
    openrac_net_put_text(out, at, MP_COOP_FAMILY);
    openrac_net_put_u8(out, at, 1);
}

/* Who alone may come in: the friends. Returns how many there are. */
static int put_friends(uint8_t* out, size_t* at) {
    const openrac_social_profile* profile = openrac_social_read();
    const int count = profile != NULL ? profile->friend_count : 0;

    openrac_net_put_u8(out, at, count);

    for (int n = 0; n < count; n++) {
        openrac_net_put_text(out, at, profile->friends[n].player.key);
    }

    return count;
}

static int can_ask(struct mp_client* c) {
    if (c == NULL || !c->campaigns) {
        rac4_front_tell("COOPERATIVE PLAY", "This server has no cooperative games");
        return 0;
    }
    /* One player at each console, whatever the matches have. */
    if (!c->room.in) {
        c->locals = 1;
    }

    return 1;
}

/* The mission a game begins with: a saved one goes on with the first that is open and not won. */
static int first_mission(int level) {
    openrac_front_mission list[MISSIONS];
    const int count = rac4_front_missions(list, MISSIONS, level);

    rac4_front_save_missions(g_new.save, list, count);

    for (int n = 0; g_new.save >= 0 && n < count; n++) {
        if (list[n].open && list[n].stars == 0) {
            return list[n].id;
        }
    }

    return 0;
}

static void host_game(void) {
    struct mp_client* c = rac4_mp_client();
    const int saved = rac4_front_save_level(g_new.save);
    const int level = saved != 0 ? saved : 1;
    const struct coop_room_plan plan =
        {.level = level + LEVELS_APART,
         .mission = first_mission(level),
         .difficulty = g_new.difficulty,
         .slot = saved != 0 ? g_new.save : -1,
         .access = g_new.access};
    const struct mp_coop_advert advert =
        {.level = plan.level, .difficulty = plan.difficulty, .mission = plan.mission};
    const openrac_social_profile* profile = openrac_social_read();
    const int friends = profile != NULL ? profile->friend_count : 0;
    uint8_t rest[8192];
    size_t at = 0;

    if (!can_ask(c)) {
        return;
    }

    /* An empty list of friends would let everybody in: then the code alone does. */
    const int hidden =
        plan.access == COOP_ROOM_CODE || (plan.access == COOP_ROOM_FRIENDS && friends == 0);

    put_head(rest, &at);
    openrac_net_put_u8(rest, &at, g_new.most);
    openrac_net_put_text(rest, &at, c->name[0] != 0 ? c->name : rac4_front_player_name());
    openrac_net_put_u8(rest, &at, ROOM_VOICE | (hidden ? ROOM_HIDDEN : 0));
    openrac_net_put_u8(rest, &at, EVERY_PLATFORM);
    openrac_net_put_u8(rest, &at, EVERY_INPUT);
    rac4_front_put_blocks(rest, &at);

    if (plan.access == COOP_ROOM_FRIENDS) {
        put_friends(rest, &at);
    } else {
        openrac_net_put_u8(rest, &at, 0);
    }
    if (c->admin) {
        /* No most ping, voice as every room has it, and nobody is sent away for standing still. */
        openrac_net_put_u8(rest, &at, 0);
        openrac_net_put_u8(rest, &at, 0);
        openrac_net_put_u8(rest, &at, 1);
        openrac_net_put_u8(rest, &at, 0);
    }

    openrac_net_put_text(rest, &at, "");
    coop_room_plan_new(rac4_coop_room(), &plan);
    rac4_front_entering(
        "HOST GAME", "Making your game...", mp_client_create_coop(c, &advert, rest, at)
    );
}

int rac4_front_coop_enter(const char* code, int route) {
    struct mp_client* c = rac4_mp_client();
    uint8_t rest[128];
    size_t at = 0;

    if (code[0] == 0 || strlen(code) >= MP_CODE || !can_ask(c)) {
        return 0;
    }

    put_head(rest, &at);
    openrac_net_put_u8(rest, &at, route);
    openrac_net_put_text(rest, &at, code);
    openrac_net_put_i32(rest, &at, 0); /* any revision of its rules */
    openrac_net_put_text(rest, &at, "");

    const int asked = mp_client_join2(c, rest, at);

    rac4_front_entering("JOIN GAME", "Joining the game...", asked);

    return asked;
}

static void join(uint64_t key, const char* code) {
    int count;
    const struct rac4_front_listed* rows = rac4_front_listed(&count);

    if (key == 0) {
        rac4_front_coop_enter(code, 0);
        return;
    }

    for (int n = 0; n < count; n++) {
        if (rows[n].campaign && rac4_front_game_key(rows[n].game.code) == key) {
            rac4_front_coop_enter(rows[n].game.code, 0);
            return;
        }
    }

    rac4_front_tell("JOIN GAME", "This game is no longer open.");
}

/* ---- The commands ---- */

static int turned(int value, int by, int least, int most) {
    const int count = most - least + 1;

    return least + (value - least + by % count + count) % count;
}

static void step(int id, int by) {
    struct coop_room* room = rac4_coop_room();

    if (room->in) {
        struct coop_room_plan plan = room->plan;

        if (id == CHOICE_DIFFICULTY) {
            plan.difficulty = turned(plan.difficulty, by, 0, MP_COOP_DIFFICULTIES - 1);
            coop_room_change(room, &plan);
        }
    } else if (id == CHOICE_DIFFICULTY) {
        g_new.difficulty = turned(g_new.difficulty, by, 0, MP_COOP_DIFFICULTIES - 1);
    } else if (id == CHOICE_MOST) {
        g_new.most = turned(g_new.most, by, MP_COOP_LEAST, MP_COOP_MOST);
    } else if (id == CHOICE_ACCESS) {
        g_new.access = turned(g_new.access, by, COOP_ROOM_FRIENDS, COOP_ROOM_EVERYONE);
    }
}

static void choose_mission(int id) {
    struct coop_room* room = rac4_coop_room();
    struct coop_room_plan plan = room->plan;

    plan.mission = id;
    coop_room_change(room, &plan);
}

static int room_command(const openrac_front_command* command) {
    struct coop_room* room = rac4_coop_room();

    if (!room->in) {
        return 0;
    }

    switch (command->kind) {
        case OPENRAC_FRONT_DO_READY:
            coop_room_ready(room, !coop_room_is_ready(room, room->own));
            return 1;
        case OPENRAC_FRONT_DO_START:
            coop_room_start(room, openrac_net_ms());
            return 1;
        case OPENRAC_FRONT_DO_LEAVE_GAME:
            rac4_coop_room_leave();
            return 1;
        case OPENRAC_FRONT_DO_SKIN:
            coop_room_skin(room, command->value);
            return 1;
        case OPENRAC_FRONT_DO_TEAM:
            return 1; /* a seat has its colour */
        default:
            return 0;
    }
}

int rac4_front_coop_command(const openrac_front_command* command) {
    switch (command->kind) {
        case OPENRAC_FRONT_DO_COOP_JOIN:
            join(command->key, command->text);
            return 1;
        case OPENRAC_FRONT_DO_COOP_SAVE:
            g_new.save = rac4_front_save_level(command->value) != 0 ? command->value : -1;
            return 1;
        case OPENRAC_FRONT_DO_COOP_STEP:
            step(command->id, command->value);
            return 1;
        case OPENRAC_FRONT_DO_COOP_HOST:
            host_game();
            return 1;
        case OPENRAC_FRONT_DO_COOP_MISSION:
            choose_mission(command->id);
            return 1;
        default:
            return room_command(command);
    }
}
