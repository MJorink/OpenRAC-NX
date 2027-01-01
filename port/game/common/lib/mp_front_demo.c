/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The made-up server behind openrac/mp_front_demo.h. What the game would say is in its language;
 * names, chat and the server's own texts stay as they are written. */
#include "openrac/mp_front_demo.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "mp_text.h"
#include "mpui/words.h"
#include "openrac/mp_front.h"
#include "openrac/mp_front_settings.h"

#define COUNT(list) ((int)(sizeof(list) / sizeof((list)[0])))
#define LINES_MOST 48

static const openrac_front_demo_game* g;
static int g_stage;
static int g_ready;
static int g_map_wait; /* this player still downloads the room's map */
static int g_countdown = -1;
static int g_frames;
static int g_shown_map; /* on the game list */
static int g_searching; /* frames of a search still to go */
static int g_line_count;
static uint64_t g_line_id;
static openrac_front_line g_lines[LINES_MOST];

static const char* g_reasons[] =
    {"Cheating", "Harassment or hate", "Offensive name", "Spam", "Something else"};

/* Copies `text` to `out`, cut between characters. */
static void copy(char* out, size_t size, const char* text) {
    size_t length = strlen(text);

    if (length >= size) {
        length = size - 1;

        while (length > 0 && ((unsigned char)text[length] & 0xC0u) == 0x80u) {
            length--;
        }
    }

    memmove(out, text, length);
    out[length] = 0;
}

/* The number of the map of `level`. */
static int map_of(int level) {
    return g->map_of != NULL ? g->map_of(level) : level - g->first_map;
}

/* Adds a line to the talk, over the oldest once it is full. */
static void add_line(
    int kind, uint32_t flags, int32_t session, int team, const char* name, const char* text
) {
    if (g_line_count == LINES_MOST) {
        memmove(g_lines, g_lines + 1, sizeof g_lines - sizeof g_lines[0]);
        g_line_count--;
    }

    openrac_front_line* line = &g_lines[g_line_count++];

    memset(line, 0, sizeof *line);
    line->id = ++g_line_id;
    line->kind = kind;
    line->flags = flags;
    line->session = session;
    line->team = team;
    snprintf(line->name, sizeof line->name, "%s", name);
    snprintf(line->text, sizeof line->text, "%s", text);
}

/* Puts `text`, words of the game's between ", ", in the game's language, each word on its own. */
static void say_list(char* text, size_t size) {
    char rest[256];
    char* next = rest;

    copy(rest, sizeof rest, text);
    text[0] = 0;

    while (next != NULL) {
        char word[64];
        char* end = strstr(next, ", ");

        if (end != NULL) {
            *end = 0;
        }

        /* A rule after the first is known by its comma too (", vehicles"). */
        const size_t used = strlen(text);

        snprintf(word, sizeof word, ", %s", next);
        const char* said = openrac_say(word);

        if (used == 0) {
            copy(text, size, openrac_say(next));
        } else if (strcmp(said, word) != 0) {
            copy(text + used, size - used, said);
        } else {
            snprintf(text + used, size - used, ", %s", openrac_say(next));
        }

        next = end != NULL ? end + 2 : NULL;
    }
}

/* Puts what the game would say of `count` people in its language. */
static void say_people(openrac_front_person* people, int count) {
    for (int n = 0; n < count; n++) {
        char seen[sizeof people[n].seen];

        say_list(people[n].where, sizeof people[n].where);
        openrac_say_with(seen, sizeof seen, people[n].seen, (const char* const[]){"3", NULL});
        copy(people[n].seen, sizeof people[n].seen, seen);
    }
}

/* Puts each of the `count` texts in the game's language. */
static void say_texts(const char** texts, int count) {
    for (int n = 0; n < count; n++) {
        texts[n] = openrac_say(texts[n]);
    }
}

