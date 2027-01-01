/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * TEST ONLY, off unless OPENRAC_RAC4_FRONT_DEMO=SCREEN is set: a made-up server for the online
 * front end, so every screen can be tried and photographed without one. SCREEN is the screen to
 * start on (online, servers, find, create, lobby, staging, results, friends, clan, stats,
 * settings and more: openrac/mp_front_demo.h, which does the work). This file is what the server has.
 * The options of a new game, the filters and the settings are the real ones. */
#include "openrac/mp_front_demo.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "mp_front.h"
#include "mpui/words.h"
#include "openrac/host_env.h"
#include "openrac/mp_front_settings.h"

#define COUNT(list) ((int)(sizeof(list) / sizeof((list)[0])))
static openrac_front_person g_friends[] = {
    {.key = 11,
     .session = 211,
     .ping = 24,
     .platform = 0,
     .input = 0,
     .rank = 12,
     .team = 0,
     .volume = 100,
     .games = 38,
     .wins = 21,
     .flags = OPENRAC_FRONT_IS_FRIEND | OPENRAC_FRONT_ONLINE_NOW | OPENRAC_FRONT_JOINABLE,
     .name = "Skrunch",
     .tag = "7F3A",
     .clan = "QFRC",
     .where = "Catacrom Graveyard, Conquest",
     .platform_name = "Windows",
     .version = "1.9.0"},
    {.key = 12,
     .session = 212,
     .ping = 41,
     .platform = 1,
     .input = 1,
     .rank = 48,
     .team = 1,
     .volume = 100,
     .games = 12,
     .wins = 7,
     .flags = OPENRAC_FRONT_IS_FRIEND | OPENRAC_FRONT_ONLINE_NOW,
     .name = "Małgosia",
     .tag = "19C2",
     .where = "Lobby",
     .platform_name = "Linux",
     .version = "1.9.0"},
    {.key = 13,
     .session = 213,
     .ping = 88,
     .platform = 3,
     .input = 5,
     .rank = 130,
     .team = 0,
     .volume = 80,
     .games = 4,
     .wins = 1,
     .flags = OPENRAC_FRONT_IS_FRIEND | OPENRAC_FRONT_ONLINE_NOW | OPENRAC_FRONT_JOINABLE,
     .name = "Scorpio",
     .tag = "A04E",
     .clan = "DZO",
     .where = "Dark Cathedral, Deathmatch",
     .platform_name = "Android",
     .version = "1.9.0"},
    {.key = 14,
     .session = 0,
     .ping = -1,
     .platform = 2,
     .input = 4,
     .rank = 5,
     .team = -1,
     .games = 61,
     .wins = 40,
     .flags = OPENRAC_FRONT_IS_FRIEND,
     .name = "Helga",
     .tag = "52BB",
     .clan = "QFRC",
     .platform_name = "macOS",
     .seen = "{0} days ago"},
    {.key = 15,
     .session = 0,
     .ping = -1,
     .platform = OPENRAC_FRONT_NO_CARD,
     .rank = 0,
     .team = -1,
     .games = 3,
     .wins = 0,
     .flags = OPENRAC_FRONT_IS_FRIEND,
     .name = "Slim",
     .tag = "0D91",
     .seen = "{0} weeks ago"},
    {.key = 16,
     .session = 0,
     .ping = -1,
     .platform = 0,
     .input = 3,
     .rank = 0,
     .team = -1,
     .games = -1,
     .wins = -1,
     .flags = OPENRAC_FRONT_REQUESTED | OPENRAC_FRONT_ONLINE_NOW,
     .name = "Jürgen_88",
     .tag = "C7E0",
     .seen = "Just now"},
};

