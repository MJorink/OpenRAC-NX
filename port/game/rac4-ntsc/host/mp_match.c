/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See mp_match.h. The game's own network functions do the work; what is replaced is the lobby's
 * screens and Medius between them. Read in the matched C; not seen in a running game. */
#include <stdio.h>
#include <string.h>

#include "mp_controls.h"
#include "mp_log.h"
#include "mp_match.h"
#include "mp_net.h"
#include "mp_wide.h"
#include "openrac/net_hits.h"
#include "rac4_game.h"
#include "rac4_version.h"
#include "skin_model.h"

/* online_session_state, as online_session_create and 0x0076EDD8 fill it. */
#define NET_PHASE (NET_STATE + 0x00u) /* 5 library up, 7 connected, 10 in the session */
#define NET_CLIENT (NET_STATE + 0x10u)
#define NET_PLAYERS (NET_STATE + 0x14u)
#define NET_GUESTS (NET_STATE + 0x18u)
#define NET_ROOM_PLAYERS (NET_STATE + 0x20u)
#define NET_SLOTS (NET_STATE + 0x24u)
#define NET_TEAM (NET_STATE + 0x2Cu)
#define NET_SKIN (NET_STATE + 0x30u)
#define NET_ACCOUNT (NET_STATE + 0x34u)
#define NET_KEPT (NET_STATE + 0x3Cu)
#define NET_NAME (NET_STATE + 0xFEu)
#define NET_CLAN (NET_STATE + 0x144u)
#define NET_RANKS (NET_STATE + 0x164u)
#define NET_LEVEL (NET_STATE + 0x198u)
#define NET_CLOCK (NET_STATE + 0x218u)
#define NET_IS_HOST (NET_STATE + 0x250u)
#define NET_LOCAL_MATCH (NET_STATE + 0x25Cu)
#define NET_REJOINS (NET_STATE + 0x260u) /* and the two bytes after it */
#define NET_ASKED (NET_STATE + 0x634u)
#define NET_ANSWER (NET_STATE + 0x638u)
#define NET_FLAGS (NET_STATE + 0x7F8u)
#define PHASE_LIBRARY 5
#define PHASE_SESSION 10
#define NAME_BYTES 16
#define CLAN_BYTES 5

/* The mode and the rules of the next game (mp_game_options_apply). */
#define NEXT_MODE 0x0021DBC0u
#define NEXT_RULES 0x001737E8u
#define RULES_BYTES 0x58

/* How many players this console has in a level (hero_count_ptr). */
#define HERO_COUNT 0x0021DDA4u
/* The pads of this console's players, which the disc's lobby hands to the match (0x00730A08). */
#define HERO_PADS 0x0021DDD8u
#define PAD_RECORDS 0x001EE600u
#define PAD_RECORD_BYTES 0x5C0u

/* The server address of 0x0015A170: 0x27 words, which the port has no use for. */
#define ADDRESS_BYTES 0x9C
/* 0x0076E838's request on CHANNEL_ROOM_JOIN_REQUEST. */
#define REQUEST_BYTES 0x58

/* A room, its settings or its host's answer: what the game itself gives a wait (0x0015A170). */
#define WAIT_MS 15000
/* From the host's start to the map. A start further away than the second is wrong. */
#define START_MS 4000
#define START_FAR_MS 6000

/* The room waits for other maps. Local limits count only updates after this map loads. */
enum {
    kMapWaitMs = 10000,
    kStartGraceMs = 30000,
    kStartLimitMs = 150000,
    kMaxStepMs = 250
};

/* The number of bots on this console (seen in game code: level_main_loop). */
enum {
    kBotCount = 0x0021DDA8u
};

/* Fields set before the first broadcast (seen in game code: match_state_init, match_update). */
enum {
    kBegan = MATCH_STATE + 4,
    kState = MATCH_STATE + 8,
    kTeams = MATCH_STATE + 0xC
};

/* The creation time belongs to the player object. The other fields belong to its network record
 * (seen in game code: net_create_player, net_player_records_release_all and level_main_loop). */
enum {
    kPlayerObject = 0x04,
    kLocalPlayer = 0x08,
    kPlayerPresent = 0x0A,
    kReleasePending = 0x0C,
    kPlayerSpawned = 0x0E,
    kCreatedMs = 0x1C
};

/* The longest a map loads before the server gives this console up, in seconds. */
#define MAP_LOAD_S 120
#define SPLIT_LEVELS 20
#define FIRST_SPLIT 0x3C

int func_0015D818(void);
int func_0015A170(gaddr address);
int func_0015AA58(void);
void func_0015B370(void);
/* Calls the map's remote hero callback (seen in game code: net_player_record_spawn). */
void func_0015EF00(gaddr record);
void func_001608D0(int mode);
void func_0015F0D0(void);
void func_0045CA60(int level, int warp, int mission);
/* Restores the pads and requests the multiplayer menu (seen in game code: quit_prompt_callback). */
void func_004B7A68(int accepted);
/* Counts and caches the teams present (seen in game code: match_get_team_count). */
int func_0053FAC8(void);
/* Sends match state to `client`, or everyone for -1 (seen in game code: match_send_state). */
void func_00540B40(int client);
void func_L00_00707A98(void);
void func_L00_0075C110(void);