/* Puts the made-up server's lists in the game's language, once. */
static void say_all(void) {
    say_people(g->friends, g->friend_count);
    say_people(g->people, g->people_count);

    for (int n = 0; n < g->server_count; n++) {
        say_list(g->servers[n].offers, sizeof g->servers[n].offers);
    }

    for (int n = 0; n < g->game_count; n++) {
        openrac_front_game* game = &g->games[n];

        say_list(game->map_name, sizeof game->map_name);
        say_list(game->mode_name, sizeof game->mode_name);
        say_list(game->rules, sizeof game->rules);
        say_list(game->reason, sizeof game->reason);
    }

    for (int n = 0; n < g->board_count; n++) {
        g->boards[n].name = openrac_say(g->boards[n].name);
    }

    for (int n = 0; n < g->fact_count; n++) {
        say_list(g->facts[n].label, sizeof g->facts[n].label);
    }

    g->say();
    say_texts(g_reasons, COUNT(g_reasons));
    say_texts(g->fact_pages, g->fact_page_count);
    say_texts(g->heads, g->head_count);
}

/* ---- A server's rules ---- */

#define RULES_SHORT "Respect other players. No cheating or harassment."
#define PRIVACY_SHORT                                                                              \
    "The operator sees your IP address, public player identity and game traffic. Ask the "         \
    "operator "                                                                                    \
    "about retention and deletion."
#define RULES_LONG                                                                                 \
    "1. Be kind. No insults, no hate and no threats, in chat, in voice or in a name. 2. Play "     \
    "fair. "                                                                                       \
    "No cheats, no changed game files and no use of bugs that stop a match. 3. Do not leave a "    \
    "ranked match before it ends. After three you wait 30 minutes. 4. Voice is for the match. No " \
    "music and no open microphone with noise. 5. Teams of friends are fine, but do not wreck "     \
    "somebody else's match together. 6. One player, one account. A second account to get around "  \
    "a ban is banned too. 7. Admins decide. Ask about a ban by mail, not in the lobby. 8. No "     \
    "advertising and no links to other communities. 9. Streams and videos are welcome. Do not "    \
    "show private messages in them. 10. These rules may change. The game shows you the new ones "  \
    "before you play again."
#define PRIVACY_LONG                                                                               \
    "We keep your IP address for 14 days to stop attacks, and your public player identity, name "  \
    "and results for as long as you play here. Chat is kept for 7 days so that admins can read "   \
    "what was reported. We do not record voice and we do not sell or share anything. The server "  \
    "stands in Metropolis, Kerwan. Write to privacy@example.org to see what we have about you or " \
    "to have it deleted; we answer within 30 days."

static openrac_front_rules g_rules;
static int g_rules_frames; /* until the made-up server answers */

/* Shows the rules `rules` after a moment, as a server would. */
static void show_rules(const char* name, const char* address, const char* rules, int review) {
    static uint32_t id;

    memset(&g_rules, 0, sizeof g_rules);
    g_rules.id = ++id;
    g_rules.state = OPENRAC_FRONT_RULES_LOADING;
    g_rules.review = review;
    g_rules.rules = rules;
    g_rules.privacy = strcmp(rules, RULES_LONG) == 0 ? PRIVACY_LONG : PRIVACY_SHORT;
    snprintf(g_rules.server, sizeof g_rules.server, "%s", name);
    snprintf(g_rules.address, sizeof g_rules.address, "%s", address);
    g_rules_frames = 40;
}

/* Opens the rules the variable names. */
static void start_rules(const char* wanted) {
    if (strncmp(wanted, "rules", 5) != 0) {
        return;
    }

    const int is_long = strcmp(wanted, "rules-long") == 0;

    show_rules(
        is_long ? g->community : "OpenRAC server",
        "play.example.org:7770",
        is_long ? RULES_LONG : RULES_SHORT,
        0
    );
    g_rules.official = !is_long;
    g_rules.changed = strcmp(wanted, "rules-changed") == 0;
    g_rules_frames = strcmp(wanted, "rules-failed") == 0 ? -40 : g_rules_frames;
    g_stage = strcmp(wanted, "rules-first") == 0 ? OPENRAC_FRONT_STAGE_NONE : g_stage;
}