static openrac_front_person g_people[] = {
    {.key = 1,
     .session = 201,
     .slot = 0,
     .ping = 18,
     .platform = 0,
     .input = 1,
     .rank = 31,
     .team = 0,
     .skin = 0,
     .volume = 100,
     .games = -1,
     .wins = -1,
     .flags = OPENRAC_FRONT_SELF | OPENRAC_FRONT_HOST | OPENRAC_FRONT_CAN_TALK,
     .name = "Veradictus",
     .tag = "3B10",
     .clan = "QFRC",
     .where = "Lobby",
     .platform_name = "Windows",
     .version = "1.9.0",
     .skin_name = "Ratchet"},
    {.key = 11,
     .session = 211,
     .slot = 1,
     .ping = 24,
     .platform = 0,
     .input = 0,
     .rank = 12,
     .team = 0,
     .skin = 3,
     .volume = 100,
     .games = 38,
     .wins = 21,
     .flags = OPENRAC_FRONT_IS_FRIEND | OPENRAC_FRONT_READY | OPENRAC_FRONT_CAN_TALK
              | OPENRAC_FRONT_TALKING,
     .powers = 0x3F,
     .name = "Skrunch",
     .tag = "7F3A",
     .clan = "QFRC",
     .where = "Lobby",
     .platform_name = "Windows",
     .version = "1.9.0",
     .skin_name = "Eviscerator"},
    {.key = 12,
     .session = 212,
     .slot = 2,
     .ping = 41,
     .platform = 1,
     .input = 1,
     .rank = 48,
     .team = 1,
     .skin = 5,
     .volume = 100,
     .games = 12,
     .wins = 7,
     .flags = OPENRAC_FRONT_IS_FRIEND | OPENRAC_FRONT_READY | OPENRAC_FRONT_CAN_TALK,
     .powers = 0x3F,
     .name = "Małgosia",
     .tag = "19C2",
     .where = "Lobby",
     .platform_name = "Linux",
     .version = "1.9.0",
     .skin_name = "Shellshock"},
    {.key = 21,
     .session = 221,
     .slot = 3,
     .ping = 132,
     .platform = 3,
     .input = 5,
     .rank = 0,
     .team = 1,
     .skin = 8,
     .volume = 100,
     .games = -1,
     .wins = -1,
     .flags = OPENRAC_FRONT_GUEST | OPENRAC_FRONT_MUTED_CHAT,
     .powers = 0x3F,
     .name = "Guest 4471",
     .tag = "E1E1",
     .where = "Lobby",
     .platform_name = "Android",
     .version = "1.8.4",
     .skin_name = "Battle Bot"},
    {.key = 22,
     .session = 222,
     .slot = 4,
     .ping = 63,
     .platform = 2,
     .input = 4,
     .rank = 77,
     .team = 0,
     .skin = 2,
     .volume = 100,
     .games = 2,
     .wins = 1,
     .flags = OPENRAC_FRONT_ADMIN | OPENRAC_FRONT_READY | OPENRAC_FRONT_CAN_TALK,
     .powers = 0x3F,
     .name = "Slugha",
     .tag = "9A4C",
     .clan = "VOX",
     .where = "Lobby",
     .platform_name = "macOS",
     .version = "1.9.0",
     .skin_name = "Slugha"},
    {.key = 23,
     .session = 223,
     .slot = 5,
     .ping = 245,
     .platform = OPENRAC_FRONT_NO_CARD,
     .rank = 204,
     .team = 1,
     .skin = 1,
     .volume = 100,
     .games = -1,
     .wins = -1,
     .flags = OPENRAC_FRONT_LOADING,
     .download = 42,
     .powers = 0x3F,
     .name = "ninja_bot",
     .tag = "2F70",
     .where = "Lobby",
     .skin_name = "DreadBot"},
};

