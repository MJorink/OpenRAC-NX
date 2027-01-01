/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * CREATE GAME: every option of the disc's own create screen (0x0072A948 of level 0 builds it, with
 * the ranges, steps and first values below), the weapons and vehicles of its two sub-pages, and the
 * port's rules for who may play. What the player chose is kept while another mode hides it, and
 * between visits. Writing the rules follows 0x0072D1E0. */
#include <stdio.h>
#include <string.h>

#include "../../common/lib/mp_filter_rows.h"
#include "mp_front.h"
#include "mpui/words.h"

#define COUNT(list) ((int)(sizeof(list) / sizeof((list)[0])))

enum page { PAGE_RULES, PAGE_WEAPONS, PAGE_PLAYERS };

/* The modes an option belongs to, a bit each. */
#define FOR(mode) (1u << (mode))
#define EVERY_MODE 0x1Fu
#define TIMED (EVERY_MODE & ~FOR(MODE_CONQUEST))

enum option_id {
    NEW_NAME = 1,
    NEW_MODE,
    NEW_MAP,
    /* The table's rows. */
    NEW_MINUTES,
    NEW_BOLTS,
    NEW_UPGRADE,
    NEW_RESPAWN,
    NEW_NODES,
    NEW_CONQUEST,
    NEW_KILLS,
    NEW_SURVIVOR,
    NEW_TEAMS,
    NEW_CAPTURES,
    NEW_CRAZY,
    NEW_FLAG_RETURN,
    NEW_FLAG_VEHICLES,
    NEW_HILL_TIME,
    NEW_HILL_MOVES,
    NEW_HILL_TEAMS,
    NEW_HILL_SHARED,
    NEW_HILL_ARMOR,
    NEW_JUGGERNAUT_KILLS,
    NEW_JUGGERNAUT_SEEN,
    NEW_JUGGERNAUT_HEALS,
    NEW_RADAR,
    NEW_PICKUPS,
    NEW_VOTE,
    NEW_BOOTS,
    NEW_AUTOSPAWN,
    NEW_AMMO,
    NEW_VEHICLES,
    NEW_ROWS_END,
    NEW_MOST = NEW_ROWS_END,
    NEW_PASSWORD,
    NEW_SEATS,
    NEW_VEHICLE_FIRST = 60,
    NEW_WEAPON_FIRST = 70,
    NEW_HOST_FIRST = 80 /* mp_filter_rows.h's */
};

/* An option of the disc's: a number from `low` to `high` by `step`, or one of `count` words. */
struct row {
    uint8_t id, page;
    uint8_t modes;
    int16_t text; /* its label */
    int16_t first, low, high, step;
    int16_t none; /* the word for its lowest value, 0 for the number */
    int16_t words[4];
    const char* help;
};

#define OFF_ON {0xF3F, 0xF3E}

