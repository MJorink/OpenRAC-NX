/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * TEST ONLY: a made-up server for a game's online front end, so every screen can be tried and
 * photographed without one. The game gives the players, servers and games to show, in its own words;
 * the rest is common. The commands work on the made-up data: rooms fill and chat answers. */
#ifndef OPENRAC_MP_FRONT_DEMO_H
#define OPENRAC_MP_FRONT_DEMO_H

#include "mpui/front/contract.h"

/* A line of the talk that is there from the start. */
typedef struct openrac_front_demo_line {
    int kind;
    uint32_t flags;
    int32_t session;
    int team;
    const char* name;
    const char* text;
} openrac_front_demo_line;

/* What a game's made-up server has. The lists are put in the game's language once, in place. The
 * first person is this player. */
typedef struct openrac_front_demo_game {
    openrac_front_person *friends, *people;
    openrac_front_server* servers;
    openrac_front_game* games;
    openrac_front_room* rooms;
    openrac_front_fact *facts, *terms;
    openrac_front_board* boards;
    const openrac_front_rank* ranks;
    openrac_front_result* results;
    const int* result_people; /* whose each result is, an index of `people` */
    const char **heads, **fact_pages;
    const char* const* skins;
    const int32_t* skin_ids;
    const openrac_front_demo_line* lines;
    int friend_count, people_count, server_count, game_count, room_count, fact_count, term_count;
    int board_count, rank_count, result_count, head_count, fact_page_count, skin_count, line_count;
    int first_map;   /* the level of the map of the room shown, the first `map_name` has */
    int room_most;   /* players of the room shown */
    int weapons;     /* symbols on LOADING */
    uint32_t weapons_on;
    const char* room_name;
    const char* motd;
    const char* goal; /* English, shown in the game's language */

    /* The game's words, called once before the first frame. */
    void (*say)(void);
    const char* (*map_name)(int map);
    int (*map_of)(int level); /* the map of a level, NULL when they follow the first */
    const char* (*mode_name)(int mode, int teams);
    const char* community; /* the server that is not OpenRAC's */
    int (*map_picture)(int map);
    int (*map_plan)(int map);
    int (*weapon_picture)(int n);
    /* The game's own options and filters. Commands also go to the shared settings. */
    void (*fill)(openrac_front_state* state);
    void (*command)(const openrac_front_command* command);
} openrac_front_demo_game;

/* Prepares `state` for a frame of `game`'s made-up server, started on the screen `wanted`: online,
 * servers, find, create, lobby, staging, staging-map, loading, results, friends, clan, stats,
 * settings, settings-graphics, settings-game, settings-controls or page, or rules, rules-long,
 * rules-changed, rules-failed and rules-first for what a server shows on the way in. staging-full,
 * loading-full and results-full have 24 players, those with -alone at the end instead no teams,
 * and those with -teams all ten. coop, coop-host,
 * coop-staging and coop-waits are the co-op campaign, of a game that has one. Returns 0 without a
 * screen. */
int openrac_front_demo(
    const openrac_front_demo_game* game, const char* wanted, openrac_front_state* state
);

/* Carries out a command in the made-up server. */
void openrac_front_demo_command(const openrac_front_command* command);

/* Puts `text`, words of the game's between ", ", in the game's language, each word on its own. */
void openrac_front_demo_say(char* text, size_t size);

#endif