static openrac_front_server g_servers[] = {
    {.key = 101,
     .flags = OPENRAC_FRONT_SERVER_HERE | OPENRAC_FRONT_SERVER_OFFICIAL
              | OPENRAC_FRONT_SERVER_FAVOURITE | OPENRAC_FRONT_SERVER_FRIENDS
              | OPENRAC_FRONT_SERVER_VOICE | OPENRAC_FRONT_SERVER_RANKED,
     .players = 86,
     .capacity = 256,
     .games = 14,
     .ping = 18,
     .friends = 3,
     .admins = 2,
     .name = "OpenRAC Europe",
     .region = "Frankfurt",
     .offers = "Conquest, CTF, Deathmatch",
     .about =
         "The official server for Europe. Ranked games, voice chat and moderators at every hour."},
    {.key = 102,
     .flags =
         OPENRAC_FRONT_SERVER_OFFICIAL | OPENRAC_FRONT_SERVER_VOICE | OPENRAC_FRONT_SERVER_RANKED,
     .players = 41,
     .capacity = 256,
     .games = 6,
     .ping = 109,
     .friends = 0,
     .admins = 1,
     .name = "OpenRAC America",
     .region = "Montreal",
     .offers = "Conquest, CTF, Deathmatch",
     .about = "The official server for the Americas."},
    {.key = 103,
     .flags = OPENRAC_FRONT_SERVER_OWN | OPENRAC_FRONT_SERVER_RECENT | OPENRAC_FRONT_SERVER_FRIENDS,
     .players = 12,
     .capacity = 32,
     .games = 2,
     .ping = 46,
     .friends = 1,
     .admins = -1,
     .name = "DreadZone Nights",
     .region = "Warsaw",
     .offers = "Conquest",
     .about = "Long Conquest games every evening. Be nice."},
    {.key = 104,
     .flags = OPENRAC_FRONT_SERVER_OWN | OPENRAC_FRONT_SERVER_LOCKED,
     .players = 8,
     .capacity = 16,
     .games = 1,
     .ping = 72,
     .friends = 0,
     .admins = -1,
     .name = "Shaar practice",
     .region = "London",
     .offers = "CTF"},
    {.key = 105,
     .flags = OPENRAC_FRONT_SERVER_OWN | OPENRAC_FRONT_SERVER_AWAY | OPENRAC_FRONT_SERVER_RECENT,
     .capacity = 32,
     .ping = -1,
     .admins = -1,
     .name = "Stygia LAN",
     .region = "",
     .offers = ""},
};

static openrac_front_game g_games[] = {
    {.key = 301,
     .flags = OPENRAC_FRONT_GAME_FRIENDS | OPENRAC_FRONT_GAME_VOICE | OPENRAC_FRONT_GAME_TRUSTED,
     .map = 42,
     .mode = MODE_CONQUEST,
     .players = 6,
     .most = 10,
     .ping = 24,
     .minutes = 20,
     .seated = 6,
     .name = "Graveyard shift",
     .host = "Skrunch",
     .map_name = "Catacrom Graveyard",
     .mode_name = "Conquest",
     .rules = "All weapons, vehicles",
     .people = {"Skrunch", "Rivet", "Kit", "Plumber", "Zurgo", "Nadiya"}},
    {.key = 302,
     .flags = OPENRAC_FRONT_GAME_LOCKED,
     .map = 44,
     .mode = MODE_CAPTURE_THE_FLAG,
     .players = 4,
     .most = 8,
     .ping = 38,
     .minutes = 15,
     .seated = 4,
     .name = "Clan practice",
     .host = "Helga",
     .map_name = "Sarathos Swamp",
     .mode_name = "CTF",
     .rules = "All weapons, no vehicles",
     .people = {"Helga", "Slim", "Sasha", "Al"}},
    {.key = 303,
     .flags = OPENRAC_FRONT_GAME_FULL | OPENRAC_FRONT_GAME_STARTED,
     .map = 45,
     .mode = MODE_DEATHMATCH,
     .players = 8,
     .most = 8,
     .ping = 51,
     .minutes = 10,
     .seated = 8,
     .name = "Deathmatch 24/7",
     .host = "Slugha",
     .map_name = "Dark Cathedral",
     .mode_name = "Deathmatch",
     .rules = "All weapons",
     .people = {"Slugha", "Scorpio", "Lawrence", "Courtney", "Max", "Otto", "Ace", "Vox"}},
    {.key = 304,
     .flags = OPENRAC_FRONT_GAME_KEYS,
     .map = 46,
     .mode = MODE_CONQUEST,
     .players = 2,
     .most = 6,
     .ping = 96,
     .minutes = 30,
     .seated = 2,
     .name = "Keyboard only",
     .host = "mouse_main",
     .map_name = "Temple of Shaar",
     .mode_name = "Conquest",
     .rules = "All weapons, no vehicles",
     .people = {"mouse_main", "Żaneta"}},
    {.key = 305,
     .flags = OPENRAC_FRONT_GAME_REFUSED,
     .map = 41,
     .mode = MODE_DEATHMATCH,
     .players = 5,
     .most = 24,
     .ping = 188,
     .minutes = 0,
     .seated = 5,
     .name = "Tower free for all",
     .reason = "Ping too high.",
     .host = "Ace",
     .map_name = "Battledome Tower",
     .mode_name = "Deathmatch",
     .rules = "All weapons",
     .people = {"Ace", "Hardlight", "Shellshock", "Juanita", "Dan"}},
};