static const struct row ROWS[] = {
    {NEW_BOLTS, PAGE_RULES, FOR(MODE_CONQUEST), 0x2EE2, 70, 10, 500, 10, 0, {0},
     "The team with this many bolts wins."},
    {NEW_KILLS, PAGE_RULES, FOR(MODE_DEATHMATCH), 0x2EC4, 10, 0, 50, 5, 0x1328, {0},
     "The match ends when somebody has this many kills."},
    {NEW_CAPTURES, PAGE_RULES, FOR(MODE_CAPTURE_THE_FLAG), 0x2EC1, 3, 0, 10, 1, 0x1328, {0},
     "The team with this many captured flags wins."},
    {NEW_HILL_TIME, PAGE_RULES, FOR(MODE_KING_OF_THE_HILL), 0x2EC9, 60, 0, 300, 30, 0x1328, {0},
     "The first with this many seconds in the hill wins."},
    {NEW_JUGGERNAUT_KILLS, PAGE_RULES, FOR(MODE_JUGGERNAUT), 0x2EC4, 10, 0, 30, 5, 0x1328, {0},
     "The first with this many kills as the Juggernaut wins."},
    {NEW_MINUTES, PAGE_RULES, TIMED, 0x3516, 0, 0, 30, 5, 0x1328, {0},
     "The match ends after this many minutes."},
    {NEW_SURVIVOR, PAGE_RULES, FOR(MODE_DEATHMATCH), 0x3512, 0, 0, 1, 1, 0, OFF_ON,
     "Everyone has one life. The last one alive wins."},
    {NEW_TEAMS, PAGE_RULES, FOR(MODE_DEATHMATCH), 0x2EC6, 0, 0, 1, 1, 0, OFF_ON,
     "Play in teams instead of alone."},
    {NEW_HILL_TEAMS, PAGE_RULES, FOR(MODE_KING_OF_THE_HILL), 0x2EC6, 0, 0, 1, 1, 0, OFF_ON,
     "Play in teams instead of alone."},
    {NEW_UPGRADE, PAGE_RULES, FOR(MODE_CONQUEST), 0x2EA4, 30, 0, 120, 15, 0, {0},
     "How many seconds a node takes to get stronger."},
    {NEW_RESPAWN, PAGE_RULES, FOR(MODE_CONQUEST), 0x2EA5, 5, 0, 10, 1, 0, {0},
     "How many seconds you wait before you are back in the match."},
    {NEW_NODES, PAGE_RULES, FOR(MODE_CONQUEST), 0x311D, 0, 0, 1, 1, 0, {0x311B, 0x311C},
     "How a node is turned: with the Hacker Ray or with the wrench."},
    {NEW_CONQUEST, PAGE_RULES, FOR(MODE_CONQUEST), 0x3120, 0, 0, 2, 1, 0, {0x1328, 0x311E, 0x311F},
     "Changes which nodes can be taken."},
    {NEW_CRAZY, PAGE_RULES, FOR(MODE_CAPTURE_THE_FLAG), 0x2EC2, 0, 0, 1, 1, 0, OFF_ON,
     "Score even while your own flag is away."},
    {NEW_FLAG_RETURN, PAGE_RULES, FOR(MODE_CAPTURE_THE_FLAG), 0x2EC3, 1, 0, 1, 1, 0, OFF_ON,
     "Touch your dropped flag to send it home."},
    {NEW_FLAG_VEHICLES, PAGE_RULES, FOR(MODE_CAPTURE_THE_FLAG), 0x3121, 1, 0, 1, 1, 0, OFF_ON,
     "Players may take the flag into a vehicle."},
    {NEW_HILL_MOVES, PAGE_RULES, FOR(MODE_KING_OF_THE_HILL), 0x2ECA, 0, 0, 180, 30, 0, {0},
     "The hill moves after this many seconds. At 0 it stays."},
    {NEW_HILL_SHARED, PAGE_RULES, FOR(MODE_KING_OF_THE_HILL), 0x3122, 0, 0, 1, 1, 0, OFF_ON,
     "Time counts even with an enemy in the hill."},
    {NEW_HILL_ARMOR, PAGE_RULES, FOR(MODE_KING_OF_THE_HILL), 0x3123, 0, 0, 75, 25, 0, {0},
     "How much less damage players in the hill take, in per cent."},
    {NEW_JUGGERNAUT_SEEN, PAGE_RULES, FOR(MODE_JUGGERNAUT), 0x2ECB, 0, 0, 2, 1, 0,
     {0x3487, 0x3517, 0x3518}, "When the others can see the Juggernaut."},
    {NEW_JUGGERNAUT_HEALS, PAGE_RULES, FOR(MODE_JUGGERNAUT), 0x3519, 2, 0, 3, 1, 0,
     {0xF3F, 0x3513, 0xF2C, 0x3514}, "How much health the Juggernaut gets for a kill."},
    {NEW_RADAR, PAGE_RULES, EVERY_MODE, 0x351A, 1, 0, 2, 1, 0, {0xF3F, 0xF3E, 0x34B8},
     "Shows enemies on the map, always or only close by."},
    {NEW_VOTE, PAGE_RULES, FOR(MODE_CONQUEST), 0x3421, 15, 5, 15, 5, 0, {0},
     "How many seconds teams have to vote for a node."},
    {NEW_PICKUPS, PAGE_WEAPONS, EVERY_MODE, 0x2EC5, 1, 0, 2, 1, 0, {0xF3F, 0xF3E, 0x311A},
     "Special pickups appear on the map."},
    {NEW_BOOTS, PAGE_WEAPONS, EVERY_MODE, 0x3486, 0, 0, 2, 1, 0, {0xF2C, 0x3487, 0x3488},
     "Whether players have the Charge Boots."},
    {NEW_AUTOSPAWN, PAGE_WEAPONS, EVERY_MODE, 0x341F, 0, 0, 1, 1, 0, OFF_ON,
     "Players start with weapons instead of finding them."},
    {NEW_AMMO, PAGE_WEAPONS, EVERY_MODE, 0x3420, 0, 0, 1, 1, 0, OFF_ON,
     "Nobody runs out of ammo."},
    {NEW_VEHICLES, PAGE_WEAPONS, EVERY_MODE, 0xF41, 1, 0, 1, 1, 0, OFF_ON,
     "Vehicles stand on the maps that have them."},
};