/* The last match: none, or whether its results were shown. */
enum {
    PLAYED = 1,
    PLAYED_AND_SEEN
};

/* One map's wait, kept across a change of host or a resumed link. */
struct MapStart {
    int64_t local_limit_ms; /* Monotonic deadline, zero until the local hero exists. */
    uint32_t start_ms;      /* Latest start on the room clock, or the confirmed start. */
    int released;           /* Stays set through the fade even if older settings arrive. */
    int complete;           /* Every occupied slot has had a hero on this host. */
    int64_t last_ms;        /* Last active update, or -1 during loading and reconnects. */
    int64_t waited_ms;      /* Time this console has spent trying to start. */
    int running;            /* The host announced play or the match clock started. */
    int playing;            /* The local hero entered play at least once. */
    int refused;            /* A refusal can have reason zero (ERROR_PARTY_NOT_FOUND). */
    int leaving;            /* The map still needs the settings until it shuts down. */
};

/* The game thread follows one room from staging through its rematches. */
static struct {
    enum mp_match_phase phase;
    int trouble, reason, played, hosting;
    int64_t since;
    struct mp_advert game;
    struct mp_match_player player;
    struct MapStart map;
} match;

static void enter(enum mp_match_phase phase) {
    match.phase = phase;
    match.since = openrac_net_ms();
}

static gaddr settings(void) {
    return GREF(gaddr, NET_SETTINGS);
}

/* A byte of a slot in the settings, to read or to write. */
#define slot_byte(table, slot) GREF(uint8_t, mp_wide_at(table, slot))

static int is_host(void) {
    return GREF(uint8_t, NET_IS_HOST) != 0;
}

/* The game leaves its session; the room of the server is another matter. */
static void game_out(void) {
    if (GREF(int32_t, NET_PHASE) == PHASE_SESSION) {
        func_0015B370();
    }
}

/* Leave the server room before DME tears down local objects. A settings release would erase
 * the next host's copy. A rematch calls game_out alone and still releases the old settings. */
static void stop(int trouble, int reason) {
    const int failed_start = match.phase == MATCH_PLAYING && match.map.leaving;

    /* A refused request never acquired a seat. */
    if (rac4_mp_client() && rac4_mp_client()->room.in) {
        mp_client_leave(rac4_mp_client());
    }

    game_out();
    enter(MATCH_NONE);
    match.trouble = trouble;
    match.reason = reason;

    /* A failed start was logged on the map, and has no results to show. */
    if (failed_start) {
        match.played = 0;
    } else if (trouble) {
        rac4_mp_log("the room was left or refused: trouble %d, reason %d", trouble, reason);
    }
}

static void copy_text(gaddr to, const char* from, size_t size) {
    memset(G(to), 0, size);
    memcpy(G(to), from, strnlen(from, size - 1));
}

/* The records 0x0015A170 and online_session_create read, then both. */
static int enter_session(void) {
    static gaddr address;
    const struct mp_client* c = rac4_mp_client();
    const struct mp_member* me = mp_client_member(c, c->session);

    if (!address) {
        address = openrac_guest_static(ADDRESS_BYTES);
    }

    if (GREF(int32_t, NET_PHASE) < PHASE_LIBRARY && func_0015D818() != 0) {
        return 0;
    }

    memset(G(address), 0, ADDRESS_BYTES);
    GREF(int32_t, NET_PLAYERS) = c->locals;
    GREF(int32_t, NET_GUESTS) = 0;
    GREF(int32_t, NET_ROOM_PLAYERS) = c->locals;
    GREF(int32_t, NET_SLOTS) = c->room.capacity;
    GREF(int32_t, NET_TEAM) = match.player.team;
    GREF(uint8_t, NET_SKIN) = (uint8_t)match.player.skin;
    GREF(int32_t, NET_ACCOUNT) = c->account ? c->account : c->session;
    GREF(int32_t, NET_KEPT) = 0;
    GREF(int32_t, NET_ALONE) = 0;
    GREF(int32_t, NET_LOCAL_MATCH) = 0;
    memset(G(NET_REJOINS), 0, 4);
    copy_text(NET_NAME, me ? me->name : c->name, NAME_BYTES);
    copy_text(NET_CLAN, "", CLAN_BYTES);
    GREF(uint16_t, NET_LEVEL) = (uint16_t)match.game.level;
    GREF(int32_t, NEXT_MODE) = match.game.mode;

    if (match.hosting) {
        memcpy(G(NEXT_RULES), match.game.rules, RULES_BYTES);
    }

    return func_0015A170(address) == 0 && func_0015AA58() == 0;
}