static openrac_front_room g_rooms[] = {
    {.id = 1, .players = 34, .most = 64, .here = 1, .name = "General"},
    {.id = 2, .players = 12, .most = 64, .name = "Looking for a game"},
    {.id = 3, .players = 7, .most = 64, .name = "Polski"},
    {.id = 4, .players = 0, .most = 64, .name = "Tournaments"},
};

static openrac_front_fact g_facts[] = {
    {0, "OVERALL", ""},
    {0, "Games played", "412"},
    {0, "Wins", "231"},
    {0, "Kills", "3904"},
    {0, "Deaths", "3120"},
    {0, "Time played", "96 h"},
    {0, "CONQUEST", ""},
    {0, "Wins", "140"},
    {0, "Nodes taken", "812"},
    {0, "Kills", "96"},
    {1, "DUAL VIPERS", ""},
    {1, "Kills", "820"},
    {1, "Deaths", "610"},
    {1, "MAGMA CANNON", ""},
    {1, "Kills", "744"},
    {1, "Deaths", "502"},
};

static openrac_front_board g_boards[] = {{0, "OVERALL", 0}, {1, "CONQUEST", 0}, {4, "CLANS", 1}};

static const openrac_front_rank RANKS[] = {
    {1, 1, 0, "Helga", "QFRC", "2140", "512 - 201"},
    {2, 2, 0, "Ace", "VOX", "2091", "498 - 240"},
    {3, 3, OPENRAC_FRONT_IS_FRIEND, "Skrunch", "QFRC", "1988", "402 - 233"},
    {4, 4, 0, "Zurgo", "", "1902", "377 - 251"},
    {5, 31, OPENRAC_FRONT_SELF, "Veradictus", "QFRC", "1540", "231 - 181"},
};

static openrac_front_result g_results[] = {
    {.team = 0, .won = 1, .cells = {"24", "9", "3", "2"}},
    {.team = 0, .won = 1, .cells = {"18", "12", "5", "1"}},
    {.team = 0, .won = 1, .cells = {"11", "14", "2", "0"}},
    {.team = 1, .cells = {"20", "15", "1", "0"}},
    {.team = 1, .cells = {"12", "17", "0", "0"}},
    {.team = 1, .cells = {"4", "21", "0", "0"}},
};
static const int RESULT_PEOPLE[] = {0, 1, 4, 2, 5, 3};

static openrac_front_fact g_terms[8];

static const char* g_fact_pages[] = {"OVERVIEW", "WEAPONS"};
static const char* g_heads[] = {"column|KILLS", "column|DEATHS", "column|NODES", "column|SUICIDES"};
static const char* g_skins[MP_SKINS];
static int32_t g_skin_ids[MP_SKINS];

static const openrac_front_demo_line LINES[] = {
    {OPENRAC_FRONT_LINE_SYSTEM, 0, 0, -1, "", "Conquest cup tonight at eight."},
    {OPENRAC_FRONT_LINE_CHAT, OPENRAC_FRONT_IS_FRIEND, 211, 0, "Skrunch", "one more on Catacrom?"},
    {OPENRAC_FRONT_LINE_CHAT, 0, 221, 1, "Guest 4471", "first time here, how do I take a node?"},
    {OPENRAC_FRONT_LINE_CHAT,
     OPENRAC_FRONT_ADMIN,
     222,
     0,
     "Slugha",
     "stand at it with your Hacker Ray out, and shoot the turrets first or they will send you back "
     "to your base every time"},
    {OPENRAC_FRONT_LINE_WHISPER,
     OPENRAC_FRONT_IS_FRIEND,
     212,
     1,
     "Małgosia",
     "zagramy razem w drużynie?"},
    {OPENRAC_FRONT_LINE_CHAT, OPENRAC_FRONT_SELF, 201, 0, "Veradictus", "yes, starting it now"},
};