/* The lobby's order of the modes (0x00764B20). */
static const uint8_t MODES[MP_MODES] = {
    MODE_CONQUEST, MODE_KING_OF_THE_HILL, MODE_JUGGERNAUT, MODE_CAPTURE_THE_FLAG, MODE_DEATHMATCH
};
/* The weapons' names and bits (0x00764C68, 0x004EE678), and the vehicles' names and places in the
 * rules (0x00764D88, 0x0072D1E0). */
static const int WEAPON_TEXTS[RAC4_WEAPONS] = {0x2626, 0x2627, 0x2622, 0x2628,
                                               0x2624, 0x2623, 0x262A, 0x2625};
static const uint8_t WEAPON_BITS[RAC4_WEAPONS] = {2, 3, 4, 5, 6, 7, 8, 15};
static const int VEHICLE_TEXTS[RAC4_VEHICLES] = {0x3444, 0x3445, 0x3446, 0x3447};
static const uint8_t VEHICLE_RULES[RAC4_VEHICLES] = {2, 0, 1, 3};
/* What every match has: the wrench, the Hacker Ray, the Swingshot and the Gravity Boots; and the
 * Charge Boots. */
#define ALWAYS_HELD 0x46002u
#define CHARGE_BOOTS 0x20000u

static struct {
    int ready;
    int mode, map, most, seats, locked;
    int rejected; /* the option id of a rule that kept the host out, or zero */
    int16_t values[NEW_ROWS_END];
    uint8_t weapons[RAC4_WEAPONS], vehicles[RAC4_VEHICLES];
    char name[32], password[33];
} g_new;

static openrac_front_option g_options[96];
static const char* g_pages[3];

unsigned rac4_front_map_vehicles(int map) {
    static const uint8_t VEHICLES[MP_MAPS] = {0, 3, 3, 4, 8, 4, 0, 3, 12, 3, 4};

    return map >= 0 && map < MP_MAPS ? VEHICLES[map] : 0;
}

static void start(void) {
    if (g_new.ready) {
        return;
    }

    g_new.ready = 1;
    g_new.mode = MODE_CONQUEST;
    g_new.map = 1;
    g_new.most = MP_ROOM_LIMIT;
    g_new.seats = 1;
    memset(g_new.weapons, 1, sizeof g_new.weapons);
    memset(g_new.vehicles, 1, sizeof g_new.vehicles);

    for (int n = 0; n < COUNT(ROWS); n++) {
        g_new.values[ROWS[n].id] = ROWS[n].first;
    }
}

static openrac_front_option* add(int* count, int id, int page, int kind, const char* help) {
    static openrac_front_option spare;
    openrac_front_option* out = *count < COUNT(g_options) ? &g_options[(*count)++] : &spare;

    memset(out, 0, sizeof *out);
    out->id = id;
    out->page = page;
    out->kind = kind;
    out->enabled = 1;
    rac4_front_copy(out->help, sizeof out->help, openrac_say(help));

    return out;
}

/* Whether the option is asked for the game as it stands. */
static int shown(const struct row* row) {
    if ((row->modes & FOR(g_new.mode)) == 0) {
        return 0;
    }

    return row->id != NEW_VEHICLES || rac4_front_map_vehicles(g_new.map) != 0;
}