static void fill_rules(openrac_front_state* state) {
    if (g_rules_frames != 0 && g_rules.id != 0) {
        const int failed = g_rules_frames < 0;

        g_rules_frames += failed ? 1 : -1;

        if (g_rules_frames == 0) {
            g_rules.state = failed ? OPENRAC_FRONT_RULES_FAILED : OPENRAC_FRONT_RULES_READY;
        }
    }

    state->rules = g_rules;
}

/* Shows the rules of the server `key` in the list. */
static void show_server_rules(uint64_t key, int review) {
    for (int n = 0; n < g->server_count; n++) {
        if (g->servers[n].key == key) {
            const unsigned flags = g->servers[n].flags;

            show_rules(g->servers[n].name, "play.example.org:7770", RULES_LONG, review);
            g_rules.official = (flags & OPENRAC_FRONT_SERVER_OFFICIAL) != 0;
        }
    }
}

/* ---- A room of 24 ---- */

#define FULL 24
#define FULL_TEAMS 10

static openrac_front_person g_crowd[FULL];
static openrac_front_result g_crowd_results[FULL];
static int g_draw;
static int g_no_clan, g_long_message; /* clan-none, clan-long */ /* nobody won */
static int g_few;  /* two players in a room of 24 */
static int g_full; /* 1: two teams, 2: no teams, 3: ten teams */

static void fill_crowd(void) {
    static const char* const NAMES[] = {"Captain Quark", "Mr. Zurkon", "WWWWWWWWWWWWWWWW", "Al",
                                        "xX_Tyhrranoid_Xx", "Żółć", "Merc 7", "Clank"};

    for (int n = 0; n < FULL; n++) {
        openrac_front_person* out = &g_crowd[n];
        openrac_front_result* result = &g_crowd_results[n];

        *out = g->people[n % g->people_count];
        *result = g->results[n % g->result_count];

        if (n >= g->people_count) {
            out->key = 500u + (uint64_t)n;
            out->session = 500 + n;
            out->flags = n % 3 != 0 ? OPENRAC_FRONT_READY : 0u;
            snprintf(out->name, sizeof out->name, "%s", NAMES[n % COUNT(NAMES)]);
        }

        out->slot = n;
        out->team = g_full == 3 ? n % FULL_TEAMS : n % 2;
        result->person = *out;
        result->team = g_full == 2 ? -1 : out->team;
        result->won = g_full == 2 ? n == 0 : out->team == 0;
    }
}

static void show_crowd(openrac_front_state* state) {
    if (g_full == 0) {
        return;
    }

    state->people = g_crowd;
    state->people_count = state->match.players = state->match.most = FULL;
    state->results = g_crowd_results;
    state->result_count = FULL;
    state->match.team_play = g_full != 2;
    state->match.teams = g_full == 3 ? FULL_TEAMS : 2;
    state->match.ready = 12;
}

