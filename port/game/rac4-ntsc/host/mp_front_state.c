/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What the online screens show while a server is there: the client's games and room (mp_client.h),
 * the staging room's slots in the game's settings object, the last match's results, and the
 * launcher's people. Nothing here changes the game. */
#include <stdio.h>
#include <string.h>

#include "../../common/lib/mp_talk.h"
#include "coop_online.h"
#include "mp_front_live.h"
#include "mp_match.h"
#include "mp_net.h"
#include "mp_results.h"
#include "mp_wide.h"
#include "mpui/words.h"
#include "openrac/game_host.h"
#include "openrac/mp_front_people.h"
#include "openrac/mp_front_settings.h"
#include "openrac/mp_hub.h"
#include "openrac/mp_server.h"
#include "openrac/social.h"
#include "rac4_game.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof(a)[0]))
#define PEOPLE_MS 5000
#define LINES 128
#define ROOMS 32
#define ROOM_SEATS 64 /* of a chat room */
#define NO_CLIENT 0xFF
#define LEVEL_BEFORE 0x0021DA78u /* the level that was left last (0x0045CA60) */
#define FIRST_SPLIT 60           /* the maps for two views come twenty after the others */
#define SPLIT_LEVELS 20
#define VOICE_ALLOWED 2 /* openrac_chat_member::voice */

static openrac_front_game g_games[MP_GAMES];
static openrac_front_room g_rooms[ROOMS];
static openrac_front_person g_people[ROOM_SEATS];
static openrac_front_line g_lines[LINES];
static openrac_front_result g_results[MP_ROOM_MAX];
static openrac_front_fact g_terms[24];
static const char* g_skins[MP_SKINS];
static int32_t g_skin_ids[MP_SKINS];
static uint64_t g_shown_game;

uint64_t rac4_front_game_key(const char* code) {
    return openrac_front_person_key(code);
}

void rac4_front_show_game(uint64_t key) {
    g_shown_game = key;
}

void rac4_front_results_seen(void) {
    rac4_mp_match_played(1);
}

int rac4_front_has_results(void) {
    static struct mp_results results;

    return rac4_mp_match_played(0) && rac4_mp_results(&results) > 0;
}

/* A byte of a slot in the settings object. */
#define slot_byte(table, slot) GREF(uint8_t, mp_wide_at(table, slot))

/* Copies a name of the settings object, which may fill its field. */
static void read_name(char* out, size_t size, gaddr at, size_t field) {
    uint8_t bytes[17] = {0};

    memcpy(bytes, G(at), field < sizeof bytes - 1 ? field : sizeof bytes - 1);
    rac4_front_utf8(out, size, bytes);
}

int rac4_front_own_slot(const struct mp_client* c, int seat) {
    const gaddr s = RAC4_HERE(gaddr, NET_SETTINGS);
    const int me = c != NULL ? mp_client_index(c) : -1;

    for (int n = 0; s != 0 && me >= 0 && n < mp_wide_slots(); n++) {
        if (slot_byte(WIDE_GS_CLIENTS, n) == me && seat-- == 0) {
            return n;
        }
    }

    return -1;
}

/* ---- The game list ---- */

int rac4_front_friends_in(const char* code) {
    const openrac_social_profile* profile = openrac_social_read();

    int count, friends = 0;
    const openrac_server_peer* peers = openrac_server_peers(&count);

    for (int n = 0; profile != NULL && n < count; n++) {
        for (int k = 0; strcmp(peers[n].game, code) == 0 && k < profile->friend_count; k++) {
            friends += strcmp(profile->friends[k].player.key, peers[n].key) == 0;
        }
    }

    return friends;
}

int rac4_front_is_invited(const char* code) {
    int count;
    const openrac_server_invitation* list = openrac_server_invitations(&count);

    for (int n = 0; n < count; n++) {
        if (strcmp(list[n].from.game, code) == 0) {
            return 1;
        }
    }

    return 0;
}

