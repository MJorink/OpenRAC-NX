/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's binding of the online front end (openrac/mp_front.h). The port draws every online
 * screen itself and plays through mp_client.c and mp_match.c; the disc's own lobby screens are not
 * run. mp_front.c draws and reads the input, mp_front_pictures.c reads the disc's pictures,
 * mp_front_create.c holds the game being made, mp_front_state.c fills what is shown and
 * mp_front_drive.c carries out what the player chooses; mp_front_demo.c makes up a server. */
#ifndef OPENRAC_RAC4_MP_FRONT_H
#define OPENRAC_RAC4_MP_FRONT_H

#include <stddef.h>

#include "mp_protocol.h"
#include "mpui/front/contract.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The pictures, by the numbers a state names them with. A map's index (rac4_mp_map) or a weapon's
 * adds to the first of its kind. */
enum {
    RAC4_FRONT_MAP_PHOTO = 1,
    RAC4_FRONT_WEAPON = 64
};

/* The disc's plan of the map whose photo is `photo`, 0 for no map. The menus' pictures have a strip
 * and the plan of each map from number 10 on. */
static inline int rac4_front_plan(int photo) {
    return photo >= RAC4_FRONT_MAP_PHOTO && photo < RAC4_FRONT_WEAPON
               ? OPENRAC_FRONT_ART + 11 + 2 * (photo - RAC4_FRONT_MAP_PHOTO)
               : 0;
}

/* The weapons a host may leave out (0x004EE678 of level 0), and the vehicles. */
#define RAC4_WEAPONS 8
#define RAC4_VEHICLES 4

/* The bytes of the rules (net_game_settings, 0x001737E8), as the disc's create screen writes them
 * (0x0072D1E0). Bytes 0 to 3 are the vehicles, in the order Puma, Hovership, Hoverbike,
 * Landstalker. */
enum rac4_rule {
    RULE_VEHICLES = 0x00,
    RULE_VEHICLES_ON = 0x04, /* and 5 */
    RULE_CONQUEST_HOME = 0x0A,
    RULE_ANY_VEHICLE = 0x0D,
    RULE_CONQUEST_LOCKDOWN = 0x16, /* or home nodes */
    RULE_MINUTES = 0x18,
    RULE_KILLS = 0x19,
    RULE_CAPTURES = 0x1A,
    RULE_BOLTS = 0x1B, /* / 10 */
    RULE_HILL_TIME = 0x1D, /* / 30 */
    RULE_SURVIVOR = 0x1E,
    RULE_BOOTS_ALWAYS = 0x1F,
    RULE_AMMO = 0x20,
    RULE_AUTOSPAWN = 0x21,
    RULE_TEAMS = 0x22,
    RULE_LOCKDOWN = 0x23,
    RULE_RESPAWN = 0x24,
    RULE_UPGRADE = 0x26,
    RULE_VOTE = 0x29,
    RULE_NODE_CRANKS = 0x2A, /* 0: bolt cranks, 1: hacker orbs */
    RULE_HILL_MOVES = 0x2C,
    RULE_HILL_SHARED = 0x2D,
    RULE_HILL_ARMOR = 0x2E,
    RULE_PICKUPS = 0x2F,
    RULE_PICKUPS_RANDOM = 0x30,
    RULE_RADAR = 0x31,
    RULE_JUGGERNAUT_HEALS = 0x33,
    RULE_JUGGERNAUT_SEEN = 0x34, /* and 0x35 */
    RULE_FLAG_CRAZY = 0x37, /* 0: on */
    RULE_FLAG_RETURN = 0x39,
    RULE_FLAG_VEHICLES = 0x3A,
    RULE_WEAPONS = 0x3C, /* a bit each, little-endian */
    RULE_BYTES = 0x58
};

/* mp_front_words.c */

