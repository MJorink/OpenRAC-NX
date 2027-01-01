/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * TEST ONLY, off unless OPENRAC_RAC3_FRONT_DEMO=SCREEN is set: a made-up server for the online
 * front end, so every screen can be tried and photographed without one. SCREEN is the screen to
 * start on (online, servers, find, create, lobby, staging, results, friends, clan, stats,
 * profile, settings, settings-graphics, settings-game, settings-controls and more).
 * See openrac/mp_front_demo.h for the server screens. This file is what the server has.
 * The options of a new game, the filters and the settings are the real ones. */
#include "openrac/mp_front_demo.h"

#include <stdint.h>
#include <string.h>

#include "mp_front.h"
#include "mp_front_live.h"
#include "mp_front_parts.h"
#include "mpui/words.h"
#include "openrac/host_env.h"

#define COUNT(list) ((int)(sizeof(list) / sizeof((list)[0])))
/* The level of the first multiplayer map. */
#define FIRST_MAP 40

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
     .where = "Bakisi Isles, Siege",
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
     .where = "Hoven Gorge, Deathmatch",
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
     .skin_name = "Skrunch"},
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
     .skin_name = "Dr. Nefarious"},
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
     .skin_name = "Robo Ratchet"},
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
     .name = "Qwark",
     .tag = "9A4C",
     .clan = "HERO",
     .where = "Lobby",
     .platform_name = "macOS",
     .version = "1.9.0",
     .skin_name = "Qwark"},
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
     .name = "tyhrranoid",
     .tag = "2F70",
     .where = "Lobby",
     .skin_name = "Tyhrranoid"},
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
     .offers = "Siege, CTF, Deathmatch",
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
     .offers = "Siege, CTF, Deathmatch",
     .about = "The official server for the Americas."},
    {.key = 103,
     .flags = OPENRAC_FRONT_SERVER_OWN | OPENRAC_FRONT_SERVER_RECENT | OPENRAC_FRONT_SERVER_FRIENDS,
     .players = 12,
     .capacity = 32,
     .games = 2,
     .ping = 46,
     .friends = 1,
     .admins = -1,
     .name = "Metropolis Nights",
     .region = "Warsaw",
     .offers = "Siege",
     .about = "Long Siege games every evening. Be nice."},
    {.key = 104,
     .flags = OPENRAC_FRONT_SERVER_OWN | OPENRAC_FRONT_SERVER_LOCKED,
     .players = 8,
     .capacity = 16,
     .games = 1,
     .ping = 72,
     .friends = 0,
     .admins = -1,
     .name = "QForce practice",
     .region = "London",
     .offers = "CTF"},
    {.key = 105,
     .flags = OPENRAC_FRONT_SERVER_OWN | OPENRAC_FRONT_SERVER_AWAY | OPENRAC_FRONT_SERVER_RECENT,
     .capacity = 32,
     .ping = -1,
     .admins = -1,
     .name = "Aquatos LAN",
     .region = "",
     .offers = ""},
};