/* The badges of a room's rules. */
static uint32_t rule_flags(const openrac_listing* rules) {
    const uint32_t flags = (uint32_t)rules->flags;

    /* A bit for each device: 0 to 3 pads, 4 the keyboard, 5 touch. */
    return (flags & OPENRAC_LISTING_LOCKED ? OPENRAC_FRONT_GAME_LOCKED : 0u)
           | (flags & OPENRAC_LISTING_FULL ? OPENRAC_FRONT_GAME_FULL : 0u)
           | (flags & OPENRAC_LISTING_VOICE ? OPENRAC_FRONT_GAME_VOICE : 0u)
           | (flags & OPENRAC_LISTING_TRUSTED ? OPENRAC_FRONT_GAME_TRUSTED : 0u)
           | (rules->started ? OPENRAC_FRONT_GAME_STARTED : 0u)
           | (rules->inputs == 15 || rules->inputs == 47 ? OPENRAC_FRONT_GAME_PADS : 0u)
           | (rules->inputs == 16 ? OPENRAC_FRONT_GAME_KEYS : 0u);
}

static void fill_games(openrac_front_state* state) {
    int count, shown = 0;
    const struct rac4_front_listed* listed = rac4_front_listed(&count);

    for (int n = 0; n < count; n++) {
        const struct mp_game* from = &listed[n].game;
        const openrac_listing* rules = &listed[n].rules;
        const char* denial = openrac_listing_denial(rules);

        const struct mp_advert* ad = &from->advert;
        const int map = rac4_front_map_of(ad->level);
        const int most = from->capacity > 0 ? from->capacity : ad->capacity;

        /* A game of a map or a mode this build does not know cannot be shown or joined. */
        if (listed[n].campaign || map < 0 || ad->mode < 0 || ad->mode >= MP_MODES) {
            continue;
        }

        const int friends = rac4_front_friends_in(from->code);

        if (openrac_listing_hidden(rules)
            || rac4_front_hides(
                map,
                ad->mode,
                from->players,
                most,
                ad->started || rules->started,
                (rules->flags & OPENRAC_LISTING_LOCKED) != 0,
                friends
            )) {
            state->filtered++;
            continue;
        }

        openrac_front_game* out = &g_games[shown++];

        *out = (openrac_front_game){.key = rac4_front_game_key(from->code),
                                    .map = map,
                                    .mode = ad->mode,
                                    .players = from->players,
                                    .most = most,
                                    .ping = rules->ping >= 0 ? rules->ping : rules->host_ms,
                                    .minutes = ad->rules[RULE_MINUTES],
                                    .plan = rac4_front_plan(RAC4_FRONT_MAP_PHOTO + map)};
        out->ping = rules->revision != 0 ? out->ping : -1;
        out->flags |= rule_flags(rules);
        out->flags |= friends > 0 ? OPENRAC_FRONT_GAME_FRIENDS : 0;
        out->flags |= rac4_front_is_invited(from->code) ? OPENRAC_FRONT_GAME_INVITED : 0;
        out->flags |= from->players >= most ? OPENRAC_FRONT_GAME_FULL : 0;
        out->flags |= denial[0] != 0 ? OPENRAC_FRONT_GAME_REFUSED : 0;
        out->flags |= ad->started ? OPENRAC_FRONT_GAME_STARTED | OPENRAC_FRONT_GAME_REFUSED : 0;
        rac4_front_copy(out->name, sizeof out->name, ad->name[0] != 0 ? ad->name : from->host);
        rac4_front_copy(out->host, sizeof out->host, from->host);
        rac4_front_copy(out->map_name, sizeof out->map_name, rac4_front_map_name(map));
        rac4_front_copy(
            out->mode_name,
            sizeof out->mode_name,
            rac4_front_mode_name(ad->mode, rac4_front_teams(ad->mode, ad->rules))
        );
        rac4_front_say_rules(out->rules, sizeof out->rules, ad->mode, ad->rules);

        if (denial[0] != 0 || ad->started) {
            rac4_front_copy(
                out->reason,
                sizeof out->reason,
                openrac_say(denial[0] != 0 ? denial : "Match already started.")
            );
        }

        if (out->key == g_shown_game || state->map_picture == 0) {
            state->map_picture = RAC4_FRONT_MAP_PHOTO + map;
        }
    }

    state->games = g_games;
    state->game_count = shown;
}

