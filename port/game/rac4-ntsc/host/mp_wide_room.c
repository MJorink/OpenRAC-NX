/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A room wider than ten where the game's own functions keep ten rows on their stack: a player who
 * asks to join (0x00160068) and one who leaves (0x0015C2D8). These do the same for any width; a room
 * of ten or fewer keeps the game's. */
#include <string.h>

#include "mp_net.h"
#include "mp_probe.h"
#include "mp_wide.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

#define NET_COUNT (NET_STATE + 0x1Cu)        /* consoles there */
#define NET_ROOM_PLAYERS (NET_STATE + 0x20u) /* players there */
#define NET_SLOTS (NET_STATE + 0x24u)        /* the room's size */
#define NET_KEPT (NET_STATE + 0x3Cu)         /* places kept for a party's other players */
#define NET_IS_HOST (NET_STATE + 0x250u)
#define NET_FLAGS (NET_STATE + 0x7F8u)
#define NET_PLACES_BY_CLIENT (NET_STATE + 0x6C9u) /* u8: a console's place in the list */
#define SETTINGS_RULES 0x0021DFF0u                /* a pointer to the rules */
#define RULE_TEAMS 0x22u
#define NEXT_MODE 0x0021DBC0u
#define PLAYS_ALONE 0x0021DFB2u /* u8: this console goes on without the network, as client */
#define ALONE_CLIENT 0x0021DFB4u
#define KEPT_MS 10000
#define CYCLES_A_MS 0x24000u

/* CHANNEL_ROOM_JOIN_REQUEST: what it asks for, and for how many. */
#define ASKS_PLAYERS 0x00
#define ASKS_ACCOUNT 0x04
#define ASKS_PARTY 0x08 /* -1: none */
#define ASKS_KEEP 0x0C  /* places to keep for others of the party */
#define ASKS_RANKS 0x10 /* s32 by mode */
#define ASKS_TEAMS 0x28 /* s16 by player */
#define ASKS_SKINS 0x2C /* two bytes by player, the first */
#define ASKS_NAMES 0x30 /* 16 by player */
#define ASKS_CLAN 0x50
#define REQUEST_BYTES 0x58
/* CHANNEL_ROOM_JOIN_ANSWER: the answer, the client, ten names and ten clans. */
#define ANSWER_BYTES 0xF8
#define ANSWER_CLIENT 4
#define ANSWER_NAMES 5
#define ANSWER_CLANS 0xA5

/* The two events of 0x0015C2D8. */
#define CONSOLE_CAME 0
#define CONSOLE_LEFT 1

int func_00160068(int connection, int channel, int client, gaddr request);
int func_00160068__game(int connection, int channel, int client, gaddr request);
void func_0015C2D8(gaddr event);
void func_0015C2D8__game(gaddr event);
unsigned long long func_0012E370(void);
unsigned long long func_0012FEB0(unsigned long long cycles, unsigned long long by);
void func_0015B960(void);
int func_0015F2F8__game(int mode, int teams, int wanted, int slot);
int func_0015F368(int account);
int func_01E9E270(int flags, int connection, int to, int channel, int size, gaddr body);
int func_01EC96C0(int to, int id);

#define AT(T, table, row) GREF(T, mp_wide_at(WIDE_##table, row))
#define TEXT(table, row) ((char*)G(mp_wide_at(WIDE_##table, row)))

static gaddr settings(void) {
    return GREF(gaddr, NET_SETTINGS);
}

static int32_t game_ms(void) {
    return (int32_t)func_0012FEB0(func_0012E370(), CYCLES_A_MS);
}

/* How many slots and kept places a table can have: never past the rows there are. */
static int limit(int32_t count) {
    return count < 0 ? 0 : count < mp_wide_slots() ? count : mp_wide_slots();
}

static void put_text(char* to, const char* from, size_t size) {
    const size_t n = strnlen(from, size - 1);

    memcpy(to, from, n);
    memset(to + n, 0, size - n);
}

/* ---- The places kept for a party ---- */

