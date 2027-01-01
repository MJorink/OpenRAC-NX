/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Rooms of more than ten players, up to 24. The game's tables have ten rows, one for each slot or
 * each console. It keeps those; rows 10 to 23 are the port's, in tables of its own. hostgen writes
 * each access of the game's C to such a table through rac4_mp_wide_address, and each count to ten
 * players through rac4_mp_wide_bound (mp/wide.json, port/trespasser/translator/csource/wide_c.py). In a room of ten
 * or fewer both answer what they were given. */
#ifndef OPENRAC_RAC4_MP_WIDE_H
#define OPENRAC_RAC4_MP_WIDE_H

#include <stddef.h>
#include <stdint.h>

#include "mp_protocol.h"
#include "openrac/guest.h"

/* The rows the port adds. */
#define MP_WIDE_ROWS (MP_ROOM_MAX - MP_DISC_SLOTS)

/* The tables: name, address or offset, bytes a row. The first list's are the settings object's, in
 * the order RELAY_WIDE_SETTINGS has them, then the bytes no console sends. mp/wide.json has the names
 * in this order. */
#define MP_WIDE_SETTINGS(X)                                                                        \
    X(GS_NAMES, SETTINGS_NAMES, 16)                                                                \
    X(GS_CLANS, SETTINGS_CLANS, 8)                                                                 \
    X(GS_SKINS, SETTINGS_SKINS, 1)                                                                 \
    X(GS_TEAMS, SETTINGS_TEAMS, 1)                                                                 \
    X(GS_CLIENTS, SETTINGS_CLIENTS, 1)                                                             \
    X(GS_STATES, SETTINGS_STATES, 1)                                                               \
    X(GS_RANKS, SETTINGS_RANKS, 4)                                                                 \
    X(GS_RANKS_AFTER, SETTINGS_RANKS_AFTER, 4)                                                     \
    X(GS_ACCOUNTS, SETTINGS_ACCOUNTS, 4)                                                           \
    X(GS_FLAGS, SETTINGS_FLAGS, 1)                                                                 \
    X(GS_CHANCES, SETTINGS_CHANCES, 1)

/* The network state's: by slot, but for the three by place in the list of consoles. */
#define MP_WIDE_NET(X)                                                                             \
    X(NET_KEPT_PLACES, 0x001721A0u, 8)                                                             \
    X(NET_PLACE_PARTIES, 0x001721F0u, 4)                                                           \
    X(NET_CONSOLES, 0x00172388u, 4) /* by place */                                                 \
    X(NET_REQUEST_CLIENTS, 0x001727A4u, 4)                                                         \
    X(NET_REQUEST_STATES, 0x001727CCu, 4)                                                          \
    X(NET_LAST_HEARD, 0x00172800u, 4) /* by place */                                               \
    X(NET_LAST_STATE, 0x0017292Cu, 4) /* by place */                                               \
    X(NET_SAVED, 0x00172959u, 1)                                                                   \
    X(NET_SAVED_NAMES, 0x00172963u, 16)                                                            \
    X(NET_SAVED_TEAMS, 0x00172A03u, 1)                                                             \
    X(NET_SAVED_ACCOUNTS, 0x00172A10u, 4)                                                          \
    X(NET_RECORDS, 0x01F31380u, 0xAD0) /* the players' network records */                          \
    X(NET_ALONE, 0x002121A0u, 0xC0)    /* their data in a match without a network */               \
    X(HERO_LIST, 0x003367B8u, 4)                                                                   \
    X(HUD_ROWS, 0x002F3414u, 12)                                                                   \
    X(HUD_ORDER, 0x002F348Cu, 4)                                                                   \
    X(CAMERA_MODES, 0x00171DE0u, 1) /* a player's camera mode, in the options */                   \
    X(CHOSEN_MODES, 0x001711D0u, 4) /* and the one he has chosen */