/* A switch has the words Off and On alone. */
static int is_switch(const struct row* row) {
    return row->words[0] == 0xF3F && row->words[1] == 0xF3E && row->words[2] == 0;
}

static void list_rows(int* count, int page) {
    for (int n = 0; n < COUNT(ROWS); n++) {
        const struct row* row = &ROWS[n];

        if (row->page != page || !shown(row)) {
            continue;
        }

        const int value = g_new.values[row->id];
        const int toggles = is_switch(row);
        openrac_front_option* out = add(
            count,
            row->id,
            page,
            toggles ? OPENRAC_FRONT_OPTION_TOGGLE : OPENRAC_FRONT_OPTION_CHOICE,
            row->help
        );

        rac4_front_text(out->label, sizeof out->label, row->text);
        out->on = toggles && value != 0;

        if (row->words[0] != 0) {
            rac4_front_text(out->value, sizeof out->value, row->words[value]);
        } else if (value == row->low && row->none != 0) {
            rac4_front_text(out->value, sizeof out->value, row->none);
        } else {
            snprintf(out->value, sizeof out->value, "%d", value);
        }

        /* One life each has no number of kills to reach. */
        out->enabled = row->id != NEW_KILLS || !g_new.values[NEW_SURVIVOR];
    }
}

static void list_heading(int* count, int page, int text) {
    openrac_front_option* out = add(count, 0, page, OPENRAC_FRONT_OPTION_HEADING, "");

    rac4_front_text(out->label, sizeof out->label, text);
}

/* Keep the refused option visible after the player dismisses the reason. */
void rac4_front_mark_filter(int row) {
    g_new.rejected = row < 0 ? 0 : NEW_HOST_FIRST + row;
}

/* Lists the seats and admission rules on the Players page, without the room password. */
static void list_players(int* count) {
    openrac_front_option* most = add(
        count, NEW_MOST, PAGE_PLAYERS, OPENRAC_FRONT_OPTION_CHOICE, "How many players may join."
    );

    rac4_front_copy(most->label, sizeof most->label, openrac_say("PLAYERS:"));
    snprintf(most->value, sizeof most->value, "%d", g_new.most);

    openrac_front_option* seats = add(
        count,
        NEW_SEATS,
        PAGE_PLAYERS,
        OPENRAC_FRONT_OPTION_CHOICE,
        "Play alone here, or with a second player on this screen."
    );

    rac4_front_copy(seats->label, sizeof seats->label, openrac_say("Players on this screen"));
    openrac_to_capitals(seats->label);
    snprintf(seats->value, sizeof seats->value, "%d", g_new.seats);

    openrac_front_option* password = add(
        count,
        NEW_PASSWORD,
        PAGE_PLAYERS,
        OPENRAC_FRONT_OPTION_SECRET,
        "Only players who know it can join. Leave it empty for everyone."
    );

    rac4_front_text(password->label, sizeof password->label, 0xF5D);
    password->most = (int)sizeof g_new.password - 1;

    /* Only the request to open a room needs the password itself. */
    if (g_new.password[0] != 0) {
        rac4_front_copy(password->value, sizeof password->value, "****");
    }

    for (int row = 0; row < mp_filter_count(1); row++) {
        const int choice = mp_filter_choice(1, row);
        const char* value = mp_filter_value(1, row, choice);
        const int toggles = mp_filter_value(1, row, 2) == NULL;
        openrac_front_option* out = add(
            count,
            NEW_HOST_FIRST + row,
            PAGE_PLAYERS,
            toggles ? OPENRAC_FRONT_OPTION_TOGGLE : OPENRAC_FRONT_OPTION_CHOICE,
            "Who may join your game."
        );

        const char* label = openrac_say(mp_filter_name(1, row));

        /* Keep the control usable so the player can correct the rule. */
        if (out->id == g_new.rejected) {
            memcpy(out->label, "! ", 2);
            rac4_front_copy(out->label + 2, sizeof out->label - 2, label);
        } else {
            rac4_front_copy(out->label, sizeof out->label, label);
        }

        openrac_to_capitals(out->label);
        out->on = toggles && choice == 1;
        rac4_front_copy(out->value, sizeof out->value, value != NULL ? openrac_say(value) : "");
    }
}

