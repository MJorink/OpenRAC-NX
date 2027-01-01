/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's online protocol inside a relay: the game's channels with their sizes, its two net
 * objects, its maps, and the port's relay kinds, which are Up Your Arsenal's. Each size is what the
 * game's own handler consumes (NTSC-U; the function is named beside it). Fields are little-endian.
 * The study is docs/MP_PROTOCOL.md. The server's wire is openrac/net_wire.h. */
#ifndef OPENRAC_RAC4_MP_PROTOCOL_H
#define OPENRAC_RAC4_MP_PROTOCOL_H

#include <stdint.h>

/* The disc's room: ten slots, ten heroes, ten DME clients (0x0015A170). The game's records have this
 * many rows. */
#define MP_DISC_SLOTS 10
/* The largest room, on the wire and in what the port keeps for each player. A message names a player
 * as mp_ids.h has it. */
#define MP_ROOM_MAX 24
/* The largest room this build makes or enters, and what CREATE GAME starts with. Past the game's own
 * tables and ids, which end at 10 rows and 16 players, the port keeps the rows (docs/MP_PROTOCOL.md,
 * section 9). */
#ifndef MP_ROOM_LIMIT
#define MP_ROOM_LIMIT MP_ROOM_MAX
#endif
_Static_assert(MP_ROOM_LIMIT <= MP_ROOM_MAX, "every player has a row");

/* The slots of a room of `capacity`: the game's ten, more in a wider one. */
static inline int mp_slots(int capacity) {
    return capacity <= MP_DISC_SLOTS ? MP_DISC_SLOTS
           : capacity < MP_ROOM_MAX  ? capacity
                                     : MP_ROOM_MAX;
}

/* The players of one console: online_session_state + 0x14, and 0x18 more in split screen. */
#define MP_LOCAL_MAX 2

/* The server keeps the games of a family apart. Both discs at 60 Hz share the rooms. */
#define MP_FAMILY "rac4-60-1"
#define MP_VERSION "rac4-online-1"
/* The rooms that play the campaign together, one player a console (Server, docs/deadlocked.md). */
#define MP_COOP_FAMILY "rac4-coop-1"
#define MP_COOP_LEAST 2
#define MP_COOP_MOST 4
#define MP_COOP_LEVEL_FIRST 21
#define MP_COOP_LEVEL_LAST 35
#define MP_COOP_DIFFICULTIES 5

/* Their messages, beside the game's own channels, and what the server lets through: the pads, to
 * everybody; what the games agree on; a piece of a game's memory, to one. */
enum mp_coop_channel {
    MP_COOP_INPUT = 40,
    MP_COOP_CONTROL = 41,
    MP_COOP_STATE = 42
};

#define MP_COOP_INPUT_LEAST 16
#define MP_COOP_INPUT_MOST 420
#define MP_COOP_CONTROL_LEAST 4
#define MP_COOP_CONTROL_MOST 1024
#define MP_COOP_STATE_LEAST 4
#define MP_COOP_STATE_MOST 4096

/* The classes of a DME message. */
#define MP_CLASS_DME 0
#define MP_CLASS_GAME 2

/* The game's channels, in the order it registers them: 0 to 18 by 0x0015DDF0 with the receivers
 * net_on_message_N, the rest by 0x0015E848. */
