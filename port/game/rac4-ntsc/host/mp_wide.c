/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See mp_wide.h. */
#include "mp_wide.h"

#include <math.h>
#include <string.h>

#include "mp_ids.h"
#include "mp_net.h"
#include "openrac/game_host.h"
#include "rac4_game.h"

int func_00505B20(void); /* which of this console's players has the menu */

/* Where the game has a table: in the settings object, at one address in every program, or in the data
 * of the map, whose place each program has its own of. */
enum place {
    IN_SETTINGS,
    IN_CORE,
    IN_MAP
};

#define SLOT_OPTIONS 0x00171E00u
#define SLOT_OPTIONS_BYTES 360 /* the three tables */
#define CAMERA_MODES 3
#define MAP_DATA 0x0021E180u /* below it, and from the libraries on, nothing moves */
#define MAP_DATA_END 0x00780000u
#define MAPS_LEVEL 41 /* the program of all the maps */
#define START_PLACES 8
#define NO_TEAM 10 /* its colour is the last of a table */

static const struct {
    uint32_t at;
    uint16_t bytes;
} tables[WIDE_TABLES] = {

#define X(name, at, bytes) {at, bytes},
    MP_WIDE_SETTINGS(X) MP_WIDE_NET(X) MP_WIDE_MATCH(X) MP_WIDE_MATCH_MORE(X) MP_WIDE_RESULTS(X)
        MP_WIDE_HERO(X) MP_WIDE_COLORS(X)
#undef X
};

static struct {
    int played;              /* the last match's slots */
    int slots;               /* 0: never set, as 10 */
    uint32_t loads;          /* the program `at` is for, and one more */
    gaddr at[WIDE_TABLES];   /* this program's address of each table that is not the settings' */
    gaddr rows[WIDE_TABLES]; /* the port's rows */
} wide;

static enum place place_of(int table) {
    return table < WIDE_NET_KEPT_PLACES                                      ? IN_SETTINGS
           : tables[table].at >= MAP_DATA && tables[table].at < MAP_DATA_END ? IN_MAP
                                                                             : IN_CORE;
}

/* The port's rows, one block in the order of the tables: the settings' columns are together, as they
 * go out. */
static void make_rows(void) {
    size_t size = 0;

    for (int i = 0; i < WIDE_TABLES; i++) {
        size = (size + 15) & ~(size_t)(i >= WIDE_NET_KEPT_PLACES ? 15 : 0);
        size += (size_t)tables[i].bytes * MP_WIDE_ROWS;
    }

    gaddr next = openrac_guest_static(size + 16);

    for (int i = 0; i < WIDE_TABLES; i++) {
        next = i >= WIDE_NET_KEPT_PLACES ? (next + 15) & ~15u : next;
        wide.rows[i] = next;
        next += (gaddr)tables[i].bytes * MP_WIDE_ROWS;
    }
}

static gaddr port_rows(int table) {
    if (!wide.rows[0]) {
        make_rows();
    }

    return wide.rows[table];
}

static gaddr game_rows(int table) {
    if (place_of(table) == IN_SETTINGS) {
        const gaddr settings = GREF(gaddr, NET_SETTINGS);

        return settings ? settings + tables[table].at : 0;
    }

    if (wide.loads != rac4_program_loads() + 1) {
        for (int i = WIDE_NET_KEPT_PLACES; i < WIDE_TABLES; i++) {
            wide.at[i] = place_of(i) != IN_MAP ? tables[i].at
                         : i < WIDE_HERO_POOL  ? OPENRAC_DATA(tables[i].at)
                                               : OPENRAC_LDATA(MAPS_LEVEL, tables[i].at);
        }

        wide.loads = rac4_program_loads() + 1;
    }

    return wide.at[table];
}

int mp_wide_slots(void) {
    return wide.slots ? wide.slots : MP_DISC_SLOTS;
}

/* 00498D18 starts each row at id -1. A zero row already belongs to player zero. */
static void reset_hud(void) {
    memset(G(port_rows(WIDE_HUD_ROWS)), 0, MP_WIDE_ROWS * tables[WIDE_HUD_ROWS].bytes);
    memset(G(port_rows(WIDE_HUD_ORDER)), 0, MP_WIDE_ROWS * tables[WIDE_HUD_ORDER].bytes);

    for (int i = MP_DISC_SLOTS; i < MP_ROOM_MAX; i++) {
        GREF(int32_t, mp_wide_at(WIDE_HUD_ROWS, i)) = -1;
    }
}