void rac4_front_fill_create(openrac_front_state* state) {
    int count = 0;

    start();

    openrac_front_option* name =
        add(&count, NEW_NAME, PAGE_RULES, OPENRAC_FRONT_OPTION_TEXT, "What the game list calls it.");

    rac4_front_text(name->label, sizeof name->label, 0xFE6);
    name->most = (int)sizeof g_new.name - 1;
    rac4_front_copy(name->value, sizeof name->value, g_new.name);

    openrac_front_option* mode =
        add(&count, NEW_MODE, PAGE_RULES, OPENRAC_FRONT_OPTION_CHOICE, rac4_front_goal(g_new.mode));

    rac4_front_text(mode->label, sizeof mode->label, 0x2EA3);
    rac4_front_copy(mode->value, sizeof mode->value, rac4_front_mode_name(g_new.mode, 0));

    openrac_front_option* map =
        add(&count, NEW_MAP, PAGE_RULES, OPENRAC_FRONT_OPTION_CHOICE, "Where the match is played.");

    rac4_front_text(map->label, sizeof map->label, 0xFE9);
    rac4_front_copy(map->value, sizeof map->value, rac4_front_map_name(g_new.map));
    list_rows(&count, PAGE_RULES);
    list_rows(&count, PAGE_WEAPONS);

    for (int n = 0; n < RAC4_VEHICLES && g_new.values[NEW_VEHICLES]; n++) {
        if (rac4_front_map_vehicles(g_new.map) & 1u << n) {
            openrac_front_option* out = add(
                &count,
                NEW_VEHICLE_FIRST + n,
                PAGE_WEAPONS,
                OPENRAC_FRONT_OPTION_TOGGLE,
                "Whether this vehicle is on the map."
            );

            rac4_front_text(out->label, sizeof out->label, VEHICLE_TEXTS[n]);
            openrac_to_capitals(out->label);
            out->on = g_new.vehicles[n];
        }
    }

    list_heading(&count, PAGE_WEAPONS, 0x2EA7);

    for (int n = 0; n < RAC4_WEAPONS; n++) {
        openrac_front_option* out = add(
            &count,
            NEW_WEAPON_FIRST + n,
            PAGE_WEAPONS,
            OPENRAC_FRONT_OPTION_TOGGLE,
            "Whether this weapon is in the match."
        );

        rac4_front_text(out->label, sizeof out->label, WEAPON_TEXTS[n]);
        out->on = g_new.weapons[n];
    }

    list_players(&count);
    g_pages[0] = openrac_say("RULES");
    g_pages[1] = openrac_say("WEAPONS");
    g_pages[2] = openrac_say("PLAYERS");
    state->create = g_options;
    state->create_count = count;
    state->create_pages = g_pages;
    state->create_page_count = COUNT(g_pages);
    rac4_front_copy(
        state->create_map, sizeof state->create_map, rac4_front_map_name(g_new.map)
    );
    rac4_front_copy(
        state->create_mode,
        sizeof state->create_mode,
        rac4_front_mode_name(g_new.mode, g_new.values[NEW_TEAMS])
    );

    if (openrac_front_screen() == OPENRAC_FRONT_CREATE) {
        state->map_picture = RAC4_FRONT_MAP_PHOTO + g_new.map;
    }
}

/* Moves `value` by `by` steps between `low` and `high`, round the ends. */
static int stepped(int value, int by, int low, int high, int step) {
    const int count = (high - low) / step + 1;
    const int place = (value - low) / step + (by < 0 ? count - 1 : 1);

    return low + place % count * step;
}

uint32_t rac4_front_weapons(const uint8_t rules[RULE_BYTES]) {
    const uint32_t bits = rules[RULE_WEAPONS] | (uint32_t)rules[RULE_WEAPONS + 1] << 8;
    uint32_t weapons = 0;

    for (int n = 0; n < RAC4_WEAPONS; n++) {
        weapons |= (bits >> WEAPON_BITS[n] & 1u) << n;
    }

    return weapons;
}