enum rac4_mp_channel {
    CHANNEL_PLAYER_STATE_CHANGE = 0, /* 0x1C, L00_00702ED0 */
    CHANNEL_DAMAGE_EVENT = 1,        /* 0x1C, L00_00702F60 */
    CHANNEL_PROXIMITY_TRIGGER = 2,   /* 3, L00_00703778 */
    CHANNEL_VEHICLE_UPDATE = 3,      /* 0x18, or 0x12 with bit 2 of byte 0, L00_007033C8 */
    CHANNEL_PLAYER_KILLED = 4,       /* 0x18, L00_00703488 */
    CHANNEL_MATCH_STATE = 5,         /* 0x4E8, L00_00703718 */
    CHANNEL_UNUSED_6 = 6,
    CHANNEL_UNUSED_7 = 7,
    CHANNEL_UNUSED_8 = 8,
    CHANNEL_PLAYER_STATE_STREAM = 9, /* 0x18 and a packed pad, L00_00703140 */
    CHANNEL_PLAYER_SPAWN = 10,       /* 0x20, L00_00703218 */
    CHANNEL_OBJECT_LINK = 11,        /* 8, L00_007032A8 */
    CHANNEL_GUBER_EVENT = 12,        /* 12 and a count in bits 4 to 9, L00_00702D78 */
    CHANNEL_HIT_CLAIM = 13,          /* the port's own, 52 (Up Your Arsenal's mp_hits.h) */
    CHANNEL_WEAPON_FIRE = 14,        /* 0x28, L00_00703320 */
    CHANNEL_KNOCKBACK = 15,          /* 0x10, L00_007034B8 */
    CHANNEL_JUGGERNAUT = 16,         /* 1, 0x0054AFB8 */
    CHANNEL_PLAY_ON_ALONE = 17,      /* 1: the named client goes on offline, L00_00703588 */
    CHANNEL_UNUSED_18 = 18,          /* 0x100, no sender found */
    CHANNEL_ROOM_JOIN_REQUEST = 19,  /* 0x58, 0x00160068 */
    CHANNEL_SLOT_UPDATE = 20,        /* 0x20, 0x0015FE78 */
    CHANNEL_ROOM_JOIN_ANSWER = 21,   /* 0xF8, 0x00160788 */
    CHANNEL_TALKING_FLAG = 22,       /* 4, 0x0015FE10 */
    CHANNEL_MATCH_RULES = 23,        /* 0x58, 0x00160AC0 */
    MP_CHANNELS = 24
};

#define MATCH_STATE_BYTES 0x4E8
#define MATCH_STATE_KIND 0x0C /* u8: the match's phase, or the result */
#define MATCH_FINAL 0x82
/* A CHANNEL_DAMAGE_EVENT of this kind is a mine's: flags at 0xC, its guber, then its player << 16 and
 * its number (L00_0057E288). */
#define MINE_KIND 0x18
#define KIND_MINE 0x0E
#define MINE_GUBER 0x10
#define MINE_NUMBER 0x14
#define PLAYER_STREAM_HEAD 0x18
#define PLAYER_STREAM_EXTENSION 0x11

/* The slot message and the state within it (seen in game code: net_on_player_update). */
enum {
    kSlotBytes = 0x20,
    kSlotState = 6
};

/* The state byte of a slot (settings + 0x10E, slot update + 6): 1, 2, 3, 6 and 7 are read in 0x0015FE78,
 * the others follow Up Your Arsenal, whose handler is the same. */
enum rac4_mp_slot_state {
    SLOT_JOINED = 0,
    SLOT_LEAVES = 1,
    SLOT_RELEASED = 2,
    SLOT_LEFT_MATCH = 3,
    SLOT_REMOVED = 4,
    SLOT_READY = 6,
    SLOT_STARTED = 7,
    SLOT_LOADED = 8
};

/* The answer to a request to join. */
enum rac4_mp_join_answer {
    JOIN_ACCEPTED = 1,
    JOIN_ROOM_FULL = 2,
    JOIN_ALREADY_THERE = 3, /* or not known to DME */
    JOIN_MATCH_STARTED = 5,
    JOIN_REFUSED_ACCOUNT = 7 /* 0x0015F368 knows the account */
};

/* The net objects' types, in the order 0x0015E848 defines them. */
enum rac4_mp_object {
    OBJECT_PLAYER_DATA = 0,
    OBJECT_GAME_SETTINGS = 1,
    MP_OBJECT_TYPES = 2
};

#define PLAYER_DATA_BYTES 0xC0
#define GAME_SETTINGS_BYTES 0x1C4
#define MP_SKINS 22

/* Fields of OBJECT_PLAYER_DATA. */
#define PLAYER_SLOT 0x54

/* The fields the game replicates, in the order it registers them. An update names each by its place
 * here; the other bytes are each console's own. */
struct rac4_mp_field {
    uint8_t offset, size;
};

#define PLAYER_FIELDS 17
extern const struct rac4_mp_field rac4_mp_player_fields[PLAYER_FIELDS];