/* 0x0076E838: asks the host for the slots of this console's players. */
static void ask_for_slots(void) {
    static gaddr request;
    const struct mp_client* c = rac4_mp_client();
    char second[NAME_BYTES];

    if (!request) {
        request = openrac_guest_static(REQUEST_BYTES);
    }

    memset(G(request), 0, REQUEST_BYTES);
    GREF(int32_t, request) = c->locals;
    GREF(int32_t, request + 0x04) = GREF(int32_t, NET_ACCOUNT);
    GREF(int32_t, request + 0x08) = -1; /* no party keeps places for him */
    memcpy(G(request + 0x10), G(NET_RANKS), 0x18);

    for (gaddr i = 0; i < MP_LOCAL_MAX; i++) {
        GREF(int16_t, request + 0x28 + 2 * i) = (int16_t)match.player.team;
        GREF(uint8_t, request + 0x2C + 2 * i) = (uint8_t)match.player.skin;
    }

    memcpy(G(request + 0x30), G(NET_NAME), NAME_BYTES - 1);
    snprintf(second, sizeof second, "%.13s-2", (const char*)G(NET_NAME));
    memcpy(G(request + 0x40), second, sizeof second);
    memcpy(G(request + 0x50), G(NET_CLAN), CLAN_BYTES - 1);
    GREF(uint8_t, NET_ASKED) = 1;
    mp_client_send(
        rac4_mp_client(),
        GREF(uint8_t, NET_FLAGS) | MP_RELIABLE,
        mp_client_host(c),
        CHANNEL_ROOM_JOIN_REQUEST,
        G(request),
        REQUEST_BYTES
    );
}

/* Loads the skins, the players' options and the map (seen in game code: 0x0075C2C8). */
static void start_map(void) {
    const gaddr s = settings();
    const int locals = rac4_mp_client()->locals;
    int level = GREF(int16_t, s + SETTINGS_LEVEL);

    if (locals > 1 && level < FIRST_SPLIT) {
        level += SPLIT_LEVELS;
    }

    match.played = 0;
    match.map = (struct MapStart){.last_ms = -1};
    openrac_net_hits_reset();
    mp_client_loading(rac4_mp_client(), MAP_LOAD_S);
    /* A page's models go while the level that made them is there: the loading picture lets go of what is
     * left of them, and would look for it for ever. */
    rac4_skin_leave();
    func_L00_00707A98();
    func_L00_0075C110();
    /* Reports use the starting roster even if every guest leaves. */
    GREF(uint8_t, s + kStartingPlayers) = GREF(uint8_t, s + SETTINGS_PLAYERS);
    GREF(int32_t, GREF(gaddr, HERO_COUNT)) = locals;
    GREF(gaddr, HERO_PADS) = PAD_RECORDS;
    GREF(gaddr, HERO_PADS + 4u) = locals > 1 ? PAD_RECORDS + PAD_RECORD_BYTES : 0;
    rac4_mp_controls_start(locals);
    func_0045CA60(level, 0, -1);
    enter(MATCH_PLAYING);
}

static void follow_start(void) {
    const gaddr s = settings();

    const int32_t at = GREF(int32_t, s + SETTINGS_MAP_AT);

    /* A host who leaves the room marks his slot as started (0x0015C2D8), with no time for it. */
    if (at == -1 && is_host()) {
        GREF(uint8_t, s + SETTINGS_STATES) %= SLOT_STARTED;
    }

    if (GREF(uint8_t, s + SETTINGS_STATES) < SLOT_STARTED || at == -1) {
        enter(MATCH_STAGING);
        return;
    }

    if (match.phase == MATCH_STAGING) {
        enter(MATCH_STARTING);
    }

    const int32_t left = at - GREF(int32_t, NET_CLOCK);

    if (left <= 0 || left > START_FAR_MS) {
        start_map();
    }
}

/* Whether the slots of this console, known by its client, are in the settings. */
static int has_slot(void) {
    for (int i = 0; i < mp_wide_slots(); i++) {
        if (slot_byte(WIDE_GS_CLIENTS, i) == GREF(int32_t, NET_CLIENT)) {
            return 1;
        }
    }

    return 0;
}

/* Whether these are still the settings of the match this console came back from. A guest who loads the
 * menu faster than the host is sent them once more: the match is on in them and he has his slot, so to
 * follow them would load its map again, for him alone. */
static int last_match(void) {
    return match.played && GREF(uint8_t, settings() + SETTINGS_STATES) >= SLOT_STARTED
           && has_slot();
}

/* Returns the current record for an occupied slot, excluding objects on their way out. */
static gaddr player_record(int slot) {
    const int client = slot_byte(WIDE_GS_CLIENTS, slot);
    const gaddr record = mp_wide_at(WIDE_NET_RECORDS, slot);
    const gaddr data = GREF(gaddr, record + kPlayerObject);

    /* A departure can precede the release of the player's object by a frame. */
    if (client >= MP_ROOM_MAX || GREF(int32_t, record) != client || !data
        || !GREF(int16_t, record + kPlayerPresent) || GREF(int16_t, record + kReleasePending)
        || GREF(int32_t, data + PLAYER_SLOT) != slot) {
        return 0;
    }

    return record;
}

/* Checks a room time against this map's lifetime even when the clock wraps. */
static int on_this_map(uint32_t stamp, uint32_t now) {
    const uint32_t at = GREF(uint32_t, settings() + SETTINGS_MAP_AT);

    return (int32_t)(stamp - at) >= 0 && (int32_t)(now - stamp) >= 0;
}