/* ---- The room ---- */

/* Adds a staging row and counts it towards the room's ready total. */
static void fill_seat(openrac_front_state* state, const struct mp_client* c, int slot, int second) {
    openrac_front_person* out = &g_people[state->people_count++];
    const int client = slot_byte(WIDE_GS_CLIENTS, slot);

    const struct mp_member* member = mp_client_member_at(c, client);
    const int state_of = slot_byte(WIDE_GS_STATES, slot);
    const int own = client == mp_client_index(c);
    const int host = client == mp_client_host(c);
    const int ready = host || state_of == SLOT_READY || state_of == SLOT_STARTED;

    char name[33], clan[17];

    read_name(name, sizeof name, mp_wide_at(WIDE_GS_NAMES, slot), 16);
    read_name(clan, sizeof clan, mp_wide_at(WIDE_GS_CLANS, slot), 8);
    rac4_front_person(out, member != NULL ? member->session : 0, name);
    out->slot = slot;
    out->team = slot_byte(WIDE_GS_TEAMS, slot);
    out->skin = slot_byte(WIDE_GS_SKINS, slot);

    if (clan[0] != 0) {
        snprintf(out->clan, sizeof out->clan, "%s", clan);
    }

    /* The second player has the name the game gave him, and a key of his own. */
    if (second) {
        out->key++;
        out->powers = 0;
        out->flags &= ~(uint32_t)(OPENRAC_FRONT_TALKING | OPENRAC_FRONT_CAN_TALK);
        rac4_front_copy(out->name, sizeof out->name, name);
    }

    rac4_front_copy(out->skin_name, sizeof out->skin_name, rac4_front_skin_name(out->skin));
    out->flags |= second ? OPENRAC_FRONT_SECOND_SEAT : 0;

    /* Only the first seat wears the crown. */
    out->flags |= !second && host ? OPENRAC_FRONT_HOST : 0;

    /* START counts for both seats on the host's console. */
    out->flags |= ready ? OPENRAC_FRONT_READY : 0;
    out->flags |= member != NULL && member->away ? OPENRAC_FRONT_AWAY : 0;

    if (!own && mp_client_index(c) == mp_client_host(c) && (c->features & FEATURE_KICK) != 0) {
        out->powers |= OPENRAC_FRONT_POWER_KICK;
    }

    if (own && out->ping < 0 && c->clock.known) {
        out->ping = (int)c->clock.rtt;
    }

    if (own && !second) {
        state->me.team = out->team;
        state->me.skin = out->skin;
        state->match.my_team = out->team;
    }

    state->match.ready += (out->flags & OPENRAC_FRONT_READY) != 0;
}

int rac4_front_next_team(int32_t session) {
    const gaddr s = RAC4_HERE(gaddr, NET_SETTINGS);

    const struct mp_client* c = rac4_mp_client();

    for (int n = 0; s != 0 && c != NULL && n < mp_wide_slots(); n++) {
        const struct mp_member* member = mp_client_member_at(c, slot_byte(WIDE_GS_CLIENTS, n));

        if (member != NULL && member->session == session) {
            /* The staff's act knows the first two teams. */
            return slot_byte(WIDE_GS_TEAMS, n) == 0;
        }
    }

    return 0;
}