void mp_wide_open(int capacity) {
    const int slots = mp_slots(capacity);

    if (slots == mp_wide_slots()) {
        return;
    }

    /* The rows of the last match are nobody's, but for its results. */
    for (int i = 0; i < WIDE_TABLES; i++) {
        if (i < WIDE_RESULT_TEAMS || i >= WIDE_HERO_POOL) {
            memset(G(port_rows(i)), 0, (size_t)tables[i].bytes * MP_WIDE_ROWS);
        }
    }

    reset_hud();
    mp_wide_settings_clear(mp_wide_settings());
    wide.slots = slots;
}

int mp_wide_result_slots(void) {
    return wide.played ? wide.played : MP_DISC_SLOTS;
}

void mp_wide_played(void) {
    wide.played = mp_wide_slots();
}

gaddr mp_wide_at(enum mp_wide_table table, int row) {
    return row < MP_DISC_SLOTS
               ? game_rows(table) + (gaddr)row * tables[table].bytes
               : port_rows(table) + (gaddr)(row - MP_DISC_SLOTS) * tables[table].bytes;
}

/* The number of a player that the game's code cut to four bits. */
static uint32_t whole(uint32_t cut, int what) {
    static uint32_t seen;

    if (what == WIDE_SEEN) {
        seen = cut;
        return cut;
    }

    return what == WIDE_WHOLE     ? seen
           : what == WIDE_CREATOR ? (uint32_t)mp_uid_creator(seen, wide.slots)
                                  : (seen >> 10 & 15) | (seen >> 14 & 1) << 4;
}

/* A team's number past the disc's colours: one of the ten again. */
static uint32_t color_of(uint32_t team) {
    return team > NO_TEAM ? (team - 1) % NO_TEAM : team;
}

/* Each team has twenty member IDs followed by its count and totals. */
#define TEAM_MEMBERS 20u
#define MORE_MEMBERS ((MP_ROOM_MAX - TEAM_MEMBERS) * 4u)
static gaddr extra_members;

static uint32_t member(uint32_t address) {
    const uint32_t offset = address - game_rows(WIDE_RESULT_TEAMS);
    const uint32_t team = offset / tables[WIDE_RESULT_TEAMS].bytes;
    const uint32_t past = offset % tables[WIDE_RESULT_TEAMS].bytes - TEAM_MEMBERS * 4u;

    if (team >= MP_ROOM_MAX || past >= MORE_MEMBERS) {
        return rac4_mp_wide_address(address, WIDE_RESULT_TEAMS);
    }

    if (!extra_members) {
        extra_members = openrac_guest_static(MP_ROOM_MAX * MORE_MEMBERS);
    }

    return extra_members + team * MORE_MEMBERS + past;
}

uint32_t rac4_mp_wide_address(uint32_t address, int table) {
    if (wide.slots <= MP_DISC_SLOTS) {
        return address;
    }

    if (table == WIDE_MEMBERS) {
        return member(address);
    }

    if (table == WIDE_HUD_RESET) {
        reset_hud();
        return address;
    }

    if (table == WIDE_CLEAR_RESULTS) {
        for (int i = WIDE_RESULT_TEAMS; i < WIDE_HERO_POOL; i++) {
            memset(G(port_rows(i)), 0, (size_t)tables[i].bytes * MP_WIDE_ROWS);
        }

        if (extra_members) {
            memset(G(extra_members), 0, MP_ROOM_MAX * MORE_MEMBERS);
        }

        return address;
    }

    if (table == WIDE_TINT) {
        return color_of(address >> 11) << 11;
    }

    if (table == WIDE_COLOR_INDEX) {
        return address < MP_ROOM_MAX ? color_of(address) : address;
    }

    if (table == WIDE_SAVED_PAD) {
        return (uint32_t)func_00505B20();
    }

    if (table == WIDE_OWN_SLOT) {
        return address % MP_DISC_SLOTS;
    }

    if (table == WIDE_START_TURN) {
        return address % START_PLACES;
    }

    /* The match and menu scans clear their arrays on entry and finish before calling out. */
    if (table == WIDE_TEAM_COUNTS || table == WIDE_TEAM_SEEN) {
        static gaddr counts;

        if (!counts) {
            counts = openrac_guest_static(MP_ROOM_MAX * (sizeof(int32_t) + 1));
        }

        return table == WIDE_TEAM_COUNTS ? counts : counts + MP_ROOM_MAX * sizeof(int32_t);
    }

    if (table == WIDE_TEAM_BYTES) {
        return wide.slots * sizeof(int32_t);
    }

    if (table >= WIDE_TABLES) {
        return wide.slots > MP_NARROW ? whole(address, table) : address;
    }

    /* An access of the game's own ten, or one that has been here before, stays. */
    const gaddr first = game_rows(table) + MP_DISC_SLOTS * (gaddr)tables[table].bytes;
    const gaddr past = address - first;

    if (past >= MP_WIDE_ROWS * (gaddr)tables[table].bytes) {
        return address;
    }

    if (table >= WIDE_COLOR_BEAM) {
        const gaddr row = past / tables[table].bytes;

        return address
               + (color_of(MP_DISC_SLOTS + row) - MP_DISC_SLOTS - row) * tables[table].bytes;
    }

    return port_rows(table) + past;
}