/* Copies `text` to `out`, cut between characters. */
void rac4_front_copy(char* out, size_t size, const char* text);
/* Writes the game's text `id` to `out` in UTF-8 and the game's language. */
void rac4_front_text(char* out, size_t size, int id);
/* The same with capitals only at the start of its words, for the disc's texts in capitals. */
void rac4_front_label(char* out, size_t size, int id);
/* The name of a map, by its place in the list (0 to 10), of a mode (enum rac4_mp_mode), of a skin
 * and of a team, in the game's language; "" past the last. Each stands until the language changes. */
const char* rac4_front_map_name(int map);
const char* rac4_front_mode_name(int mode, int teams);

/* FIND GAME's tabs. Sets `*count` to how many there are. */
const openrac_front_mode* rac4_front_modes(int* count);
const char* rac4_front_skin_name(int skin);
const char* rac4_front_team_name(int team);
/* The place in the list of the map of `level`, -1 for none. */
int rac4_front_map_of(int level);
/* Whether a mode is played in teams under `rules`. */
int rac4_front_teams(int mode, const uint8_t rules[RULE_BYTES]);
/* What wins a match of `mode`, one sentence in English. */
const char* rac4_front_goal(int mode);
/* Says `rules` in one line, for the game list. */
void rac4_front_say_rules(char* out, size_t size, int mode, const uint8_t rules[RULE_BYTES]);
/* Lists `rules` a line each. Returns how many of `most` it wrote. */
int rac4_front_terms(openrac_front_fact* out, int most, int mode, const uint8_t rules[RULE_BYTES]);

/* mp_front_campaign.c */

/* The planet of the campaign's level `level`, 1 to 15: its name and its pictures. Another number
 * gives a planet without any. */
void rac4_front_planet(openrac_front_planet* out, int level);
/* The missions of `level`, by their place there: writes their names to `out`. Returns how many. */
int rac4_front_missions(openrac_front_mission* out, int most, int level);
/* What the campaign calls difficulty `difficulty`, 0 to 4, and what it says about it. */
const char* rac4_front_difficulty(int difficulty);
void rac4_front_difficulty_about(char* out, size_t size, int difficulty);

/* mp_front_create.c */

/* The game being made, as the host announces it. */
struct rac4_front_new {
    int mode, map, most, seats;
    int locked;
    char name[32], password[33];
    uint8_t rules[RULE_BYTES];
};

/* Lists the options of the game being made. */
void rac4_front_fill_create(openrac_front_state* state);
/* Mark a rejected Players row until it changes. A negative row clears the mark. */
void rac4_front_mark_filter(int row);
/* Steps an option, or writes a text one. */
void rac4_front_create_step(int id, int by);
void rac4_front_create_text(int id, const char* text);
/* Writes what the options say to `out`. `defaults` fills a mode's rules as the disc has them. */
void rac4_front_new_game(
    struct rac4_front_new* out, void (*defaults)(int mode, uint8_t rules[RULE_BYTES])
);
/* The weapons `rules` have, a bit each in the create screen's order. */
uint32_t rac4_front_weapons(const uint8_t rules[RULE_BYTES]);
/* The players of this console, 1 or 2, and the other choice. */
int rac4_front_seats(void);
void rac4_front_seats_step(void);
/* Which vehicles a map has, a bit each in the order Hoverbike, Puma, Hovership, Landstalker
 * (0x004EE6B8 of level 0). */
unsigned rac4_front_map_vehicles(int map);

/* mp_front_filter.c */

/* The filters of FIND GAME. */
void rac4_front_fill_filters(openrac_front_state* state);
void rac4_front_filter(int id, int by);
/* Why the filters hide a game of `map` (its place), or 0. */
int rac4_front_hides(int map, int mode, int players, int most, int started, int locked, int friends);

/* mp_front_demo.c: as rac3_front_demo, named by OPENRAC_RAC4_FRONT_DEMO. */
int rac4_front_demo(openrac_front_state* state);
void rac4_front_demo_command(const openrac_front_command* command);

#ifdef __cplusplus
}
#endif

#endif