/* The room's title. A guest has it from the list, which no longer names a room that plays. */
static const char* room_title(const struct mp_client* c) {
    static char title[sizeof c->games[0].advert.name];
    static char code[sizeof c->room.code];

    if (c->advert.name[0] != 0) {
        return c->advert.name;
    }

    for (int n = 0; n < c->game_count; n++) {
        if (strcmp(c->games[n].code, c->room.code) == 0) {
            snprintf(title, sizeof title, "%s", c->games[n].advert.name);
            snprintf(code, sizeof code, "%s", c->room.code);
        }
    }

    return strcmp(code, c->room.code) == 0 ? title : "";
}

/* Builds the staging room from the host's settings and the current roster. */
static void fill_room(openrac_front_state* state, const struct mp_client* c) {
    const gaddr s = RAC4_HERE(gaddr, NET_SETTINGS);
    /* The room keeps its rules when a guest without an advert becomes host. */
    const gaddr sent = RAC4_HERE(gaddr, NET_RULES);
    openrac_front_match* match = &state->match;

    const uint8_t* rules = sent != 0 ? (const uint8_t*)G(sent) : c->advert.rules;
    const char* title = room_title(c);
    int before = -1;

    if (s == 0) {
        return;
    }

    for (int n = 0; n < mp_wide_slots(); n++) {
        const int client = slot_byte(WIDE_GS_CLIENTS, n);

        if (client != NO_CLIENT) {
            fill_seat(state, c, n, client == before);
            before = client;
        }
    }

    const int map = rac4_front_map_of(GREF(int16_t, s + SETTINGS_LEVEL));
    const int mode = GREF(uint8_t, s + SETTINGS_MODE);

    state->people = g_people;
    match->host = mp_client_index(c) == mp_client_host(c);
    match->can_start = rac4_mp_match_can_start();
    match->can_ready = !match->host;
    match->team_play = rac4_front_teams(mode, rules);
    match->teams = mp_team_limit(mode);
    match->players = state->people_count;
    match->most = c->room.capacity > 0 ? c->room.capacity : MP_ROOM_LIMIT;
    match->countdown = rac4_mp_match_countdown();
    match->map = map;
    match->mode = mode;
    match->minutes = rules[RULE_MINUTES];

    const struct mp_member* host = mp_client_member(c, c->room.host);

    if (host != NULL) {
        rac4_front_copy(match->host_name, sizeof match->host_name, host->name);
    }

    rac4_front_copy(match->name, sizeof match->name, title[0] != 0 ? title : match->host_name);
    rac4_front_copy(match->map_name, sizeof match->map_name, rac4_front_map_name(map));
    rac4_front_copy(
        match->mode_name, sizeof match->mode_name, rac4_front_mode_name(mode, match->team_play)
    );
    rac4_front_say_rules(match->rules, sizeof match->rules, mode, rules);
    rac4_front_copy(state->goal, sizeof state->goal, openrac_say(rac4_front_goal(mode)));
    state->terms = g_terms;
    state->term_count = rac4_front_terms(g_terms, COUNT(g_terms), mode, rules);
    state->map_picture = map >= 0 ? RAC4_FRONT_MAP_PHOTO + map : 0;
    state->weapon_count = RAC4_WEAPONS;
    state->weapons_on = rac4_front_weapons(rules);

    for (int n = 0; n < RAC4_WEAPONS; n++) {
        state->weapon_pictures[n] = RAC4_FRONT_WEAPON + n;
    }
}

/* ---- The results ---- */

/* What was played and where. The room may be gone, so they are the match's own. */
static void fill_played(openrac_front_state* state, const struct mp_results* results) {
    const struct mp_client* c = rac4_mp_client();
    openrac_front_match* match = &state->match;
    int level = GREF(int32_t, OPENRAC_DATA(LEVEL_BEFORE));

    level -= level >= FIRST_SPLIT ? SPLIT_LEVELS : 0;
    match->map = rac4_front_map_of(level);
    match->mode = results->mode;
    match->team_play = results->teams;
    match->teams = MP_DISC_SLOTS;
    rac4_front_copy(match->map_name, sizeof match->map_name, rac4_front_map_name(match->map));
    rac4_front_copy(
        match->mode_name,
        sizeof match->mode_name,
        rac4_front_mode_name(results->mode, results->teams)
    );

    if (c != NULL && c->room.in) {
        rac4_front_copy(match->name, sizeof match->name, room_title(c));
    }
}