/* Keeps those that `stays` says; the order holds. */
static void filter_places(int (*stays)(int32_t party, int32_t until, void* user), void* user) {
    const int count = limit(GREF(int32_t, NET_KEPT));
    int kept = 0;

    for (int i = 0; i < count; i++) {
        const gaddr from = mp_wide_at(WIDE_NET_KEPT_PLACES, i);
        const int32_t party = GREF(int32_t, from), until = GREF(int32_t, from + 4);

        if (stays(party, until, user)) {
            const gaddr to = mp_wide_at(WIDE_NET_KEPT_PLACES, kept++);

            GREF(int32_t, to) = party;
            GREF(int32_t, to + 4) = until;
        }
    }

    GREF(int32_t, NET_KEPT) = kept;
}

static int not_over(int32_t party, int32_t until, void* now) {
    (void)party;
    return until >= *(const int32_t*)now;
}

static int not_of(int32_t party, int32_t until, void* gone) {
    (void)until;
    return party != *(const int32_t*)gone;
}

/* A party's players take the places that were kept for them. */
struct taken {
    int32_t party;
    int left;
};

static int not_taken(int32_t party, int32_t until, void* user) {
    struct taken* t = user;

    (void)until;

    return party != t->party || t->left == 0 || (t->left--, 0);
}

static void keep_places(int32_t party, int count) {
    for (; count > 0 && GREF(int32_t, NET_KEPT) < mp_wide_slots(); count--) {
        const gaddr to = mp_wide_at(WIDE_NET_KEPT_PLACES, GREF(int32_t, NET_KEPT)++);

        GREF(int32_t, to) = party;
        GREF(int32_t, to + 4) = game_ms() + KEPT_MS;
    }
}

/* ---- Somebody asks to join ---- */

static int is_there(int client) {
    for (int i = 0; i < limit(GREF(int32_t, NET_COUNT)); i++) {
        if (AT(int32_t, NET_CONSOLES, i) == client) {
            return 1;
        }
    }

    return 0;
}

static enum rac4_mp_join_answer answer(int client, const uint8_t* asks) {
    const int slots = limit(GREF(int32_t, NET_SLOTS));
    int32_t players, keep, account, party, now = game_ms();
    int free = 0;

    memcpy(&players, asks + ASKS_PLAYERS, 4);
    memcpy(&account, asks + ASKS_ACCOUNT, 4);
    memcpy(&party, asks + ASKS_PARTY, 4);
    memcpy(&keep, asks + ASKS_KEEP, 4);

    if (func_0015F368(account)) {
        return JOIN_REFUSED_ACCOUNT;
    }

    if (AT(uint8_t, GS_STATES, 0) >= SLOT_STARTED) {
        return JOIN_MATCH_STARTED;
    }

    for (int i = 0; i < slots; i++) {
        const int owner = AT(uint8_t, GS_CLIENTS, i);

        if (owner == client) {
            return JOIN_ALREADY_THERE;
        }

        free += owner == 0xFF;
    }

    filter_places(not_over, &now);

    for (int i = 0; i < GREF(int32_t, NET_KEPT); i++) {
        free -= AT(int32_t, NET_KEPT_PLACES, i) != party;
    }

    if (free < players + keep) {
        return JOIN_ROOM_FULL;
    }

    return is_there(client) ? JOIN_ACCEPTED : JOIN_ALREADY_THERE;
}

/* Picks a team for a player without a preference, keeping the disc's choice for explicit requests. */
int func_0015F2F8(int mode, int teams, int wanted, int slot) {
    /* Without teams the slot itself is the team (seen in game code: net_pick_team). */
    if (!teams || wanted >= 0) {
        return func_0015F2F8__game(mode, teams, wanted, slot);
    }

    /* Two sides, as on the disc. Only wider rooms of Deathmatch and King of the Hill start on all
     * their colours: Capture the Flag's other two are for players who pick them. */
    const int many = mp_wide_slots() > MP_DISC_SLOTS && mode != MODE_CAPTURE_THE_FLAG;
    const int colours = many ? mp_team_limit(mode) : 2;
    int in[MP_DISC_SLOTS] = {0};
    int best = 0;

    /* A room that is being made has no settings yet, and nobody in it. */
    for (int i = 0; settings() && i < mp_wide_slots(); i++) {
        const int team = AT(uint8_t, GS_TEAMS, i);

        /* The incoming slot and empty seats do not count towards a side. */
        if (i != slot && team < colours && AT(uint8_t, GS_CLIENTS, i) != 0xFF) {
            in[team]++;
        }
    }

    /* Check the other colours in picker order. */
    for (int team = 1; team < colours; team++) {
        /* Keep the first colour on a tie. */
        if (in[team] < in[best]) {
            best = team;
        }
    }

    return best;
}