/* Starts on the screen the variable names. */
static void start(const char* wanted) {
    static const struct {
        const char* name;
        int stage, screen;
    } SCREENS[] = {
        {"online", OPENRAC_FRONT_STAGE_MENU, OPENRAC_FRONT_ONLINE},
        {"servers", OPENRAC_FRONT_STAGE_MENU, OPENRAC_FRONT_SERVERS},
        {"find", OPENRAC_FRONT_STAGE_MENU, OPENRAC_FRONT_FIND},
        {"create", OPENRAC_FRONT_STAGE_MENU, OPENRAC_FRONT_CREATE},
        {"lobby", OPENRAC_FRONT_STAGE_MENU, OPENRAC_FRONT_LOBBY},
        {"staging", OPENRAC_FRONT_STAGE_ROOM, OPENRAC_FRONT_CLOSED},
        {"staging-map", OPENRAC_FRONT_STAGE_ROOM, OPENRAC_FRONT_CLOSED},
        {"loading", OPENRAC_FRONT_STAGE_LOADING, OPENRAC_FRONT_CLOSED},
        {"results", OPENRAC_FRONT_STAGE_RESULTS, OPENRAC_FRONT_CLOSED},
        {"results-draw", OPENRAC_FRONT_STAGE_RESULTS, OPENRAC_FRONT_CLOSED},
        {"staging-full", OPENRAC_FRONT_STAGE_ROOM, OPENRAC_FRONT_CLOSED},
        {"staging-two", OPENRAC_FRONT_STAGE_ROOM, OPENRAC_FRONT_CLOSED},
        {"staging-alone", OPENRAC_FRONT_STAGE_ROOM, OPENRAC_FRONT_CLOSED},
        {"staging-teams", OPENRAC_FRONT_STAGE_ROOM, OPENRAC_FRONT_CLOSED},
        {"loading-full", OPENRAC_FRONT_STAGE_LOADING, OPENRAC_FRONT_CLOSED},
        {"loading-alone", OPENRAC_FRONT_STAGE_LOADING, OPENRAC_FRONT_CLOSED},
        {"loading-teams", OPENRAC_FRONT_STAGE_LOADING, OPENRAC_FRONT_CLOSED},
        {"results-full", OPENRAC_FRONT_STAGE_RESULTS, OPENRAC_FRONT_CLOSED},
        {"results-alone", OPENRAC_FRONT_STAGE_RESULTS, OPENRAC_FRONT_CLOSED},
        {"results-teams", OPENRAC_FRONT_STAGE_RESULTS, OPENRAC_FRONT_CLOSED},
        {"friends", OPENRAC_FRONT_STAGE_MENU, OPENRAC_FRONT_FRIENDS},
        {"clan", OPENRAC_FRONT_STAGE_MENU, OPENRAC_FRONT_CLAN},
        {"clan-none", OPENRAC_FRONT_STAGE_MENU, OPENRAC_FRONT_CLAN},
        {"clan-long", OPENRAC_FRONT_STAGE_MENU, OPENRAC_FRONT_CLAN},
        {"stats", OPENRAC_FRONT_STAGE_MENU, OPENRAC_FRONT_STATS},
        {"settings", OPENRAC_FRONT_STAGE_MENU, OPENRAC_FRONT_SETTINGS},
        {"page", OPENRAC_FRONT_STAGE_MENU, OPENRAC_FRONT_PAGE},
        {"coop", OPENRAC_FRONT_STAGE_MENU, OPENRAC_FRONT_COOP},
        {"coop-host", OPENRAC_FRONT_STAGE_MENU, OPENRAC_FRONT_COOP_HOST},
        {"coop-staging", OPENRAC_FRONT_STAGE_ROOM, OPENRAC_FRONT_CLOSED},
        {"coop-waits", OPENRAC_FRONT_STAGE_ROOM, OPENRAC_FRONT_CLOSED},
    };

    g_stage = OPENRAC_FRONT_STAGE_MENU;
    say_all();

    for (int n = 0; n < COUNT(SCREENS); n++) {
        if (strcmp(wanted, SCREENS[n].name) == 0) {
            g_stage = SCREENS[n].stage;
            g_searching = 0;

            if (SCREENS[n].screen > OPENRAC_FRONT_ONLINE) {
                openrac_front_open(SCREENS[n].screen);
            }
        }
    }

    g_map_wait = strcmp(wanted, "staging-map") == 0;
    g_draw = strcmp(wanted, "results-draw") == 0;
    g_no_clan = strcmp(wanted, "clan-none") == 0;
    g_long_message = strcmp(wanted, "clan-long") == 0;
    g_few = strcmp(wanted, "staging-two") == 0;
    g_full = strstr(wanted, "-full") != NULL    ? 1
             : strstr(wanted, "-alone") != NULL ? 2
             : strstr(wanted, "-teams") != NULL ? 3
                                                : 0;
    start_rules(wanted);

    for (int n = 0; n < g->line_count; n++) {
        const openrac_front_demo_line* line = &g->lines[n];

        add_line(line->kind, line->flags, line->session, line->team, line->name, line->text);
    }
}