/* Counts both players on a split screen and a host outside slot zero. */
static int all_loaded(struct MapStart* map, uint32_t now) {
    int ready = 0;

    /* The first player object dates the load even if its console is still waiting for other heroes
     * before reporting state 8 (seen in game code: match_level_state_reset and level_main_loop). */
    for (int slot = 0; slot < mp_wide_slots(); slot++) {
        const gaddr record = player_record(slot);

        /* A missing player prevents only the early start. */
        if (!record) {
            continue;
        }

        const gaddr data = GREF(gaddr, record + kPlayerObject);
        const uint32_t loaded = GREF(uint32_t, data + kCreatedMs);
        const uint32_t deadline = loaded + kMapWaitMs;

        /* A departure or replay must not move the first known load forward. */
        if (on_this_map(loaded, now) && (int32_t)(deadline - map->start_ms) < 0) {
            map->start_ms = deadline;
        }

        /* Only the other consoles send reports (seen in game code: level_main_loop). */
        if (mp_hero_live(slot)
            && (GREF(int16_t, record + kLocalPlayer)
                || slot_byte(WIDE_GS_STATES, slot) == SLOT_LOADED)) {
            ready++;
        }
    }

    return ready && ready == GREF(uint8_t, settings() + SETTINGS_PLAYERS);
}

/* Returns the first local slot, or -1 during loading (seen in game code: level_main_loop). */
static int local_slot(void) {
    /* Slots need not follow the order of the consoles in the room. */
    for (int slot = 0; slot < mp_wide_slots(); slot++) {
        const gaddr record = mp_wide_at(WIDE_NET_RECORDS, slot);

        /* The local flags are set before trying to publish the object. A broken link must not
         * prevent the wait from starting (seen in game code: net_create_player). */
        if (GREF(int16_t, record + kLocalPlayer) && GREF(int16_t, record + kPlayerPresent)
            && slot_byte(WIDE_GS_CLIENTS, slot) == GREF(int32_t, NET_CONSOLE)) {
            return slot;
        }
    }

    return -1;
}

/* Publishes the host's deadline and limits the local wait even with a silent host. */
static void wait_for_maps(struct MapStart* map, int64_t local) {
    const gaddr s = settings();
    const uint32_t now = GREF(uint32_t, NET_TIME);

    /* A room clock correction or a stalled reconnect cannot restart the local wait. */
    if (!map->local_limit_ms) {
        map->local_limit_ms = local + kMapWaitMs;
        map->start_ms = now + kMapWaitMs;
    }

    const uint32_t announced = GREF(uint32_t, s + SETTINGS_START);

    /* A console can finish loading after the host has started play. */
    if (!map->released && GREF(uint8_t, s + SETTINGS_STATES) == SLOT_LOADED) {
        const int valid = announced != UINT32_MAX && on_this_map(announced, now);

        /* A start outside this map's lifetime cannot tell a late player how much time is left. */
        map->start_ms = valid ? announced : now;
        map->released = 1;
    }

    /* Guests can meet the deadline even if they miss the host's start. */
    if (!map->released) {
        const int ready = all_loaded(map, now);

        /* Follow the host's deadline. An elected host also keeps any earlier load it saw. */
        if (announced != UINT32_MAX && on_this_map(announced - kMapWaitMs, now)
            && (!is_host() || (int32_t)(announced - map->start_ms) < 0)) {
            map->start_ms = announced;
        }

        /* A corrected room clock can still be behind when the local wait ends. */
        if (((is_host() && ready) || local >= map->local_limit_ms)
            && (int32_t)(map->start_ms - now) > 0) {
            map->start_ms = now;
        }

        map->released = (int32_t)(now - map->start_ms) >= 0;
    }

    /* State 7 still loads the map on older builds. State 8 starts the normal fade and cameras
     * (seen in game code: level_main_loop). */
    if (is_host() || map->released) {
        GREF(uint32_t, s + SETTINGS_START) = map->start_ms;
    }

    /* Repeat through the fade so a delayed state 7 cannot cancel the start. */
    if (map->released) {
        GREF(uint8_t, s + SETTINGS_STATES) = SLOT_LOADED;
    }
}

/* Seeds the clock once, unless the host's live match message already set it. */
static void start_clock(const struct MapStart* map) {
    /* The disc's fast path may have started play after the last network update. */
    if (!map->released || RAC4_HERE(int32_t, kBegan) != -1 || map->start_ms == UINT32_MAX) {
        return;
    }

    /* Keep the agreed time even on a host whose own load ran past it. */
    RAC4_HERE(uint32_t, kBegan) = map->start_ms;
    RAC4_HERE(int32_t, kState) = 1;

    /* Send the initial team count with the clock (seen in game code: match_update). */
    if (is_host()) {
        RAC4_HERE(int32_t, kTeams) = func_0053FAC8();
        func_00540B40(-1);
    }
}