/* The results outlive the room. A new occupant of the same slot can wear a different skin. */
static int result_skin(const struct mp_result_player* player) {
    const int slot = player->slot;

    /* A guest has no account number, so check the saved name as well. */
    if (RAC4_HERE(gaddr, NET_SETTINGS) == 0 || slot < 0 || slot >= mp_wide_slots()
        || slot_byte(WIDE_GS_CLIENTS, slot) == NO_CLIENT
        || GREF(int32_t, mp_wide_at(WIDE_GS_ACCOUNTS, slot)) != player->account
        || strncmp(G(mp_wide_at(WIDE_GS_NAMES, slot)), player->name, sizeof player->name) != 0) {
        return -1;
    }

    const int skin = slot_byte(WIDE_GS_SKINS, slot);

    /* The winner panel uses a trophy for an unknown skin. */
    return skin < MP_SKINS ? skin : -1;
}

/* Fills the standings from the last match and returns how many players it recorded. */
static int fill_results(openrac_front_state* state) {
    static struct mp_results results;
    const int count = rac4_mp_results(&results);

    for (int n = 0; n < count && n < COUNT(g_results); n++) {
        const struct mp_result_player* p = &results.player[n];
        openrac_front_result* out = &g_results[n];

        *out = (openrac_front_result){.team = results.teams ? p->team : -1, .won = p->won};
        out->person = (openrac_front_person){.key = 1u + (uint64_t)p->slot,
                                             .slot = p->slot,
                                             .ping = -1,
                                             .platform = OPENRAC_FRONT_NO_CARD,
                                             .input = OPENRAC_FRONT_OTHER_PAD,
                                             .team = p->team,
                                             .skin = result_skin(p),
                                             .volume = 100,
                                             .games = -1,
                                             .wins = -1,
                                             .flags = p->local ? OPENRAC_FRONT_SELF : 0};
        rac4_front_utf8(out->person.name, sizeof out->person.name, (const uint8_t*)p->name);

        /* The shared results screen opens on the first local player in the standings. */
        if (count > MP_DISC_SLOTS && p->local && !state->result_focus) {
            state->result_focus = n + 1;
        }

        const int timed = results.mode == MODE_KING_OF_THE_HILL || results.mode == MODE_JUGGERNAUT;
        const int cells[] = {p->score, p->kills, p->deaths, p->suicides, p->captures};

        for (int k = 0; k < COUNT(cells); k++) {
            snprintf(out->cells[k], sizeof out->cells[k], "%d", cells[k]);
        }

        if (timed) {
            snprintf(
                out->cells[4], sizeof out->cells[4], "%d:%02d", p->seconds / 60, p->seconds % 60
            );
        }
    }

    state->results = g_results;
    state->result_count = count;
    state->result_last = rac4_mp_match_phase() == MATCH_NONE;
    state->result_heads[0] = openrac_say("SCORE");
    state->result_heads[1] = openrac_say("column|KILLS");
    state->result_heads[2] = openrac_say("column|DEATHS");
    state->result_heads[3] = openrac_say("column|SUICIDES");
    /* Only a deathmatch has nothing else to count. */
    state->result_heads[4] = results.mode == MODE_DEATHMATCH         ? NULL
                             : results.mode == MODE_CONQUEST         ? openrac_say("column|NODES")
                             : results.mode == MODE_CAPTURE_THE_FLAG ? openrac_say("column|FLAGS")
                                                                     : openrac_say("column|TIME");
    fill_played(state, &results);

    /* As the disc's screen: a player if one won, else a team, else a draw, however the match ended. */
    const int alone = results.winning_slot >= 0;

    const char* winner =
        !alone && results.winning_team >= 0 ? rac4_front_team_name(results.winning_team) : "";

    for (int n = 0; alone && n < count && n < COUNT(g_results); n++) {
        winner = results.player[n].slot == results.winning_slot ? g_results[n].person.name : winner;
    }

    if (!alone && results.winning_team < 0) {
        rac4_front_copy(state->result_title, sizeof state->result_title, openrac_say("DRAW"));
    } else if (winner[0] != 0) {
        openrac_say_with(
            state->result_title,
            sizeof state->result_title,
            alone ? "{0} wins" : "{0} team wins",
            (const char* const[]){winner, NULL}
        );
    } else {
        state->result_title[0] = 0; /* the winner has left: the screen's own title */
    }

    return count;
}