int openrac_front_demo(
    const openrac_front_demo_game* game, const char* wanted, openrac_front_state* state
) {
    static int started;

    g = game;

    if (wanted == NULL || wanted[0] == 0) {
        return 0;
    }

    memset(state, 0, sizeof *state);

    /* The front end follows the stage first: a screen can only be opened over the online menu. */
    if (started < 2) {
        started++;

        if (started == 2) {
            g_shown_map = map_of(g->games[0].map);

            /* The window resolves a settings demo against the tabs it can show this frame. */
            if (strncmp(wanted, "settings-", sizeof "settings-" - 1) == 0) {
                state->setting_demo = wanted;
                start("settings");
            } else {
                start(wanted);
            }
        }
    }

    g_frames++;
    g_searching -= g_searching > 0;
    state->stage = started < 2 ? OPENRAC_FRONT_STAGE_MENU : g_stage;
    state->can_chat = state->can_talk = state->social = 1;
    state->searching = g_searching > 0;
    state->filtered = 3;
    state->me = g->people[0];
    state->me.games = 412;
    state->me.wins = 231;
    state->losses = 181;
    state->ladder_size = 1284;

    openrac_front_link* link = &state->link;

    link->ping = 18;
    link->loss = 0;
    link->udp = link->secure = 1;
    link->players = 86;
    link->friend_games = 2;
    snprintf(link->server, sizeof link->server, "OpenRAC Europe");
    snprintf(link->region, sizeof link->region, "Frankfurt");
    snprintf(link->fingerprint, sizeof link->fingerprint, "A4:19:7C:02");

    openrac_front_match* match = &state->match;

    match->host = match->can_start = match->can_ready = match->team_play = 1;
    match->teams = 2;
    match->most = g->room_most;
    match->players = g->people_count;
    match->ready = 3 + g_ready;
    match->countdown = g_countdown < 0 ? -1 : (g_countdown + 59) / 60;
    match->map = g->first_map;
    match->map_wait = g_map_wait ? OPENRAC_FRONT_MAP_OWN : OPENRAC_FRONT_MAP_OTHERS;
    match->download = 87;
    match->minutes = 20;
    snprintf(match->name, sizeof match->name, "%s", g->room_name);
    copy(match->map_name, sizeof match->map_name, g->map_name(map_of(g->first_map)));
    copy(match->mode_name, sizeof match->mode_name, g->mode_name(0, 1));
    copy(match->rules, sizeof match->rules, g->games[0].rules);
    copy(match->voice, sizeof match->voice, openrac_say("Team only"));
    snprintf(match->host_name, sizeof match->host_name, "%s", g->people[0].name);
    copy(match->team_names[0], sizeof match->team_names[0], openrac_say("Blue"));
    copy(match->team_names[1], sizeof match->team_names[1], openrac_say("Red"));

    /* The host's countdown runs out into the results, and those lead back to the room. */
    if (g_countdown > 0 && --g_countdown == 0) {
        g_countdown = -1;
        g_stage = OPENRAC_FRONT_STAGE_RESULTS;
    }

    g->people[0].flags &= ~(uint32_t)OPENRAC_FRONT_READY;
    g->people[0].flags |= g_ready ? OPENRAC_FRONT_READY : 0;
    g->people[1].flags &= ~(uint32_t)OPENRAC_FRONT_TALKING;
    g->people[1].flags |= g_frames / 90 % 2 ? OPENRAC_FRONT_TALKING : 0;

    for (int n = 0; n < g->result_count; n++) {
        g->results[n].person = g->people[g->result_people[n]];
    }

    snprintf(state->motd, sizeof state->motd, "%s", g->motd);
    state->friends = g->friends;
    state->friend_count = g->friend_count;
    state->servers = g->servers;
    state->server_count = g->server_count;
    state->games = g->games;
    state->game_count = state->searching ? 0 : g->game_count;
    link->games = state->game_count;
    fill_rules(state);
    state->rooms = g->rooms;
    state->room_count = g->room_count;
    state->people = g->people;
    state->people_count = g->people_count;
    state->recent = g->people + 2;
    state->recent_count = 4;
    state->blocked = g->people + 5;
    state->blocked_count = 1;
    state->clan = g->friends;
    state->clan_count = 4;
    snprintf(state->clan_name, sizeof state->clan_name, "%s", g_no_clan ? "" : "Q Force");
    snprintf(state->clan_tag, sizeof state->clan_tag, "QFRC");
    snprintf(
        state->clan_message,
        sizeof state->clan_message,
        "Practice on Thursday, 19:00. Bring a microphone.%s",
        g_long_message ? " On Saturday we play the Conquest cup: be here at 20:00, and tell the"
                         " others if you cannot come. Good luck, Q Force!"
                       : ""
    );
    state->clan_leader = 1;
    state->lines = g_lines;
    state->line_count = g_line_count;
    g->fill(state);
    openrac_front_fill_settings(state);
    state->facts = g->facts;
    state->fact_count = g->fact_count;
    state->fact_pages = g->fact_pages;
    state->fact_page_count = g->fact_page_count;
    state->ranks = g->ranks;
    state->rank_count = g->rank_count;
    state->boards = g->boards;
    state->board_count = g->board_count;
    state->results = g->results;
    state->result_count = g->result_count;

    if (g_few) {
        state->people_count = match->players = 2;
        match->ready = g_ready;
        match->most = 24;
    }

    if (g_full != 0) {
        fill_crowd();
        show_crowd(state);
    }

    for (int n = 0; n < g->head_count; n++) {
        state->result_heads[n] = g->heads[n];
    }

    openrac_say_with(
        state->result_title,
        sizeof state->result_title,
        g_full == 2 ? "{0} wins" : "{0} team wins",
        (const char* const[]){g_full == 2 ? g_crowd[0].name : match->team_names[0], NULL}
    );

    if (g_draw) {
        snprintf(state->result_title, sizeof state->result_title, "%s", openrac_say("DRAW"));

        for (int n = 0; n < state->result_count; n++) {
            g_crowd_results[n] = state->results[n];
            g_crowd_results[n].won = 0;
        }

        state->results = g_crowd_results;
    }

    state->skins = g->skins;
    state->skin_ids = g->skin_ids;
    state->skin_count = g->skin_count;
    state->result_icons = 1;
    state->reasons = g_reasons;
    state->reason_count = COUNT(g_reasons);
    snprintf(state->report_issuer, sizeof state->report_issuer, "OpenRAC");

    /* A demonstration runs without the live chat client. */
    for (int n = 0; n < COUNT(state->quick); n++) {
        state->quick[n] = mp_text_quick(0, mp_text_quick_slot(MP_QUICK_LOBBY, n));
    }

    copy(state->goal, sizeof state->goal, openrac_say(g->goal));
    state->terms = g->terms;
    state->term_count = g->term_count;
    state->weapon_count = g->weapons;
    state->weapons_on = g->weapons_on;

    for (int n = 0; n < state->weapon_count; n++) {
        state->weapon_pictures[n] = g->weapon_picture(n);
    }

    /* CREATE GAME shows the map of the game being made. */
    if (openrac_front_screen() != OPENRAC_FRONT_CREATE) {
        state->map_picture = g->map_picture(g_shown_map);
        state->map_plan = g->map_plan != NULL ? g->map_plan(g_shown_map) : 0;
    }

    return 1;
}