/* The rules' names on LOADING and the skins'. */
static void say_names(void) {
    struct rac4_front_new game;

    rac4_front_new_game(&game, NULL);
    rac4_front_terms(g_terms, COUNT(g_terms), game.mode, game.rules);

    for (int n = 0; n < MP_SKINS; n++) {
        g_skins[n] = rac4_front_skin_name(n);
        g_skin_ids[n] = n;
    }
}

static int map_picture(int map) {
    return RAC4_FRONT_MAP_PHOTO + map;
}

static int weapon_picture(int n) {
    return RAC4_FRONT_WEAPON + n;
}

static void fill(openrac_front_state* state) {
    for (int n = 0; n < COUNT(g_games); n++) {
        g_games[n].plan = rac4_front_plan(map_picture(rac4_front_map_of(g_games[n].map)));
    }

    rac4_front_fill_filters(state);
    rac4_front_fill_create(state);
}

static void take(const openrac_front_command* command) {
    switch (command->kind) {
        case OPENRAC_FRONT_DO_CREATE_STEP:
            rac4_front_create_step(command->id, command->value);
            break;
        case OPENRAC_FRONT_DO_CREATE_TEXT:
            rac4_front_create_text(command->id, command->text);
            break;
        case OPENRAC_FRONT_DO_FILTER:
            rac4_front_filter(command->id, command->value);
            break;
        default:
            openrac_front_settings_command(command);
            break;
    }
}

static const openrac_front_demo_game GAME = {
    .friends = g_friends,
    .friend_count = COUNT(g_friends),
    .people = g_people,
    .people_count = COUNT(g_people),
    .servers = g_servers,
    .server_count = COUNT(g_servers),
    .games = g_games,
    .game_count = COUNT(g_games),
    .rooms = g_rooms,
    .room_count = COUNT(g_rooms),
    .facts = g_facts,
    .fact_count = COUNT(g_facts),
    .terms = g_terms,
    .term_count = COUNT(g_terms),
    .boards = g_boards,
    .board_count = COUNT(g_boards),
    .ranks = RANKS,
    .rank_count = COUNT(RANKS),
    .results = g_results,
    .result_count = COUNT(g_results),
    .result_people = RESULT_PEOPLE,
    .heads = g_heads,
    .head_count = COUNT(g_heads),
    .fact_pages = g_fact_pages,
    .fact_page_count = COUNT(g_fact_pages),
    .skins = g_skins,
    .skin_ids = g_skin_ids,
    .skin_count = MP_SKINS,
    .lines = LINES,
    .line_count = COUNT(LINES),
    .first_map = 42,
    .room_most = MP_ROOM_LIMIT,
    .weapons = RAC4_WEAPONS,
    .weapons_on = 0xDF,
    .room_name = "Graveyard shift",
    .motd =
        "Welcome to OpenRAC Europe. Saturday 20:00: Conquest cup, sign up in Tournaments. Play fair "
        "and be nice to new players.",
    .goal = "Turn the nodes on the map to your team's side. Each one you hold earns bolts.",
    .say = say_names,
    .map_name = rac4_front_map_name,
    .map_of = rac4_front_map_of,
    .mode_name = rac4_front_mode_name,
    .map_picture = map_picture,
    .community = "DreadZone Nights",
    .weapon_picture = weapon_picture,
    .fill = fill,
    .command = take,
};

/* ---- The campaign with others ---- */

enum {
    COOP_DIFFICULTY,
    COOP_MOST,
    COOP_ACCESS,
    COOP_OPTIONS
};

static openrac_front_coop_game g_coop_games[] = {
    {.key = 401,
     .flags = OPENRAC_FRONT_GAME_FRIENDS,
     .ping = 24,
     .difficulty = 2,
     .players = 2,
     .most = 4,
     .planet = {.level = 6},
     .host = "Skrunch"},
    {.key = 402,
     .flags = OPENRAC_FRONT_GAME_STARTED,
     .ping = 38,
     .difficulty = 0,
     .players = 3,
     .most = 4,
     .planet = {.level = 2},
     .host = "Plumber"},
    {.key = 403,
     .ping = 61,
     .difficulty = 3,
     .players = 1,
     .most = 2,
     .planet = {.level = 5},
     .host = "xX_Tyhrranoid_Xx"},
    {.key = 404,
     .flags = OPENRAC_FRONT_GAME_REFUSED,
     .ping = 212,
     .difficulty = 1,
     .players = 1,
     .most = 3,
     .planet = {.level = 13},
     .host = "Ace",
     .reason = "Needs the European game"},
    {.key = 405,
     .ping = 47,
     .difficulty = 4,
     .players = 2,
     .most = 3,
     .planet = {.level = 14},
     .host = "Nadiya"},
};
static const int COOP_MISSIONS[] = {0, 1, 3, 2, 0};