/* ---- The chat, as the window keeps it for every game ---- */

static void copy_line(openrac_front_line* out, const struct openrac_chat_line* line, uint64_t id) {
    const struct mp_client* c = rac4_mp_client();
    const int mine = c != NULL && line->sender == c->session;

    *out = (openrac_front_line){.id = id,
                                .kind = line->sender == 0 ? OPENRAC_FRONT_LINE_SYSTEM
                                        : line->destination != 0
                                            ? (mine ? OPENRAC_FRONT_LINE_WHISPER_SENT
                                                    : OPENRAC_FRONT_LINE_WHISPER)
                                        : line->channel == MP_TALK_TEAM ? OPENRAC_FRONT_LINE_TEAM
                                                                        : OPENRAC_FRONT_LINE_CHAT,
                                .flags = rac4_front_person_flags(line->sender),
                                .session = line->sender,
                                .team = line->team};
    rac4_front_bare_name(out->name, sizeof out->name, line->name);
    rac4_front_copy(out->text, sizeof out->text, line->text);

    /* One this player sent in private names who it went to. */
    if (out->kind == OPENRAC_FRONT_LINE_WHISPER_SENT) {
        openrac_front_person to;

        rac4_front_person(&to, line->destination, "");
        rac4_front_copy(out->name, sizeof out->name, to.name);
    }
}

/* What was said here and in private, by time. */
/* What the server allows, and whether the player uses it. */
static void fill_voice(openrac_front_state* state) {
    int may = openrac_online.voice.lobby, speaks = 0;

    for (int n = 0; n < openrac_online.count; n++) {
        const struct openrac_chat_member* member = &openrac_online.members[n];

        if (member->session != 0 && member->session == openrac_online.session) {
            may |= member->voice == VOICE_ALLOWED;
            speaks = member->speaking;
        }
    }

    state->can_talk = may && openrac_game_option("game_voice", 0);
    state->voice_off = may && !state->can_talk;
    state->talking = openrac_online.hud.talk || speaks;
    state->voice_trouble[0] = 0;

    if (openrac_online.voice.mode != 0 && openrac_online.hud.trouble != NULL) {
        rac4_front_copy(
            state->voice_trouble,
            sizeof state->voice_trouble,
            openrac_say(openrac_online.hud.trouble)
        );
    }
}

static void fill_lines(openrac_front_state* state) {
    const struct mp_client* c = rac4_mp_client();
    int said, private, count = 0, same = 0;
    const struct openrac_chat_line* talk = openrac_online.history;
    const struct openrac_chat_line* whispers = mp_whispers(&private);
    int64_t before = 0;

    if (c != NULL && c->room.in) {
        said = openrac_online.lines;
    } else {
        talk = mp_room_lines(&said);
    }

    state->can_chat = openrac_online.send != NULL;
    fill_voice(state);

    for (int a = 0, b = 0; (a < said || b < private) && count < LINES;) {
        const int whisper = a == said || (b < private && whispers[b].time < talk[a].time);

        const struct openrac_chat_line* line = whisper ? &whispers[b++] : &talk[a++];

        same = line->time == before ? same + 1 : 0;
        before = line->time;
        copy_line(&g_lines[count++], line, (uint64_t)line->time * 256u + (uint64_t)(same & 0xFF));
    }

    state->lines = g_lines;
    state->line_count = count;

    for (int n = 0; n < COUNT(state->quick); n++) {
        state->quick[n] = openrac_online.quick[n];
    }
}