/* The match's: its scores, in the order RELAY_WIDE_MATCH has them. */
#define MP_WIDE_MATCH(X)                                                                           \
    X(SCORE_WEAPONS_A, MATCH_STATE + 0x0A8u, 18)                                                   \
    X(SCORE_WEAPONS_B, MATCH_STATE + 0x15Cu, 18)                                                   \
    X(SCORE_WEAPONS_C, MATCH_STATE + 0x210u, 18)                                                   \
    X(SCORE_WEAPONS_D, MATCH_STATE + 0x2C4u, 18)                                                   \
    X(SCORE_POINTS, MATCH_STATE + 0x378u, 4)                                                       \
    X(SCORE_HALF_0, MATCH_STATE + 0x3A0u, 2)                                                       \
    X(SCORE_HALF_1, MATCH_STATE + 0x3B4u, 2)                                                       \
    X(SCORE_HALF_2, MATCH_STATE + 0x3C8u, 2)                                                       \
    X(SCORE_HALF_3, MATCH_STATE + 0x3DCu, 2)                                                       \
    X(SCORE_HALF_4, MATCH_STATE + 0x3F0u, 2)                                                       \
    X(SCORE_HALF_5, MATCH_STATE + 0x404u, 2)                                                       \
    X(SCORE_KILLS, MATCH_STATE + 0x418u, 2)                                                        \
    X(SCORE_DEATHS, MATCH_STATE + 0x42Cu, 2)                                                       \
    X(SCORE_SUICIDES, MATCH_STATE + 0x440u, 2)                                                     \
    X(SCORE_HALF_9, MATCH_STATE + 0x454u, 2)                                                       \
    X(SCORE_HALF_10, MATCH_STATE + 0x468u, 2)                                                      \
    X(SCORE_HALF_11, MATCH_STATE + 0x47Cu, 2)                                                      \
    X(SCORE_BYTE_0, MATCH_STATE + 0x490u, 1)                                                       \
    X(SCORE_BYTE_1, MATCH_STATE + 0x49Au, 1)                                                       \
    X(SCORE_BYTE_2, MATCH_STATE + 0x4A4u, 1)                                                       \
    X(SCORE_BYTE_3, MATCH_STATE + 0x4AEu, 1)                                                       \
    X(SCORE_CAPTURES, MATCH_STATE + 0x4B8u, 1)                                                     \
    X(SCORE_BYTE_5, MATCH_STATE + 0x4C2u, 1)                                                       \
    X(SCORE_HILL, MATCH_STATE + 0x4CCu, 4)                                                         \
    X(SCORE_REAL, MATCH_STATE + 0x51Cu, 4)                                                         \
    X(SCORE_LAST_0, MATCH_STATE + 0x544u, 2)                                                       \
    X(SCORE_LAST_1, MATCH_STATE + 0x558u, 2)                                                       \
    X(SCORE_LAST_2, MATCH_STATE + 0x56Cu, 2)

/* The match's rows that each console works out for itself. Without teams everybody is a team. */
#define MP_WIDE_MATCH_MORE(X)                                                                      \
    X(SCORE_TEAM_FIRST, MATCH_STATE + 0x080u, 4) /* a team's first player */                       \
    X(SCORE_HILL_ALL, MATCH_STATE + 0x4F4u, 4)                                                     \
    X(SCORE_TEAM_POINTS, MATCH_STATE + 0x580u, 2)                                                  \
    X(SCORE_TEAM_STAGE_0, MATCH_STATE + 0x594u, 1)                                                 \
    X(SCORE_TEAM_STAGE_1, MATCH_STATE + 0x59Eu, 1)                                                 \
    X(SCORE_TEAM_STAGE_2, MATCH_STATE + 0x5A8u, 1)                                                 \
    X(SCORE_TEAM_PROGRESS, MATCH_STATE + 0x5B4u, 4)                                                \
    X(SCORE_TEAM_RATE, MATCH_STATE + 0x5DCu, 2)                                                    \
    X(SCORE_TEAM_NODES, MATCH_STATE + 0x5F0u, 1)                                                   \
    X(SCORE_TEAM_5FC, MATCH_STATE + 0x5FCu, 4)                                                     \
    X(SCORE_TEAM_TIME, MATCH_STATE + 0x624u, 4)                                                    \
    X(SCORE_TEAM_FLAGS, MATCH_STATE + 0x64Cu, 1)                                                   \
    X(KILL_PAIRS, 0x00354EA0u, 48) /* twenty 24-byte records before the node timers */