/* Spawns remote records that arrived after the last pass of the disc's wait loop. */
static void spawn_late_players(void) {
    uint32_t sent = 0;

    /* The spawn callback installs the hero under the object's slot (seen in game code:
     * net_player_record_spawn and hero_net_spawn_remote). */
    for (int slot = 0; slot < mp_wide_slots(); slot++) {
        const gaddr record = player_record(slot);

        /* Replays of an existing object must leave its hero alone. */
        if (record && !GREF(int16_t, record + kLocalPlayer)
            && !GREF(int16_t, record + kPlayerSpawned) && !mp_hero(slot)) {
            const int client = GREF(int32_t, record);

            func_0015EF00(record);

            /* A map with no callback leaves the record for another pass. */
            if (!mp_hero(slot)) {
                continue;
            }

            /* Zero makes the game recount heroes and teams for the victory checks on the next
             * frame (seen in game code: match_update, match_count_players). */
            RAC4_HERE(int32_t, MATCH_STATE + 0x6C) = 0;
            RAC4_HERE(int32_t, MATCH_STATE + 0x70) = 0;
            /* The team count has a separate cache (seen in game code: match_get_team_count). */
            RAC4_HERE(int32_t, 0x00220DD8u) = 0;

            /* Send the running match once per console even when both split-screen heroes arrive. */
            if (is_host() && !(sent & (1u << client))) {
                func_00540B40(client);
                sent |= 1u << client;
            }
        }
    }
}

void rac4_mp_match_before_update(void) {
    /* Older guests cannot spawn a missing player in play. Keep sending the deadline with state 7
     * until all heroes appear, so those guests still have their full wait to spawn them. */
    if (match.phase != MATCH_PLAYING || match.map.leaving || !match.map.released
        || match.map.complete || !is_host() || !settings() || GREF(int32_t, NET_ALONE)
        || !rac4_in_level() || GREF(int32_t, OPENRAC_DATA(CHANGE_PENDING))) {
        return;
    }

    /* A vacated slot no longer needs a hero. */
    for (int slot = 0; slot < mp_wide_slots(); slot++) {
        /* The game sees state 8 again after the network update. */
        if (slot_byte(WIDE_GS_CLIENTS, slot) != UINT8_MAX && !mp_hero(slot)) {
            GREF(uint8_t, settings() + SETTINGS_STATES) = SLOT_STARTED;
            return;
        }
    }

    match.map.complete = 1;
}

/* Checks the clock set by match_update or the host's message (seen in game code: match_update). */
static int clock_started(void) {
    return RAC4_HERE(int32_t, kState) == 1 && RAC4_HERE(int32_t, kBegan) != -1;
}

/* Checks the start before wait_for_maps can write this console's own fallback into the settings. */
static int start_announced(const struct MapStart* map) {
    const gaddr setup = settings();

    /* The match clock can reach a late player before the settings. */
    if (clock_started()) {
        return 1;
    }

    /* The room's countdown closes the room before anyone has loaded. */
    if (!setup) {
        return 0;
    }

    const uint32_t announced = GREF(uint32_t, setup + SETTINGS_START);
    const int loaded = GREF(uint8_t, setup + SETTINGS_STATES) == SLOT_LOADED;

    /* A guest can release itself without hearing from the host. A host writes its own deadline. */
    if (map->local_limit_ms && announced == map->start_ms
        && ((map->released && loaded) || is_host())) {
        return 0;
    }

    return loaded || (announced != UINT32_MAX && on_this_map(announced, GREF(uint32_t, NET_TIME)));
}

/* Frees the seat before the map releases its objects. Level zero finishes the session teardown. */
static void abandon_start(struct mp_client* client, const char* reason) {
    /* A live link can carry a refusal without closing. */
    const int error = match.map.refused ? match.reason : rac4_mp_ended();

    match.map.leaving = 1;
    rac4_mp_log(
        "cannot start match: %s, server reason %d, waited %lld ms",
        reason,
        error,
        (long long)match.map.waited_ms
    );

    /* A removal already freed the seat. */
    if (client && client->room.in) {
        mp_client_leave(client);
    }

    /* The quit callback reads the local slot to restore controls (seen in game code:
     * player_options_apply_to_controllers). Without it, request the same level directly. */
    if (settings() && has_slot()) {
        func_004B7A68(1);
    } else {
        func_0045CA60(0, 0, -1);
    }
}

/* Only a single online player can be left behind by the room. */
static int single_player_online(const struct mp_client* client) {
    const int level = GREF(int32_t, CURRENT_LEVEL);
    const gaddr bots = GREF(gaddr, kBotCount);

    return level >= MATCH_OVERLAY && level < FIRST_SPLIT && !GREF(int32_t, NET_LOCAL_MATCH)
           && (!bots || !GREF(int32_t, bots))
           && (!client || (client->locals == 1 && !client->room.campaign));
}