/* The game's pool holds the first heroes of other consoles and the port's rows the rest, past the
 * end of the console's RAM. */
gaddr mp_wide_hero(int slot) {
    if (slot < 0 || slot >= mp_wide_slots()) {
        return 0;
    }

    const gaddr hero = GREF(gaddr, mp_wide_at(WIDE_HERO_LIST, slot));

    if (hero == 0 || (hero & 3u) != 0) {
        return 0;
    }

    /* The disc's heroes, all in RAM. */
    if (hero < openrac_guest_ram_size - tables[WIDE_HERO_POOL].bytes) {
        return hero;
    }

    const gaddr past = hero - port_rows(WIDE_HERO_POOL);

    return past < tables[WIDE_HERO_POOL].bytes * MP_WIDE_ROWS ? hero : 0;
}

/* Three tables of [camera mode][slot], 120 bytes apart, and the game adds its table's address to what
 * this answers: the port's rows lie so that the same offset is free in all three. */
uint32_t rac4_mp_wide_rowoff(uint32_t slot, uint32_t row) {
    static gaddr rows;
    const uint32_t mode = row / 40, past = slot / 4 - MP_DISC_SLOTS;

    if (slot / 4 < MP_DISC_SLOTS || slot / 4 >= MP_ROOM_MAX || mode >= CAMERA_MODES) {
        return slot + row;
    }

    rows = rows ? rows : openrac_guest_static(2 * SLOT_OPTIONS_BYTES);

    return rows - SLOT_OPTIONS + past / 10 * SLOT_OPTIONS_BYTES
           + 4 * (past % 10 * CAMERA_MODES + mode);
}

int rac4_mp_wide_bound(int count) {
    return count + mp_wide_slots() - MP_DISC_SLOTS;
}

/* ---- What goes over the network ---- */

uint8_t* mp_wide_settings(void) {
    return G(port_rows(WIDE_GS_NAMES));
}

/* As the game leaves a free slot (0x0015F4A0). */
void mp_wide_settings_clear(uint8_t rows[MP_SETTINGS_WIDE]) {
    const float nobody = -1.0f;

    memset(rows, 0, MP_SETTINGS_WIDE);

    for (int i = 0; i < MP_WIDE_ROWS; i++) {
        rows[MP_WIDE_ROWS * WIDE_SKINS_AT + i] = 0xFF;
        rows[MP_WIDE_ROWS * WIDE_TEAMS_AT + i] = 0xFF;
        rows[MP_WIDE_ROWS * WIDE_CLIENTS_AT + i] = 0xFF;
        memcpy(rows + MP_WIDE_ROWS * WIDE_RANKS_AT + 4 * i, &nobody, 4);
        memcpy(rows + MP_WIDE_ROWS * WIDE_RANKS_AFTER_AT + 4 * i, &nobody, 4);
        memset(rows + MP_WIDE_ROWS * WIDE_ACCOUNTS_AT + 4 * i, 0xFF, 4);
    }
}