/* ---- The lobby's chat rooms, invitations and the server's news ---- */

static void fill_rooms(openrac_front_state* state) {
    const mp_room_list* rooms = mp_rooms();
    int count;

    for (int n = 0; n < rooms->count && n < ROOMS; n++) {
        g_rooms[n] = (openrac_front_room){.id = n,
                                          .players = rooms->rows[n].players,
                                          .most = ROOM_SEATS,
                                          .here = n == rooms->selected};
        rac4_front_copy(g_rooms[n].name, sizeof g_rooms[n].name, rooms->rows[n].name);
        state->room_count = n + 1;
    }

    const struct openrac_chat_member* players = mp_room_players(&count);

    for (int n = 0; n < count && n < ROOM_SEATS; n++) {
        rac4_front_person(&g_people[n], players[n].session, players[n].name);
        state->people_count = n + 1;
    }

    state->rooms = g_rooms;
    state->people = g_people;
}

uint32_t rac4_front_invitation_id(uint64_t id) {
    return (uint32_t)(id ^ id >> 32) | 1u;
}

/* The newest invitation of a player here comes before the launcher's. */
static void fill_invitation(openrac_front_state* state) {
    int count;
    const openrac_server_invitation* list = openrac_server_invitations(&count);
    openrac_front_invitation* out = &state->invitation;

    struct mp_advert game;

    if (count == 0) {
        return;
    }

    const openrac_server_invitation* last = &list[count - 1];

    *out = (openrac_front_invitation){.id = rac4_front_invitation_id(last->id)};
    rac4_front_copy(out->from, sizeof out->from, last->from.name);

    if (mp_advert_read(&game, last->advert, last->advert_size)) {
        snprintf(
            out->text,
            sizeof out->text,
            "%.31s, %.31s, %d/%d",
            rac4_front_map_name(rac4_front_map_of(game.level)),
            rac4_front_mode_name(game.mode, rac4_front_teams(game.mode, game.rules)),
            last->players,
            last->capacity
        );
    } else {
        rac4_front_say_coop(out->text, sizeof out->text, last->advert, last->advert_size);
    }
}

static void fill_news(openrac_front_state* state) {
    size_t used = 0;

    for (int n = 0; n < 4 && openrac_server_news(n)[0] != 0; n++) {
        const int more = snprintf(
            state->motd + used,
            sizeof state->motd - used,
            "%s%s",
            used != 0 ? "\n" : "",
            openrac_server_news(n)
        );

        if (more < 0 || (size_t)more >= sizeof state->motd - used) {
            break;
        }

        used += (size_t)more;
    }
}

/* ---- All of it ---- */

/* Keep results and a reserved seat visible across a broken link. */
static int stage_of(const struct mp_client* c, int connected) {
    /* First of all, whether he played to the end, left early or his link was cut. */
    if (rac4_mp_match_played(0)) {
        return OPENRAC_FRONT_STAGE_RESULTS;
    }

    /* Before login the player can choose a server or leave online play. */
    if (!connected && (c == NULL || !c->resume.until)) {
        return OPENRAC_FRONT_STAGE_SERVERS;
    }

    if (rac4_coop_room()->in) {
        return OPENRAC_FRONT_STAGE_ROOM;
    }

    switch (rac4_mp_match_phase()) {
        case MATCH_STAGING:
        case MATCH_STARTING:
            return OPENRAC_FRONT_STAGE_ROOM;
        case MATCH_PLAYING:
            return OPENRAC_FRONT_STAGE_LOADING;
        default:
            return OPENRAC_FRONT_STAGE_MENU;
    }
}