/* Gives a stalled console time to join late, even if the room clock jumped while it was stopped. */
static void check_start(struct mp_client* client, int slot, int64_t now_ms) {
    struct MapStart* map = &match.map;

    /* Death, spectating and respawns cannot restart this timer. */
    if (map->playing || !single_player_online(client)) {
        return;
    }

    /* Network updates also run during loading. The level frame count covers a missing player
     * record once the loop is drawing frames (seen in game code: level_main_loop). */
    if ((map->last_ms < 0 && slot < 0 && !GREF(uint32_t, OPENRAC_LDATA(0, 0x0022218Cu)))
        || (client && (client->resume.until || client->phase == MP_RESUMING))) {
        map->last_ms = -1;
        return;
    }

    /* A lost seat cannot recover on this map, even if the fade finishes on this update. */
    if (!client || !client->room.in || map->refused) {
        const char* cause = map->refused ? "server refused" : "room ended";

        /* A host's removal carries its own notice. */
        abandon_start(client, match.trouble == TROUBLE_KICKED ? "kicked" : cause);
        return;
    }

    /* Play mode can arrive without a usable local player or a match clock. */
    if (GREF(int32_t, GAME_MODE) == MODE_PLAY && slot >= 0 && mp_hero_live(slot)
        && clock_started()) {
        map->playing = 1;
        return;
    }

    /* Ignore time spent suspended or blocked inside a load. */
    if (map->last_ms >= 0 && now_ms > map->last_ms) {
        const int64_t step = now_ms - map->last_ms;

        map->waited_ms += step > kMaxStepMs ? kMaxStepMs : step;
    }

    map->last_ms = now_ms;
    map->running |= start_announced(map);

    /* Without a start, allow the full loading allowance of older servers. */
    if (map->running && map->waited_ms >= kStartGraceMs) {
        abandon_start(client, "match running without local player");
    } else if (map->waited_ms >= kStartLimitMs) {
        abandon_start(client, "no start received");
    }
}

/* Follows the room's start only on its loaded online map. */
static void update_map(struct mp_client* client, int64_t now_ms) {
    const int mode = GREF(int32_t, GAME_MODE);

    /* End the server's loading allowance once per map, even if local play starts later. */
    if (!match.played) {
        /* A closed link has no loading allowance left. */
        if (client && client->room.in) {
            mp_client_loading(client, 0);
        }

        match.played = PLAYED;
    }

    /* The map's overlay also runs during loading and on the way back to staging. */
    if (match.map.leaving || GREF(int32_t, NET_ALONE) || RAC4_HERE(int32_t, CHANGE_PENDING)
        || (mode != MODE_ASSEMBLE && mode != MODE_PLAY)) {
        return;
    }

    /* The wait can end without a player object or even the room settings. */
    const int slot = settings() && !match.map.playing ? local_slot() : -1;

    /* A first playable frame at the deadline still counts as a successful start. */
    if (mode == MODE_PLAY && match.map.local_limit_ms && settings()) {
        start_clock(&match.map);
    }

    check_start(client, slot, now_ms);

    /* The game still reads the settings on the way out. */
    if (match.map.leaving || !settings()) {
        return;
    }

    /* Restore the host's local state after publishing the deadline for older guests. */
    if (match.map.released && is_host()) {
        GREF(uint8_t, settings() + SETTINGS_STATES) = SLOT_LOADED;
    }

    /* Once the wait starts, a missing record cannot suspend it. */
    if (mode == MODE_ASSEMBLE && (match.map.local_limit_ms || slot >= 0)) {
        wait_for_maps(&match.map, now_ms);
    } else if (mode == MODE_PLAY && match.map.local_limit_ms) {
        spawn_late_players();
    }
}