static openrac_front_game g_games[] = {
    {.key = 301,
     .flags = OPENRAC_FRONT_GAME_FRIENDS | OPENRAC_FRONT_GAME_VOICE | OPENRAC_FRONT_GAME_TRUSTED,
     .map = 40,
     .mode = 0,
     .players = 6,
     .most = 8,
     .ping = 24,
     .minutes = 20,
     .seated = 6,
     .name = "Bakisi all night",
     .host = "Skrunch",
     .map_name = "Bakisi Isles",
     .mode_name = "Siege",
     .rules = "All weapons, vehicles",
     .people = {"Skrunch", "Rivet", "Kit", "Plumber", "Zurgo", "Nadiya"}},
    {.key = 302,
     .flags = OPENRAC_FRONT_GAME_LOCKED,
     .map = 41,
     .mode = 1,
     .players = 4,
     .most = 8,
     .ping = 38,
     .minutes = 15,
     .seated = 4,
     .name = "Clan practice",
     .host = "Helga",
     .map_name = "Hoven Gorge",
     .mode_name = "CTF",
     .rules = "Lancer, Flux, Gravity Bomb",
     .people = {"Helga", "Slim", "Sasha", "Al"}},
    {.key = 303,
     .flags = OPENRAC_FRONT_GAME_FULL | OPENRAC_FRONT_GAME_STARTED,
     .map = 42,
     .mode = 2,
     .players = 8,
     .most = 8,
     .ping = 51,
     .minutes = 10,
     .seated = 8,
     .name = "Deathmatch 24/7",
     .host = "Qwark",
     .map_name = "Outpost X12",
     .mode_name = "Deathmatch",
     .rules = "All weapons",
     .people = {"Qwark", "Scorpio", "Lawrence", "Courtney", "Max", "Otto", "Emperor", "Vox"}},
    {.key = 304,
     .flags = OPENRAC_FRONT_GAME_KEYS,
     .map = 43,
     .mode = 0,
     .players = 2,
     .most = 6,
     .ping = 96,
     .minutes = 30,
     .seated = 2,
     .name = "Keyboard only",
     .host = "mouse_main",
     .map_name = "Korgon Outpost",
     .mode_name = "Siege",
     .rules = "All weapons, no vehicles",
     .people = {"mouse_main", "Żaneta"}},
    {.key = 305,
     .flags = OPENRAC_FRONT_GAME_REFUSED,
     .map = 44,
     .mode = 2,
     .players = 5,
     .most = 12,
     .ping = 188,
     .minutes = 0,
     .seated = 5,
     .name = "Metropolis free for all",
     .reason = "Ping too high.",
     .host = "Ace",
     .map_name = "Metropolis",
     .mode_name = "Deathmatch",
     .rules = "Snipers",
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
    {0, "SIEGE", ""},
    {0, "Wins", "140"},
    {0, "Nodes taken", "812"},
    {0, "Base damage", "96"},
    {1, "N60 STORM", ""},
    {1, "Kills", "820"},
    {1, "Deaths", "610"},
    {1, "BLITZ CANNON", ""},
    {1, "Kills", "744"},
    {1, "Deaths", "502"},
};

static openrac_front_board g_boards[] = {{0, "OVERALL", 0}, {1, "SIEGE", 0}, {4, "CLANS", 1}};

static const openrac_front_rank RANKS[] = {
    {1, 1, 0, "Helga", "QFRC", "2140", "512 - 201"},
    {2, 2, 0, "Ace", "HERO", "2091", "498 - 240"},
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

/* The rules LOADING names, by the game's own texts: the vehicles, the nodes, the base defences and the
 * players' names. */
static const int TERM_TEXTS[] = {0xF41, 0x1628, 0x17F0, 0x1642};
static openrac_front_fact g_terms[1 + COUNT(TERM_TEXTS)];

static const char* g_fact_pages[] = {"OVERVIEW", "WEAPONS"};
static const char* g_heads[] = {"column|KILLS", "column|DEATHS", "column|NODES", "column|SUICIDES"};
static const char* const SKINS[] = {
    "Ratchet", "Robo Ratchet", "Skrunch", "Dr. Nefarious", "Qwark", "Tyhrranoid", "Snowman", "Bunny"
};
static const int32_t SKIN_IDS[] = {0, 1, 2, 3, 4, 5, 6, 7};

static const openrac_front_demo_line LINES[] = {
    {OPENRAC_FRONT_LINE_SYSTEM, 0, 0, -1, "", "Małgosia"},
    {OPENRAC_FRONT_LINE_CHAT, OPENRAC_FRONT_IS_FRIEND, 211, 0, "Skrunch", "one more on Bakisi?"},
    {OPENRAC_FRONT_LINE_CHAT, 0, 221, 1, "Guest 4471", "first time here, how do I take a node?"},
    {OPENRAC_FRONT_LINE_CHAT,
     OPENRAC_FRONT_ADMIN,
     222,
     0,
     "Qwark",
     "stand on it with your wrench out, and shoot the turrets first or they will send you back "
     "to your base every time"},
    {OPENRAC_FRONT_LINE_WHISPER,
     OPENRAC_FRONT_IS_FRIEND,
     212,
     1,
     "Małgosia",
     "zagramy razem w drużynie?"},
    {OPENRAC_FRONT_LINE_CHAT, OPENRAC_FRONT_SELF, 201, 0, "Veradictus", "yes, starting it now"},
};

/* The rules' names on LOADING. */
static void say_terms(void) {
    for (int n = 0; n < COUNT(TERM_TEXTS); n++) {
        rac3_front_text(g_terms[1 + n].label, sizeof g_terms[1 + n].label, TERM_TEXTS[n]);
    }

    rac3_front_copy(g_terms[0].label, sizeof g_terms[0].label, openrac_say("Time limit"));
    openrac_say_count(
        g_terms[0].value, sizeof g_terms[0].value, 20, "{0} minute", "{0} minutes", NULL
    );
}

static int map_picture(int map) {
    return RAC3_FRONT_MAP_PHOTO + map;
}

static int map_plan(int map) {
    return RAC3_FRONT_MAP_PLAN + map;
}

static int weapon_picture(int n) {
    return RAC3_FRONT_TEXTURE + 0x24 + n;
}

static void fill(openrac_front_state* state) {
    rac3_front_fill_filters(state);
    rac3_front_fill_create(state);
}

static void take(const openrac_front_command* command) {
    switch (command->kind) {
        case OPENRAC_FRONT_DO_CREATE_STEP:
            rac3_front_create_step(command->id, command->value);
            break;
        case OPENRAC_FRONT_DO_CREATE_TEXT:
            rac3_front_create_text(command->id, command->text);
            break;
        case OPENRAC_FRONT_DO_FILTER:
            rac3_front_filter(command->id, command->value);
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
    .skins = SKINS,
    .skin_ids = SKIN_IDS,
    .skin_count = COUNT(SKINS),
    .lines = LINES,
    .line_count = COUNT(LINES),
    .first_map = FIRST_MAP,
    .room_most = 8,
    .weapons = 8,
    .weapons_on = 0xDF,
    .room_name = "Bakisi all night",
    .motd =
        "Welcome to OpenRAC Europe. Saturday 20:00: Siege cup, sign up in Tournaments. Play fair "
        "and be nice to new players.",
    .goal = "Destroy the other team's base. Nodes bring your team closer to it.",
    .say = say_terms,
    .map_name = rac3_front_map_name,
    .mode_name = rac3_front_mode_name,
    .map_picture = map_picture,
    .community = "Metropolis Nights",
    .map_plan = map_plan,
    .weapon_picture = weapon_picture,
    .fill = fill,
    .command = take,
};

int rac3_front_demo(openrac_front_state* state) {
    const char* wanted = openrac_env_string("OPENRAC_RAC3_FRONT_DEMO");

    /* Show the first visit without a launcher, a server or a saved profile. */
    if (wanted && strcmp(wanted, "profile") == 0) {
        memset(state, 0, sizeof *state);
        state->account.cover = 1;
        state->account.ask = 1;
        state->account.phase = OPENRAC_FRONT_ACCOUNT_EMPTY;
        return 1;
    }

    return openrac_front_demo(&GAME, wanted, state);
}

void rac3_front_demo_command(const openrac_front_command* command) {
    const char* wanted = openrac_env_string("OPENRAC_RAC3_FRONT_DEMO");

    /* The profile example has no demo server to answer commands. */
    if (wanted && strcmp(wanted, "profile") != 0 && command->kind != OPENRAC_FRONT_DO_ACCOUNT) {
        openrac_front_demo_command(command);
    }
}