int rac4_front_seats(void) {
    start();

    return g_new.seats;
}

void rac4_front_seats_step(void) {
    start();
    g_new.seats = 3 - g_new.seats;
}

/* Apply the player's change to a rule or a choice of equipment. */
void rac4_front_create_step(int id, int by) {
    start();

    if (id == NEW_MODE) {
        int place = 0;

        while (place < MP_MODES - 1 && MODES[place] != g_new.mode) {
            place++;
        }

        g_new.mode = MODES[stepped(place, by, 0, MP_MODES - 1, 1)];
    } else if (id == NEW_MAP) {
        g_new.map = stepped(g_new.map, by, 0, MP_MAPS - 1, 1);
    } else if (id == NEW_MOST) {
        g_new.most = stepped(g_new.most, by, 2, MP_ROOM_LIMIT, 1);
    } else if (id == NEW_SEATS) {
        rac4_front_seats_step();
    } else if (id >= NEW_HOST_FIRST && id < NEW_HOST_FIRST + mp_filter_count(1)) {
        const int row = id - NEW_HOST_FIRST;

        /* A switch says what it wants to be; a choice says which way. */
        if (mp_filter_value(1, row, 2) != NULL || mp_filter_choice(1, row) != by) {
            mp_filter_step(1, row, mp_filter_value(1, row, 2) != NULL ? by : 1);

            /* Only a change of this rule clears its warning. */
            if (id == g_new.rejected) {
                g_new.rejected = 0;
            }
        }
    } else if (id >= NEW_WEAPON_FIRST && id < NEW_WEAPON_FIRST + RAC4_WEAPONS) {
        g_new.weapons[id - NEW_WEAPON_FIRST] = by > 0;
    } else if (id >= NEW_VEHICLE_FIRST && id < NEW_VEHICLE_FIRST + RAC4_VEHICLES) {
        g_new.vehicles[id - NEW_VEHICLE_FIRST] = by > 0;
    }

    for (int n = 0; n < COUNT(ROWS); n++) {
        const struct row* row = &ROWS[n];

        if (row->id == id) {
            g_new.values[id] = (int16_t)(is_switch(row) ? by > 0
                                                        : stepped(
                                                              g_new.values[id],
                                                              by,
                                                              row->low,
                                                              row->high,
                                                              row->step
                                                          ));
        }
    }
}

void rac4_front_create_text(int id, const char* text) {
    start();

    if (id == NEW_NAME) {
        rac4_front_copy(g_new.name, sizeof g_new.name, text);
    } else if (id == NEW_PASSWORD) {
        rac4_front_copy(g_new.password, sizeof g_new.password, text);
    }
}