void rac4_mp_match_update_at(int64_t now_ms) {
    struct mp_client* c = rac4_mp_client();
    const int late = now_ms - match.since > WAIT_MS;

    if (match.phase == MATCH_NONE) {
        return;
    }

    if (GREF(int32_t, CURRENT_LEVEL) != 0) {
        /* The map can still take players after the server counts this console as present. */
        if (match.phase == MATCH_PLAYING && rac4_in_level()) {
            update_map(c, now_ms);
        }

        return;
    }

    /* Level zero still runs during the outgoing transition. The map needs its settings. */
    if (match.phase == MATCH_PLAYING && !match.played) {
        return;
    }

    /* Skip both results and automatic re-entry for a map this player never joined. */
    if (match.phase == MATCH_PLAYING && match.map.leaving) {
        stop(match.trouble == TROUBLE_KICKED ? TROUBLE_KICKED : TROUBLE_START, match.reason);
        return;
    }

    if (!c || (!c->room.in && match.phase > MATCH_ENTERING)) {
        stop(match.trouble ? match.trouble : TROUBLE_LINK, 0);
        return;
    }

    /* An invitation led into a campaign, whose room is another's (coop_room.c). */
    if (c->room.campaign) {
        enter(MATCH_NONE);
        return;
    }

    switch (match.phase) {
        case MATCH_PLAYING:
            /* Level 0 again. The change to the map takes some frames, so it is known by the match
             * having been played. Until the lobby's data is in, the next map would start without
             * models for its heroes. */
            if (match.played && !GREF(int32_t, OPENRAC_DATA(CHANGE_PENDING))
                && GREF(uint8_t, RAC4_LOBBY_DATA)) {
                game_out();
                match.hosting = c->room.host == c->session;

                if (match.hosting) {
                    mp_client_started(c, 0);
                }

                enter(MATCH_ENTERING);
            }

            break;
        case MATCH_ENTERING:
            if (c->room.in && mp_client_index(c) >= 0) {
                enter(MATCH_SETTINGS);

                if (!enter_session()) {
                    stop(TROUBLE_LINK, 0);
                }
            } else if (late) {
                stop(TROUBLE_NO_ANSWER, 0);
            }

            break;
        case MATCH_SETTINGS:
            if (settings()) {
                if (last_match()) {
                    /* The host is still in the match or on his way back: his next settings count, however
                     * long he loads. The server puts out a host who never comes. */
                    match.since = openrac_net_ms();

                    if (!is_host()) {
                        break;
                    }

                    /* He has gone, and the room is this console's. */
                    GREF(uint8_t, settings() + SETTINGS_STATES) %= SLOT_STARTED;
                    GREF(int32_t, settings() + SETTINGS_MAP_AT) = -1;
                    mp_client_started(c, 0);
                }

                if (is_host() || has_slot()) {
                    enter(MATCH_STAGING);
                } else {
                    ask_for_slots();
                    enter(MATCH_ASKING);
                }
            } else if (late) {
                stop(TROUBLE_NO_ANSWER, 0);
            }

            break;
        case MATCH_ASKING: {
            const int answer = GREF(int32_t, NET_ANSWER);

            if (GREF(uint8_t, NET_ASKED) && !late) {
                break;
            }

            if (GREF(uint8_t, NET_ASKED)) {
                GREF(uint8_t, NET_ASKED) = 0;
                stop(TROUBLE_NO_ANSWER, 0);
            } else if (answer == JOIN_ACCEPTED) {
                enter(MATCH_STAGING);
            } else {
                stop(answer, 0);
            }

            break;
        }
        case MATCH_STAGING:
        case MATCH_STARTING:
            if (settings()) {
                follow_start();
            } else {
                stop(TROUBLE_LINK, 0);
            }

            break;
        default:
            break;
    }
}

static int free_to_enter(void) {
    const struct mp_client* c = rac4_mp_client();

    return c && c->phase == MP_READY && !c->room.in && match.phase == MATCH_NONE;
}

void rac4_mp_match_rules(int mode, uint8_t rules[RULES_BYTES]) {
    func_001608D0(mode);
    memcpy(rules, G(NEXT_RULES), RULES_BYTES);
}

/* A guest's map, mode and rules come with the host's settings. */
static int entering(const struct mp_match_player* player, int hosting) {
    match.player = *player;
    match.hosting = hosting;
    match.trouble = match.reason = match.played = 0;
    enter(MATCH_ENTERING);

    return 1;
}

int rac4_mp_match_create(const struct mp_advert* game, const struct mp_match_player* player) {
    if (!free_to_enter() || !mp_client_create(rac4_mp_client(), game)) {
        return 0;
    }

    match.game = *game;

    return entering(player, 1);
}

int rac4_mp_match_create2(
    const struct mp_advert* game,
    const struct mp_match_player* player,
    const uint8_t* rest,
    size_t size
) {
    if (!free_to_enter() || !mp_client_create2(rac4_mp_client(), game, rest, size)) {
        return 0;
    }

    match.game = *game;

    return entering(player, 1);
}

int rac4_mp_match_join(const char* code, const struct mp_match_player* player) {
    if (!free_to_enter() || !mp_client_join(rac4_mp_client(), code)) {
        return 0;
    }

    match.game = (struct mp_advert){0};

    return entering(player, 0);
}

int rac4_mp_match_join2(const struct mp_match_player* player, const uint8_t* rest, size_t size) {
    if (!free_to_enter() || !mp_client_join2(rac4_mp_client(), rest, size)) {
        return 0;
    }

    match.game = (struct mp_advert){0};

    return entering(player, 0);
}

int rac4_mp_match_invited(const struct mp_match_player* player) {
    if (!free_to_enter() || !mp_client_invited(rac4_mp_client())) {
        return 0;
    }

    match.game = (struct mp_advert){0};

    return entering(player, 0);
}

void rac4_mp_match_leave(void) {
    if (match.phase != MATCH_NONE) {
        stop(TROUBLE_NONE, 0);
    }
}