/* Gives a free slot to player `n` of the request. */
static void take_slot(int slot, int client, const uint8_t* asks, int n) {
    const gaddr s = settings();
    const int teams = GREF(uint8_t, GREF(gaddr, SETTINGS_RULES) + RULE_TEAMS) != 0;
    const int mode = GREF(int32_t, NEXT_MODE);
    int32_t rank = 0, account;
    int16_t team;

    memcpy(&account, asks + ASKS_ACCOUNT, 4);
    memcpy(&team, asks + ASKS_TEAMS + 2 * n, 2);

    if (mode >= 0 && mode < MP_MODES) {
        memcpy(&rank, asks + ASKS_RANKS + 4 * mode, 4);
    }

    put_text(TEXT(GS_NAMES, slot), (const char*)asks + ASKS_NAMES + 16 * n, 16);
    put_text(TEXT(GS_CLANS, slot), (const char*)asks + ASKS_CLAN, 8);
    AT(uint8_t, GS_STATES, slot) = SLOT_JOINED;
    AT(uint8_t, GS_TEAMS, slot) =
        (uint8_t)func_0015F2F8(GREF(uint8_t, s + SETTINGS_MODE), teams, team, slot);
    AT(uint8_t, GS_SKINS, slot) = asks[ASKS_SKINS + 2 * n];
    AT(int32_t, GS_ACCOUNTS, slot) = account;
    AT(float, GS_RANKS, slot) = (float)(n && rank > 0 ? 0 : rank);
    AT(uint8_t, GS_CLIENTS, slot) = (uint8_t)client;
}

/* 0x00160068. */
int func_00160068(int connection, int channel, int client, gaddr request) {
    static gaddr reply;
    uint8_t asks[REQUEST_BYTES];
    int32_t players, keep, party;
    int first = -1;

    if (mp_wide_slots() <= MP_DISC_SLOTS) {
        return func_00160068__game(connection, channel, client, request);
    }

    if (!GREF(uint8_t, NET_IS_HOST) || !settings()) {
        return REQUEST_BYTES;
    }

    if (!reply) {
        reply = openrac_guest_static(ANSWER_BYTES);
    }

    memcpy(asks, G(request), sizeof asks);
    memcpy(&players, asks + ASKS_PLAYERS, 4);
    memcpy(&party, asks + ASKS_PARTY, 4);
    memcpy(&keep, asks + ASKS_KEEP, 4);
    memset(G(reply), 0, ANSWER_BYTES);

    const enum rac4_mp_join_answer said = answer(client, asks);

    GREF(int32_t, reply) = said;
    GREF(uint8_t, reply + ANSWER_CLIENT) = (uint8_t)client;

    if (said == JOIN_ACCEPTED) {
        const int slots = limit(GREF(int32_t, NET_SLOTS));
        const int from = rac4_mp_probe_first_slot(slots);

        for (int i = from, n = 0; i < slots && n < players && n < MP_LOCAL_MAX; i++) {
            if (AT(uint8_t, GS_CLIENTS, i) == 0xFF) {
                take_slot(i, client, asks, n++);
                first = first < 0 ? i : first;
            }
        }

        /* The names of the ten; the settings bring the others (RELAY_WIDE_SETTINGS). */
        for (int i = 0; i < MP_DISC_SLOTS; i++) {
            if (AT(uint8_t, GS_CLIENTS, i) != 0xFF) {
                put_text((char*)G(reply + ANSWER_NAMES + 16u * (unsigned)i), TEXT(GS_NAMES, i), 16);
                put_text((char*)G(reply + ANSWER_CLANS + 8u * (unsigned)i), TEXT(GS_CLANS, i), 8);
            }
        }

        const int now = GREF(uint8_t, settings() + SETTINGS_PLAYERS) + players;

        GREF(uint8_t, settings() + SETTINGS_PLAYERS) = (uint8_t)now;
        GREF(int32_t, NET_ROOM_PLAYERS) = now;

        if (party != -1) {
            struct taken t = {party, players};

            filter_places(not_taken, &t);

            if (keep > 0 && first >= 0) {
                keep_places(party, keep);
                AT(int32_t, NET_PLACE_PARTIES, first) = party;
            }
        }

        func_01EC96C0(-1, GREF(int32_t, settings() + SETTINGS_HANDLE));
        func_0015B960();
    }

    func_01E9E270(
        GREF(uint8_t, NET_FLAGS) | MP_RELIABLE,
        GREF(int32_t, NET_CONNECTION),
        -1,
        CHANNEL_ROOM_JOIN_ANSWER,
        ANSWER_BYTES,
        reply
    );

    return REQUEST_BYTES;
}