/* Fields of OBJECT_GAME_SETTINGS (online_session_create). */
#define SETTINGS_NAMES 0x000       /* char[MP_DISC_SLOTS][16], as the others up to the accounts */
#define SETTINGS_CLANS 0x0A0       /* char[10][8] */
#define SETTINGS_SKINS 0x0F0       /* u8[10] */
#define SETTINGS_TEAMS 0x0FA       /* u8[10], 0xFF for a free slot */
#define SETTINGS_CLIENTS 0x104     /* u8[10], the DME client, 0xFF for a free slot */
#define SETTINGS_STATES 0x10E      /* u8[10], enum rac4_mp_slot_state */
#define SETTINGS_FLAGS 0x118       /* u8[10], each console's own */
#define SETTINGS_RANKS 0x124       /* float[10] */
#define SETTINGS_RANKS_AFTER 0x14C /* float[10] */
#define SETTINGS_ACCOUNTS 0x174    /* s32[10] */
#define SETTINGS_START 0x19C       /* s32, -1 before the start */
#define SETTINGS_MAP_AT 0x1A0   /* s32, when the map comes on the room's clock; -1 before the start */
#define SETTINGS_LEVEL 0x1A4       /* s16 */
#define SETTINGS_PLAYERS 0x1A6     /* u8 */
#define SETTINGS_MODE 0x1A9        /* u8 */
#define SETTINGS_TALKING 0x1AC     /* u16, a bit for each client */
#define SETTINGS_CHANCES 0x1AF     /* u8[10], 0 to 2 by chance */
#define SETTINGS_SEED 0x1BC        /* s32 */
#define SETTINGS_HANDLE 0x1C0      /* s32, the object's id on each console */

/* Player count at map load (seen in game code: mp_lobby_menu_start_game). */
enum {
    kStartingPlayers = 0x1A8
};

/* The modes, settings + 0x1A9, in the order of the create screen's names (mp_game_options_apply). */
enum rac4_mp_mode {
    MODE_CONQUEST = 0,
    MODE_CAPTURE_THE_FLAG = 1,
    MODE_DEATHMATCH = 2,
    MODE_KING_OF_THE_HILL = 3,
    MODE_JUGGERNAUT = 4,
    MP_MODES = 5
};

/* Returns the colours offered when teams are on (seen in game code: mp_lobby_menu_team_limit). */
static inline int mp_team_limit(int mode) {
    /* Conquest has two sides. */
    if (mode == MODE_CONQUEST) {
        return 2;
    }

    /* Four flag stands, otherwise one colour per disc slot (seen in game code: net_pick_team). */
    return mode == MODE_CAPTURE_THE_FLAG ? 4 : MP_DISC_SLOTS;
}

/* The rows of slots 10 to 23 in RELAY_WIDE_SETTINGS, a column at a time: names, clans, skins, teams,
 * clients, states, both ranks, accounts. A column
 * begins at the rows before it times its place in a row. Free rows have the client 0xFF. */
#define WIDE_NAMES_AT 0
#define WIDE_CLANS_AT 16
#define WIDE_SKINS_AT 24
#define WIDE_TEAMS_AT 25
#define WIDE_CLIENTS_AT 26
#define WIDE_STATES_AT 27
#define WIDE_RANKS_AT 28
#define WIDE_RANKS_AFTER_AT 32
#define WIDE_ACCOUNTS_AT 36
#define MP_SETTINGS_WIDE_ROW 40
#define MP_SETTINGS_WIDE (MP_SETTINGS_WIDE_ROW * (MP_ROOM_MAX - MP_DISC_SLOTS))
/* A slot's row in RELAY_WIDE_MATCH. */
#define MP_MATCH_WIDE_ROW 120

/* The kinds of the port's relay, Up Your Arsenal's (the server queues by them). Deadlocked does not
 * need the port's own room (6, 7): its settings object has the slots. The wide ones come right before
 * the settings and before a CHANNEL_MATCH_STATE, to the same players, in rooms wider than ten. */
enum rac4_mp_relay_kind {
    RELAY_ROOM_PACKET = 1,
    RELAY_OBJECT = 2,
    RELAY_OBJECT_RELEASE = 3,
    RELAY_WIDE_SETTINGS = 4,
    RELAY_WIDE_MATCH = 5,
    RELAY_REPLAY = 8,
    RELAY_KINDS = 9,
    RELAY_TYPED = 10
};

/* The most a relay carries after its kind. */
#define MP_PACKET_MAX 0x700

/* DME's send flags: with neither bit the message may be lost or replaced. The game sends movement
 * with the second. */
#define MP_RELIABLE 0x50
#define MP_REPLACED 0x80

/* One of the eleven online maps. A map's split-screen program is its number and 20. */
struct rac4_mp_map {
    int level;
    const char* name;
};

#define MP_MAPS 11

/* mp_validate.c */

/* Returns the online map `n`, NULL past the last. */
const struct rac4_mp_map* rac4_mp_map(int n);

/* Returns the program that plays `level` with `locals` players here, 0 when it is no online map. */
int rac4_mp_level(int level, int locals);

#endif