static openrac_front_save g_coop_saves[] = {
    {.used = 1,
     .difficulty = -1,
     .planet = {.level = 6},
     .bolts = "148,250",
     .saved = "12/24/2026 21:40"},
    {.used = 1,
     .difficulty = -1,
     .planet = {.level = 10},
     .bolts = "1,204,900",
     .saved = "12/20/2026 18:05"},
    {.used = 1,
     .difficulty = -1,
     .planet = {.level = 2},
     .bolts = "9,315",
     .saved = "11/30/2026 09:12"},
    {.used = 0},
};
static openrac_front_mission g_coop_missions[8];
static openrac_front_option g_coop_options[COOP_OPTIONS];
static int g_coop_room, g_coop_most = 4, g_coop_save, g_coop_difficulty = 2, g_coop_access,
                        g_coop_mission = 1;

static void fill_coop_options(openrac_front_coop* coop) {
    static const char* const ACCESS[] = {"Friends", "With the code", "Everyone"};
    openrac_front_option* const hard = &g_coop_options[COOP_DIFFICULTY];
    openrac_front_option* const most = &g_coop_options[COOP_MOST];
    openrac_front_option* const access = &g_coop_options[COOP_ACCESS];

    *hard = (openrac_front_option){.id = COOP_DIFFICULTY, .enabled = 1};
    rac4_front_copy(hard->label, sizeof hard->label, openrac_say("DIFFICULTY"));
    rac4_front_copy(hard->value, sizeof hard->value, rac4_front_difficulty(g_coop_difficulty));
    rac4_front_copy(
        hard->help,
        sizeof hard->help,
        openrac_say(
            "How hard the campaign is for all of you. You can change it before every mission."
        )
    );
    *most = (openrac_front_option){.id = COOP_MOST, .enabled = 1};
    rac4_front_copy(most->label, sizeof most->label, openrac_say("PLAYERS"));
    snprintf(most->value, sizeof most->value, "%d", g_coop_most);
    rac4_front_copy(
        most->help,
        sizeof most->help,
        openrac_say("How many can play, you included. A free seat can be taken later too.")
    );
    *access = (openrac_front_option){.id = COOP_ACCESS, .enabled = 1};
    rac4_front_copy(access->label, sizeof access->label, openrac_say("WHO MAY JOIN"));
    rac4_front_copy(access->value, sizeof access->value, openrac_say(ACCESS[g_coop_access]));
    rac4_front_copy(
        access->help,
        sizeof access->help,
        openrac_say("Decides who sees your game in their list. Anyone with the code can join.")
    );
    coop->options = g_coop_options;
    coop->option_count = COOP_OPTIONS;
}