/* ---- Somebody leaves ---- */

/* Once a match has started, what the results say of a leaver. */
static void save_leaver(int slot) {
    if (AT(uint8_t, NET_SAVED, slot)) {
        return;
    }

    put_text(TEXT(NET_SAVED_NAMES, slot), TEXT(GS_NAMES, slot), 16);
    AT(uint8_t, NET_SAVED_TEAMS, slot) = AT(uint8_t, GS_TEAMS, slot);
    AT(int32_t, NET_SAVED_ACCOUNTS, slot) = AT(int32_t, GS_ACCOUNTS, slot);
    AT(uint8_t, NET_SAVED, slot) = 1;
}

static void free_slot(int slot) {
    AT(uint8_t, GS_NAMES, slot) = 0;
    AT(uint8_t, GS_CLANS, slot) = 0;
    AT(uint8_t, GS_CLIENTS, slot) = 0xFF;
    AT(uint8_t, GS_TEAMS, slot) = 0xFF;
    AT(int32_t, GS_ACCOUNTS, slot) = -1;
    AT(uint8_t, GS_FLAGS, slot) = 0;
}

static void leave_slots(int client) {
    int first = -1;

    for (int i = 0; i < mp_wide_slots(); i++) {
        if (AT(uint8_t, GS_CLIENTS, i) != client) {
            continue;
        }

        first = first < 0 ? i : first;

        if (AT(uint8_t, GS_STATES, 0) >= SLOT_STARTED) {
            save_leaver(i);
        }

        const int left = GREF(uint8_t, settings() + SETTINGS_PLAYERS) - 1;

        GREF(uint8_t, settings() + SETTINGS_PLAYERS) = (uint8_t)left;
        GREF(int32_t, NET_ROOM_PLAYERS) = left;

        /* The first slot's state is the match's own. */
        if (i != 0) {
            AT(uint8_t, GS_STATES, i) = SLOT_JOINED;
        } else if (GREF(uint8_t, NET_IS_HOST) && AT(uint8_t, GS_STATES, 0) < SLOT_STARTED) {
            AT(uint8_t, GS_STATES, 0) = SLOT_STARTED;
        }

        free_slot(i);
    }

    if (first >= 0 && AT(int32_t, NET_PLACE_PARTIES, first) != -1) {
        filter_places(not_of, G(mp_wide_at(WIDE_NET_PLACE_PARTIES, first)));
        AT(int32_t, NET_PLACE_PARTIES, first) = -1;
    }
}

/* 0x0015C2D8, DME's word on a console that came or left. */
void func_0015C2D8(gaddr event) {
    const int count = GREF(int32_t, NET_COUNT);

    if (mp_wide_slots() <= MP_DISC_SLOTS || !event || GREF(int32_t, event) != CONSOLE_LEFT) {
        func_0015C2D8__game(event);
        return;
    }

    const int client = GREF(int32_t, event + 8);

    if (GREF(uint8_t, PLAYS_ALONE) && client == GREF(int32_t, ALONE_CLIENT)) {
        return;
    }

    if (settings()) {
        leave_slots(client);
        func_0015B960();
    }

    for (int i = 0; i < count && i < mp_wide_slots(); i++) {
        if (AT(int32_t, NET_CONSOLES, i) == client) {
            const int last = AT(int32_t, NET_CONSOLES, count - 1);

            AT(int32_t, NET_CONSOLES, i) = last;
            GREF(uint8_t, NET_PLACES_BY_CLIENT + (unsigned)last) = (uint8_t)i;
            GREF(int32_t, NET_COUNT) = count - 1;
            break;
        }
    }
}