/* Writes the rules a mode has of its own. */
static void write_mode(uint8_t* rules) {
    const int16_t* v = g_new.values;

    rules[RULE_MINUTES] = (uint8_t)v[NEW_MINUTES];

    switch (g_new.mode) {
        case MODE_CONQUEST:
            rules[RULE_MINUTES] = 0;
            rules[RULE_VOTE] = (uint8_t)v[NEW_VOTE];
            rules[RULE_BOLTS] = (uint8_t)(v[NEW_BOLTS] / 10);
            rules[RULE_UPGRADE] = (uint8_t)v[NEW_UPGRADE];
            rules[RULE_RESPAWN] = (uint8_t)v[NEW_RESPAWN];
            rules[RULE_NODE_CRANKS] = v[NEW_NODES] != 1;
            rules[RULE_CONQUEST_LOCKDOWN] = v[NEW_CONQUEST] != 0;
            rules[RULE_LOCKDOWN] = v[NEW_CONQUEST] == 1;
            rules[RULE_CONQUEST_HOME] = v[NEW_CONQUEST] == 2;
            break;
        case MODE_CAPTURE_THE_FLAG:
            rules[RULE_CAPTURES] = (uint8_t)v[NEW_CAPTURES];
            rules[RULE_FLAG_CRAZY] = v[NEW_CRAZY] == 0;
            rules[RULE_FLAG_RETURN] = (uint8_t)v[NEW_FLAG_RETURN];
            rules[RULE_FLAG_VEHICLES] = (uint8_t)v[NEW_FLAG_VEHICLES];
            break;
        case MODE_DEATHMATCH:
            rules[RULE_SURVIVOR] = (uint8_t)v[NEW_SURVIVOR];
            rules[RULE_KILLS] = (uint8_t)(v[NEW_SURVIVOR] ? 0 : v[NEW_KILLS]);
            rules[RULE_RESPAWN] = v[NEW_SURVIVOR] ? 0xFF : 6;
            rules[RULE_TEAMS] = (uint8_t)v[NEW_TEAMS];
            break;
        case MODE_KING_OF_THE_HILL:
            rules[RULE_HILL_TIME] = (uint8_t)(v[NEW_HILL_TIME] / 30);
            rules[RULE_HILL_MOVES] = (uint8_t)v[NEW_HILL_MOVES];
            rules[RULE_TEAMS] = (uint8_t)v[NEW_HILL_TEAMS];
            rules[RULE_HILL_SHARED] = (uint8_t)v[NEW_HILL_SHARED];
            rules[RULE_HILL_ARMOR] = (uint8_t)v[NEW_HILL_ARMOR];
            break;
        default:
            rules[RULE_KILLS] = (uint8_t)v[NEW_JUGGERNAUT_KILLS];
            rules[RULE_JUGGERNAUT_SEEN] = v[NEW_JUGGERNAUT_SEEN] != 0;
            rules[RULE_JUGGERNAUT_SEEN + 1] = v[NEW_JUGGERNAUT_SEEN] == 1;
            rules[RULE_JUGGERNAUT_HEALS] = (uint8_t)(2 * v[NEW_JUGGERNAUT_HEALS]);
            break;
    }
}

void rac4_front_new_game(
    struct rac4_front_new* out, void (*defaults)(int mode, uint8_t rules[RULE_BYTES])
) {
    const int16_t* v = g_new.values;

    start();

    uint32_t weapons = ALWAYS_HELD | (v[NEW_BOOTS] != 2 ? CHARGE_BOOTS : 0);

    memset(out, 0, sizeof *out);
    out->mode = g_new.mode;
    out->map = g_new.map;
    out->most = g_new.most;
    out->seats = g_new.seats;
    out->locked = g_new.password[0] != 0;
    rac4_front_copy(out->name, sizeof out->name, g_new.name);
    rac4_front_copy(out->password, sizeof out->password, g_new.password);

    uint8_t* rules = out->rules;

    if (defaults != NULL) {
        defaults(g_new.mode, rules);
    }

    write_mode(rules);
    rules[RULE_RADAR] = (uint8_t)v[NEW_RADAR];
    rules[RULE_PICKUPS] = v[NEW_PICKUPS] != 0;
    rules[RULE_PICKUPS_RANDOM] = v[NEW_PICKUPS] == 2;
    rules[RULE_BOOTS_ALWAYS] = v[NEW_BOOTS] == 1;
    rules[RULE_AUTOSPAWN] = (uint8_t)v[NEW_AUTOSPAWN];
    rules[RULE_AMMO] = (uint8_t)v[NEW_AMMO];
    rules[RULE_ANY_VEHICLE] = 0;

    for (int n = 0; n < RAC4_VEHICLES; n++) {
        const int on = v[NEW_VEHICLES] && g_new.vehicles[n]
                       && (rac4_front_map_vehicles(g_new.map) & 1u << n) != 0;

        rules[RULE_VEHICLES + VEHICLE_RULES[n]] = (uint8_t)on;
        rules[RULE_ANY_VEHICLE] |= (uint8_t)on;
    }

    rules[RULE_VEHICLES_ON] = rules[RULE_VEHICLES_ON + 1] = (uint8_t)v[NEW_VEHICLES];

    for (int n = 0; n < RAC4_WEAPONS; n++) {
        weapons |= g_new.weapons[n] ? 1u << WEAPON_BITS[n] : 0;
    }
    for (int n = 0; n < 4; n++) {
        rules[RULE_WEAPONS + n] = (uint8_t)(weapons >> 8 * n);
    }
}