/* The made-up campaigns, and a room of one for the screens that are in it. */
static void fill_coop(openrac_front_state* state, const char* wanted) {
    static openrac_front_person people[4];
    static int started;
    openrac_front_coop* const coop = &state->coop;

    if (!started) {
        started = 1;
        g_coop_room = strcmp(wanted, "coop-staging") == 0 || strcmp(wanted, "coop-waits") == 0;

        for (int n = 0; n < COUNT(g_coop_games); n++) {
            openrac_front_coop_game* const game = &g_coop_games[n];
            openrac_front_mission missions[8];
            const int count = rac4_front_missions(missions, COUNT(missions), game->planet.level);

            rac4_front_planet(&game->planet, game->planet.level);
            rac4_front_copy(game->reason, sizeof game->reason, openrac_say(game->reason));

            if (COOP_MISSIONS[n] < count) {
                memcpy(game->mission, missions[COOP_MISSIONS[n]].name, sizeof game->mission);
            }
        }
        for (int n = 0; n < COUNT(g_coop_saves); n++) {
            rac4_front_planet(&g_coop_saves[n].planet, g_coop_saves[n].planet.level);
        }
    }

    coop->offered = 1;
    coop->room = g_coop_room;
    coop->games = g_coop_games;
    coop->game_count = COUNT(g_coop_games);
    coop->saves = g_coop_saves;
    coop->save_count = COUNT(g_coop_saves);
    coop->save = g_coop_save;
    fill_coop_options(coop);
    rac4_front_planet(&coop->planet, g_coop_save < 0 ? 1 : g_coop_saves[g_coop_save].planet.level);
    coop->difficulty = g_coop_difficulty;

    for (int n = 0; n < OPENRAC_FRONT_DIFFICULTIES; n++) {
        coop->difficulties[n] = rac4_front_difficulty(n);
    }

    rac4_front_difficulty_about(
        coop->difficulty_about, sizeof coop->difficulty_about, g_coop_difficulty
    );
    coop->missions = g_coop_missions;
    coop->mission_count =
        rac4_front_missions(g_coop_missions, COUNT(g_coop_missions), coop->planet.level);
    coop->mission = g_coop_mission;

    for (int n = 0; n < coop->mission_count; n++) {
        g_coop_missions[n].stars = n < 3 ? 3 - n : 0;
        g_coop_missions[n].open = n < 5;
    }

    memcpy(coop->code, "K7RQ", 5);
    /* Staging spells out the short Friends option. The other labels already fit. */
    rac4_front_copy(
        coop->access,
        sizeof coop->access,
        g_coop_access == 0 ? openrac_say("Friends only") : g_coop_options[COOP_ACCESS].value
    );

    if (g_coop_room && state->stage == OPENRAC_FRONT_STAGE_ROOM) {
        const int alone = strcmp(wanted, "coop-waits") == 0;

        memcpy(people, state->people, sizeof people);
        state->match.ready = 0;
        state->people = people;
        state->people_count = state->match.players = alone ? 1 : g_coop_most;
        state->match.most = g_coop_most;
        state->match.team_play = 0;

        for (int n = 0; n < state->people_count; n++) {
            people[n].team = n < 2 ? 1 - n : n; /* the colours of the campaign's HUDs */
            state->match.ready += (people[n].flags & OPENRAC_FRONT_READY) != 0;
        }

        state->match.map_wait = OPENRAC_FRONT_MAP_HERE;
    }
}

static void take_coop(const openrac_front_command* command) {
    switch (command->kind) {
        case OPENRAC_FRONT_DO_COOP_HOST:
        case OPENRAC_FRONT_DO_COOP_JOIN:
            g_coop_room = 1;
            break;
        case OPENRAC_FRONT_DO_JOIN_GAME:
        case OPENRAC_FRONT_DO_CREATE_GAME:
        case OPENRAC_FRONT_DO_QUICK_MATCH:
        case OPENRAC_FRONT_DO_LEAVE_GAME:
            g_coop_room = 0;
            break;
        case OPENRAC_FRONT_DO_COOP_SAVE:
            g_coop_save = command->value;
            g_coop_mission = 0;
            break;
        case OPENRAC_FRONT_DO_COOP_MISSION:
            g_coop_mission = command->id;
            break;
        case OPENRAC_FRONT_DO_COOP_STEP:
            if (command->id == COOP_DIFFICULTY) {
                g_coop_difficulty = (g_coop_difficulty + command->value + 5) % 5;
            } else if (command->id == COOP_MOST) {
                g_coop_most = 2 + (g_coop_most - 2 + command->value + 3) % 3;
            } else {
                g_coop_access = (g_coop_access + command->value + 3) % 3;
            }

            break;
        default:
            break;
    }
}

int rac4_front_demo(openrac_front_state* state) {
    const char* const wanted = openrac_env_string("OPENRAC_RAC4_FRONT_DEMO");
    const int shown = openrac_front_demo(&GAME, wanted, state);

    if (shown) {
        fill_coop(state, wanted);
    }

    state->modes = rac4_front_modes(&state->mode_count);
    state->map_plan = rac4_front_plan(state->map_picture);

    return shown;
}

void rac4_front_demo_command(const openrac_front_command* command) {
    take_coop(command);
    openrac_front_demo_command(command);
}