/* Writes the same columns for the first ten players and the extra rows. */
static void write_scores(uint8_t* out, int first, size_t rows) {
    /* Include the last row of weapon totals (seen in game code: match_send_state). */
    for (int table = WIDE_SCORE_WEAPONS_A; table <= WIDE_SCORE_LAST_2; table++) {
        const size_t size = rows * tables[table].bytes;

        memcpy(out, G(mp_wide_at(table, first)), size);
        out += size;
    }
}

/* Replaces a group of rows after the whole packet has passed its checks. */
static void read_scores(const uint8_t* in, int first, size_t rows) {
    /* The table order is shared by CHANNEL_MATCH_STATE and RELAY_WIDE_MATCH. */
    for (int table = WIDE_SCORE_WEAPONS_A; table <= WIDE_SCORE_LAST_2; table++) {
        const size_t size = rows * tables[table].bytes;

        memcpy(G(mp_wide_at(table, first)), in, size);
        in += size;
    }
}

/* Rejects non-finite times before any of the host's score columns replace the local ones. */
static int score_columns_valid(const uint8_t* in, size_t rows) {
    /* The other columns contain integers. */
    for (int i = WIDE_SCORE_WEAPONS_A; i <= WIDE_SCORE_LAST_2; i++) {
        /* Check every player's time in the two floating-point columns. */
        for (size_t k = 0; (i == WIDE_SCORE_HILL || i == WIDE_SCORE_REAL) && k < rows; k++) {
            float value;

            memcpy(&value, in + sizeof value * k, sizeof value);

            /* The HUD turns these seconds into whole numbers. */
            if (!isfinite(value)) {
                return 0;
            }
        }

        in += rows * tables[i].bytes;
    }

    return 1;
}

size_t mp_wide_match_write(uint8_t* out, size_t capacity, int slots) {
    const size_t rows = (size_t)(slots - MP_DISC_SLOTS);

    /* A narrow match has no companion packet. */
    if (slots <= MP_DISC_SLOTS || slots > MP_ROOM_MAX || capacity < rows * MP_MATCH_WIDE_ROW) {
        return 0;
    }

    write_scores(out, MP_DISC_SLOTS, rows);

    return rows * MP_MATCH_WIDE_ROW;
}

int mp_wide_match_valid(const uint8_t* in, size_t size, int slots) {
    const size_t rows = (size_t)(slots - MP_DISC_SLOTS);

    return slots > MP_DISC_SLOTS && slots <= MP_ROOM_MAX && size == rows * MP_MATCH_WIDE_ROW
           && score_columns_valid(in, rows);
}

int mp_wide_match_read(const uint8_t* in, size_t size, int slots) {
    /* Refuse a partial update before changing any player's score. */
    if (!mp_wide_match_valid(in, size, slots)) {
        return 0;
    }

    read_scores(in, MP_DISC_SLOTS, (size_t)(slots - MP_DISC_SLOTS));

    return 1;
}

/* A live packet uses the result's columns. The winner and end clock fields can carry team flag
 * counts because only the final result reads them (seen in game code: net_apply_score_message). */
enum {
    kPoints = 0x0E,
    kFlags = 0x2C,
    kScores = 0x38
};

_Static_assert(kScores + MP_DISC_SLOTS * MP_MATCH_WIDE_ROW == MATCH_STATE_BYTES, "score columns");

void mp_write_live_scores(uint8_t* body) {
    memcpy(
        body + kPoints, G(mp_wide_at(WIDE_SCORE_TEAM_POINTS, 0)), MP_DISC_SLOTS * sizeof(int16_t)
    );
    memcpy(body + kFlags, G(mp_wide_at(WIDE_SCORE_TEAM_FLAGS, 0)), MP_DISC_SLOTS);
    write_scores(body + kScores, 0, MP_DISC_SLOTS);
}

int mp_read_live_scores(const uint8_t* body) {
    const uint8_t* in = body + kScores;

    /* Keep the current scores together if either time column is broken. */
    if (!score_columns_valid(in, MP_DISC_SLOTS)) {
        return 0;
    }

    memcpy(
        G(mp_wide_at(WIDE_SCORE_TEAM_POINTS, 0)), body + kPoints, MP_DISC_SLOTS * sizeof(int16_t)
    );
    memcpy(G(mp_wide_at(WIDE_SCORE_TEAM_FLAGS, 0)), body + kFlags, MP_DISC_SLOTS);

    read_scores(in, 0, MP_DISC_SLOTS);

    return 1;
}