int rac4_mp_match_change(int slot, int team, int skin, int ready) {
    uint8_t body[kSlotBytes] = {0};

    if (match.phase != MATCH_STAGING || slot < 0 || slot >= mp_wide_slots() || skin < 0
        || skin >= MP_SKINS || team < 0 || team >= mp_wide_slots()
        || slot_byte(WIDE_GS_CLIENTS, slot) != GREF(int32_t, NET_CLIENT)) {
        return 0;
    }

    match.player.team = team;
    match.player.skin = skin;

    if (is_host()) {
        slot_byte(WIDE_GS_TEAMS, slot) = (uint8_t)team;
        slot_byte(WIDE_GS_SKINS, slot) = (uint8_t)skin;
        slot_byte(WIDE_GS_STATES, slot) = ready ? SLOT_READY : SLOT_JOINED;
        return 1;
    }

    body[0] = (uint8_t)slot;
    body[4] = (uint8_t)team;
    body[5] = (uint8_t)skin;
    memcpy(body + 7, G(mp_wide_at(WIDE_GS_NAMES, slot)), NAME_BYTES - 1);
    memcpy(body + 0x17, G(mp_wide_at(WIDE_GS_CLANS, slot)), CLAN_BYTES - 1);

    /* The host takes the names and colours with any state but ready (0x0015FE78). */
    const int to = mp_client_host(rac4_mp_client());
    const int flags = GREF(uint8_t, NET_FLAGS) | MP_RELIABLE;

    mp_client_send(rac4_mp_client(), flags, to, CHANNEL_SLOT_UPDATE, body, sizeof body);

    if (ready) {
        body[kSlotState] = SLOT_READY;
        mp_client_send(rac4_mp_client(), flags, to, CHANNEL_SLOT_UPDATE, body, sizeof body);
    }

    return 1;
}

int rac4_mp_match_can_start(void) {
    const struct mp_client* client = rac4_mp_client();

    /* A new seat may still be on its way from the server. */
    if (match.phase != MATCH_STAGING || !settings() || !is_host() || !client || !client->room.in
        || client->pending.count || client->room.host != client->session) {
        return 0;
    }

    const int host = mp_client_index(client);

    /* The host can take over before the game assigns its client number. */
    if (host < 0 || host != GREF(int32_t, NET_CLIENT)) {
        return 0;
    }

    int seated[MP_ROOM_MAX] = {0};
    int consoles = 0;

    /* The game can still have a slot for a departing guest. */
    for (int slot = 0; slot < mp_wide_slots(); slot++) {
        const int owner = slot_byte(WIDE_GS_CLIENTS, slot);

        /* Unused slots have no player to wait for. */
        if (owner == UINT8_MAX) {
            continue;
        }

        /* Only confirmed members count towards the room total. */
        if (owner >= MP_ROOM_MAX || !mp_client_member_at(client, owner)) {
            return 0;
        }

        /* START speaks for the host's console. Each guest needs READY on every slot. */
        if (owner != host && slot_byte(WIDE_GS_STATES, slot) != SLOT_READY) {
            return 0;
        }

        /* A split screen uses two slots but only one seat on the server. */
        if (!seated[owner]) {
            seated[owner] = 1;
            consoles++;
        }
    }

    /* A guest can be in the room before the host receives its slot request. */
    return consoles == client->room.count;
}

int rac4_mp_match_start(void) {
    if (!rac4_mp_match_can_start()) {
        return 0;
    }

    const gaddr s = settings();

    /* The server closes the room first, so that nobody comes in between. */
    if (!mp_client_started(rac4_mp_client(), 1)) {
        return 0;
    }

    GREF(int32_t, s + SETTINGS_MAP_AT) = GREF(int32_t, NET_CLOCK) + START_MS;
    GREF(uint8_t, s + SETTINGS_STATES) = SLOT_STARTED;
    func_0015F0D0();

    return 1;
}

enum mp_match_phase rac4_mp_match_phase(void) {
    return match.phase;
}

int rac4_mp_match_trouble(void) {
    const int trouble = match.trouble;

    /* A kick during loading belongs to the next menu, even if the lobby still ticks. */
    if (match.phase == MATCH_PLAYING) {
        return TROUBLE_NONE;
    }

    match.trouble = 0;

    return trouble;
}

int rac4_mp_match_reason(void) {
    return match.reason;
}

int rac4_mp_match_countdown(void) {
    if (match.phase != MATCH_STARTING || !settings()) {
        return -1;
    }

    const int left = GREF(int32_t, settings() + SETTINGS_MAP_AT) - GREF(int32_t, NET_CLOCK);

    return left <= 0 ? 0 : (left + 999) / 1000;
}

int rac4_mp_match_played(int seen) {
    /* The menu can ask for results before the first network update on level zero. */
    const int fresh =
        match.played == PLAYED && !match.map.leaving && GREF(int32_t, CURRENT_LEVEL) == 0;

    if (fresh && seen) {
        match.played = PLAYED_AND_SEEN;
    }

    return fresh;
}

void rac4_mp_match_refused(int reason) {
    /* Only errors that invalidate this seat or game end a start. */
    if (match.phase == MATCH_PLAYING && !match.map.playing
        && (reason == ERROR_GAME_DATA || reason == ERROR_NOT_IN_PARTY
            || reason == ERROR_PARTY_NOT_FOUND || reason == ERROR_INCOMPATIBLE
            || reason == ERROR_OTHER_GAME || reason == ERROR_MODS)) {
        match.map.refused = 1;
        match.reason = reason;
    }

    /* A rejected join never reached the map. */
    if (match.phase == MATCH_ENTERING) {
        stop(TROUBLE_REQUEST, reason);
    }
}

void rac4_mp_match_out(int kicked) {
    /* Keep the host's reason until the map can leave. The exit logs it once. */
    if (match.phase != MATCH_NONE && kicked) {
        match.trouble = TROUBLE_KICKED;
    }
}