void openrac_front_demo_command(const openrac_front_command* command) {
    switch (command->kind) {
        case OPENRAC_FRONT_DO_SHOW_MAP:
            for (int n = 0; n < g->game_count; n++) {
                if (g->games[n].key == command->key) {
                    g_shown_map = map_of(g->games[n].map);
                }
            }

            break;
        case OPENRAC_FRONT_DO_ANSWER_RULES:
            memset(&g_rules, 0, sizeof g_rules);
            g_stage = g_stage == OPENRAC_FRONT_STAGE_NONE ? OPENRAC_FRONT_STAGE_MENU : g_stage;
            break;
        case OPENRAC_FRONT_DO_SHOW_RULES:
        case OPENRAC_FRONT_DO_CONNECT:
            show_server_rules(command->key, command->kind == OPENRAC_FRONT_DO_SHOW_RULES);
            break;
        case OPENRAC_FRONT_DO_ADD_SERVER:
            show_rules(command->text, command->text, RULES_SHORT, 0);
            break;
        case OPENRAC_FRONT_DO_REFRESH:
            g_searching = 40;
            break;
        case OPENRAC_FRONT_DO_CREATE_STEP:
        case OPENRAC_FRONT_DO_CREATE_TEXT:
        case OPENRAC_FRONT_DO_FILTER:
        case OPENRAC_FRONT_DO_SETTING:
        case OPENRAC_FRONT_DO_SETTING_TEXT:
            g->command(command);
            break;
        case OPENRAC_FRONT_DO_JOIN_GAME:
        case OPENRAC_FRONT_DO_CREATE_GAME:
        case OPENRAC_FRONT_DO_QUICK_MATCH:
        case OPENRAC_FRONT_DO_JOIN_PERSON:
        case OPENRAC_FRONT_DO_COOP_HOST:
        case OPENRAC_FRONT_DO_COOP_JOIN:
            g_stage = OPENRAC_FRONT_STAGE_ROOM;
            break;
        case OPENRAC_FRONT_DO_READY:
            if (g_stage == OPENRAC_FRONT_STAGE_RESULTS) {
                g_stage = OPENRAC_FRONT_STAGE_ROOM;
            } else {
                g_ready = !g_ready;
            }

            break;
        case OPENRAC_FRONT_DO_START:
            g_countdown = g_countdown < 0 ? 5 * 60 : -1;
            break;
        case OPENRAC_FRONT_DO_LEAVE_GAME:
            g_countdown = -1;
            g_stage = OPENRAC_FRONT_STAGE_MENU;
            break;
        case OPENRAC_FRONT_DO_TEAM:
            g->people[0].team = command->value;
            break;
        case OPENRAC_FRONT_DO_SKIN:
            for (int n = 0; n < g->skin_count; n++) {
                if (g->skin_ids[n] == command->value) {
                    g->people[0].skin = command->value;
                    snprintf(g->people[0].skin_name, sizeof g->people[0].skin_name, "%s", g->skins[n]);
                }
            }

            break;
        case OPENRAC_FRONT_DO_SAY:
            add_line(
                command->id ? OPENRAC_FRONT_LINE_TEAM : OPENRAC_FRONT_LINE_CHAT,
                OPENRAC_FRONT_SELF,
                201,
                g->people[0].team,
                g->people[0].name,
                command->text
            );
            break;
        case OPENRAC_FRONT_DO_WHISPER:
            add_line(
                OPENRAC_FRONT_LINE_WHISPER_SENT,
                OPENRAC_FRONT_SELF,
                201,
                0,
                g->people[0].name,
                command->text
            );
            break;
        case OPENRAC_FRONT_DO_ROOM:
            for (int n = 0; n < g->room_count; n++) {
                g->rooms[n].here = g->rooms[n].id == command->id;
            }

            break;
        case OPENRAC_FRONT_DO_FAVOURITE:
            for (int n = 0; n < g->server_count; n++) {
                if (g->servers[n].key == command->key) {
                    g->servers[n].flags &= ~(uint32_t)OPENRAC_FRONT_SERVER_FAVOURITE;
                    g->servers[n].flags |= command->value ? OPENRAC_FRONT_SERVER_FAVOURITE : 0;
                }
            }

            break;
        default:
            break;
    }
}

void openrac_front_demo_say(char* text, size_t size) {
    say_list(text, size);
}