/* What a map leaves for the results screens. */
#define MP_WIDE_RESULTS(X)                                                                         \
    X(RESULT_TEAMS, MATCH_RESULTS + 0x028u, 100)                                                   \
    X(RESULT_NAMES, MATCH_RESULTS + 0x410u, 16)                                                    \
    X(RESULT_LOCAL, MATCH_RESULTS + 0x4B0u, 4)                                                     \
    X(RESULT_LEFT, MATCH_RESULTS + 0x4D8u, 4)                                                      \
    X(RESULT_TEAM_OF, MATCH_RESULTS + 0x500u, 4)                                                   \
    X(RESULT_WEAPONS_A, MATCH_RESULTS + 0x528u, 18)                                                \
    X(RESULT_WEAPONS_B, MATCH_RESULTS + 0x5DCu, 18)                                                \
    X(RESULT_HALF_2, MATCH_RESULTS + 0x690u, 2)                                                    \
    X(RESULT_KILLS, MATCH_RESULTS + 0x6A4u, 2)                                                     \
    X(RESULT_DEATHS, MATCH_RESULTS + 0x6B8u, 2)                                                    \
    X(RESULT_SUICIDES, MATCH_RESULTS + 0x6CCu, 2)                                                  \
    X(RESULT_HALF_9, MATCH_RESULTS + 0x6E0u, 2)                                                    \
    X(RESULT_HALF_10, MATCH_RESULTS + 0x6F4u, 2)                                                   \
    X(RESULT_HALF_11, MATCH_RESULTS + 0x708u, 2)                                                   \
    X(RESULT_BYTE_0, MATCH_RESULTS + 0x71Cu, 1)                                                    \
    X(RESULT_BYTE_1, MATCH_RESULTS + 0x726u, 1)                                                    \
    X(RESULT_BYTE_2, MATCH_RESULTS + 0x730u, 1)                                                    \
    X(RESULT_BYTE_3, MATCH_RESULTS + 0x73Au, 1)                                                    \
    X(RESULT_CAPTURES, MATCH_RESULTS + 0x744u, 1)                                                  \
    X(RESULT_BYTE_5, MATCH_RESULTS + 0x74Eu, 1)                                                    \
    X(RESULT_HILL, MATCH_RESULTS + 0x758u, 4)                                                      \
    X(RESULT_REAL, MATCH_RESULTS + 0x780u, 4)                                                      \
    X(RESULT_SCORES, MATCH_RESULTS + 0x7C0u, 4)                                                    \
    X(RESULT_ACCOUNTS, MATCH_RESULTS + 0x810u, 4)                                                  \
    X(RESULT_TEAM_FLAGS, MATCH_RESULTS + 0x838u, 4)                                                \
    X(RESULT_LAST_0, MATCH_RESULTS + 0x860u, 2)                                                    \
    X(RESULT_LAST_1, MATCH_RESULTS + 0x874u, 2)

/* What the game keeps for each hero of its own. From MAP_DATA on, the addresses are the maps' (level 41). */
#define MP_WIDE_HERO(X)                                                                            \
    X(HERO_POOL, 0x01F0C850u, 0x3AB0)  /* the heroes of other consoles */                          \
    X(HERO_ITEMS, 0x001D3F90u, 0x12B0) /* weapons, levels and ammo */                              \
    X(HERO_START, 0x00171B67u, 1)      /* the weapon a hero starts with */                         \
    X(HERO_MODEL, 0x001DFBF0u, 4)      /* his skin's model */                                      \
    X(HERO_TEXTURES, 0x001DFC18u, 4)   /* and its textures */                                      \
    X(HERO_BADGE, 0x00223580u, 4)                                                                  \
    X(HERO_TARGETS, 0x00248A40u, 0x110)                                                            \
    X(HERO_NEAR, 0x002765F8u, 0x80) /* the mobys around him */                                     \
    X(HERO_COUNT_SHOTS, 0x00337F8Cu, 4)                                                            \
    X(HERO_THROWN, 0x00372E30u, 4)                                                                 \
    X(HERO_HEALING, 0x0036E150u, 16)                                                               \
    X(HERO_REQUEST, 0x003919A8u, 28)   /* what is asked of him from outside */                     \
    X(HERO_SHIELDS, 0x003360E0u, 16)   /* his four shields, which his team's shots go through */   \
    X(SHOT_NORMALS, 0x00335780u, 0xF0) /* the last fifteen grounds his aim lay on, */              \
    X(SHOT_COUNT, 0x00395940u, 4)      /* and how many there were */

/* The teams' colours, eleven of each: ten teams and nobody. Without teams everybody is one, and the
 * twelfth player has the first colour again. */