/* Puts the server and the current list's counts in the strip above the games. */
static void fill_link(openrac_front_state* state, const struct mp_client* c) {
    openrac_front_link* link = &state->link;

    link->ping = c->clock.known ? (int)c->clock.rtt : -1;
    link->loss = -1;
    link->udp = c->state.granted ? 1 : -1;
    link->secure = 1;

    for (int n = 0; n < state->server_count; n++) {
        const openrac_front_server* server = &state->servers[n];

        if ((server->flags & OPENRAC_FRONT_SERVER_HERE) != 0) {
            snprintf(link->server, sizeof link->server, "%s", server->name);
            snprintf(link->region, sizeof link->region, "%s", server->region);
            link->players = server->players;
        }
    }

    /* The list on the screen is newer than what the server said of itself. */
    int count, open = 0, inside = c->room.in ? 0 : 1;
    const struct rac4_front_listed* rows = rac4_front_listed(&count);

    for (int n = 0; n < count; n++) {
        inside += rows[n].game.players;
        open += rows[n].campaign != 0;
    }

    /* The strip counts the same games as the list below it. */
    link->games = openrac_front_screen() == OPENRAC_FRONT_COOP ? open : state->game_count;
    link->players = link->players > inside ? link->players : inside;
}

/* Take one picture of the lobby, room or results for the menu. */
void rac4_front_live(openrac_front_state* state) {
    const struct mp_client* c = rac4_mp_client();
    const int connected = rac4_front_connected();

    memset(state, 0, sizeof *state);
    state->me.team = state->match.my_team = -1;
    state->me.slot = -1;
    state->me.ping = -1;
    state->me.platform = OPENRAC_FRONT_NO_CARD;
    state->me.input = OPENRAC_FRONT_OTHER_PAD;
    state->me.flags = OPENRAC_FRONT_SELF;
    state->me.games = state->me.wins = state->losses = -1;
    state->match.countdown = -1;
    state->modes = rac4_front_modes(&state->mode_count);

    /* A remembered player and server do not imply a live session. */
    if (connected) {
        state->me.flags |= OPENRAC_FRONT_ONLINE_NOW;
        rac4_front_copy(state->me.name, sizeof state->me.name, c->name);
    }

    openrac_front_fill_people(state, PEOPLE_MS);

    /* Guests have no launcher record to show on their card or in Stats. */
    if (!state->social) {
        state->me.flags |= OPENRAC_FRONT_GUEST;
    }

    rac4_front_fill_servers(state, connected ? rac4_front_here() : "");
    rac4_front_fill_filters(state);
    openrac_front_fill_settings(state);
    fill_lines(state);
    state->stage = stage_of(c, connected);

    /* A match without any goes on to what comes after them. */
    if (state->stage == OPENRAC_FRONT_STAGE_RESULTS && fill_results(state) == 0) {
        rac4_front_results_seen();
        state->stage = stage_of(c, connected);
    }

    for (int n = 0; n < MP_SKINS; n++) {
        g_skins[n] = rac4_front_skin_name(n);
        g_skin_ids[n] = n;
    }

    state->skins = g_skins;
    state->skin_ids = g_skin_ids;
    state->skin_count = MP_SKINS;

    /* The server may still be waiting for its password. */
    if (connected) {
        fill_games(state);
        fill_link(state, c);
        fill_news(state);
        fill_invitation(state);
        rac4_front_fill_staff(state);
        rac4_front_fill_coop(state);
    }

    if (rac4_coop_room()->in) {
        state->match.map_wait = OPENRAC_FRONT_MAP_HERE;
    } else if (state->stage == OPENRAC_FRONT_STAGE_ROOM
               || state->stage == OPENRAC_FRONT_STAGE_LOADING) {
        fill_room(state, c);
    }

    /* A lobby roster has no place under the server picker. */
    if (connected && state->people_count == 0) {
        fill_rooms(state);
    }

    if (openrac_front_screen() == OPENRAC_FRONT_CREATE) {
        rac4_front_fill_create(state);
    }

    state->map_plan = rac4_front_plan(state->map_picture);
    openrac_ladder_fill(state);
    rac4_front_fill_messages(state);
}