#define MP_WIDE_COLORS(X)                                                                          \
    X(COLOR_BEAM, 0x0038DDA8u, 4)                                                                  \
    X(COLOR_SHOT, 0x0038DFF8u, 4)                                                                  \
    X(COLOR_TEXT, 0x00391960u, 4)                                                                  \
    X(COLOR_HERO, 0x00398070u, 3)                                                                  \
    X(COLOR_MAP, 0x00398098u, 4)                                                                   \
    X(COLOR_GLOW, 0x003980C8u, 8)                                                                  \
    X(COLOR_VEHICLE, 0x00398120u, 16)

#define MATCH_STATE 0x00354630u   /* the match's own record, in the map's data */
#define MATCH_RESULTS 0x001E0D78u /* what the results screens show */

enum mp_wide_table {
#define X(name, at, bytes) WIDE_##name,
    MP_WIDE_SETTINGS(X) MP_WIDE_NET(X) MP_WIDE_MATCH(X) MP_WIDE_MATCH_MORE(X) MP_WIDE_RESULTS(X)
        MP_WIDE_HERO(X) MP_WIDE_COLORS(X)
#undef X
            WIDE_TABLES,
    /* No tables: a player's number cut to four bits. SEEN has the value it is cut from, the next one
     * gives the whole number for the cut one (mp_ids.h). */
    WIDE_SEEN = WIDE_TABLES,
    WIDE_WHOLE,        /* a byte */
    WIDE_CREATOR,      /* the top of an id */
    WIDE_EVENT_SENDER, /* bits 10 to 14 of an event's head */
    WIDE_MEMBERS,      /* a player's place in a team's list, which holds twenty (RESULT_TEAMS) */
    WIDE_TINT, /* a team in the four bits of a model's flags, from bit 11: only its colour */
    WIDE_CLEAR_RESULTS, /* match_finish clears the previous results */
    WIDE_TEAM_COUNTS,   /* match update's local counts[10] */
    WIDE_TEAM_BYTES,    /* sizeof(counts) in its clear */
    WIDE_TEAM_SEEN,     /* local seen[10] in flag and menu updates */
    WIDE_HUD_RESET,     /* clear and mark the additional score rows unused */
    WIDE_COLOR_INDEX,   /* a colour lookup whose table varies by program */
    WIDE_SAVED_PAD,     /* a player's slot where the save's options go by pad */
    WIDE_START_TURN,    /* a player's slot as his place on the ring of eight he starts on */
    WIDE_OWN_SLOT /* a player's slot in his own weapons' ten entries, of which only his is used */
};

/* What a match on the network has for rows: 10, or the room's size past that. It holds until the
 * match is left, also when the link breaks and the game goes on alone. */
int mp_wide_slots(void);
/* `capacity` 0: no room. */
void mp_wide_open(int capacity);
/* The same for the results of the match played last: they outlive the room. */
int mp_wide_result_slots(void);
void mp_wide_played(void);

/* The address of row `row`, the game's or the port's, of any width. */
gaddr mp_wide_at(enum mp_wide_table table, int row);
/* The hero in `slot`, 0 for none, in the game's memory or in the port's. */
gaddr mp_wide_hero(int slot);

/* The rows 10 to 23 of the settings, MP_SETTINGS_WIDE bytes as RELAY_WIDE_SETTINGS has them. */
uint8_t* mp_wide_settings(void);
void mp_wide_settings_clear(uint8_t rows[MP_SETTINGS_WIDE]);

/* Writes the extra rows after the width in RELAY_WIDE_MATCH. Returns the byte count or zero. */
size_t mp_wide_match_write(uint8_t* out, size_t capacity, int slots);
/* Applies the extra score rows, returning zero for an invalid packet. */
int mp_wide_match_read(const uint8_t* in, size_t size, int slots);
/* Checks the exact size and both time columns before accepting the extra rows. */
int mp_wide_match_valid(const uint8_t* in, size_t size, int slots);

/* Writes the first ten rows and team totals in a live CHANNEL_MATCH_STATE for a late player. */
void mp_write_live_scores(uint8_t* body);
/* Applies those scores, returning zero for an invalid time column. */
int mp_read_live_scores(const uint8_t* body);

/* What the game's C calls. */
uint32_t rac4_mp_wide_address(uint32_t address, int table);
/* The options of each slot are words by option (three tables), camera mode and slot: the offset in one
 * of the tables of `slot` times 4 and `row` times 40. */
uint32_t rac4_mp_wide_rowoff(uint32_t slot, uint32_t row);
int rac4_mp_wide_bound(int count);

#endif
