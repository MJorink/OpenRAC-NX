/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What Deadlocked tells a server of its matches: the digests of the rules and weapons, whether a
 * player is there, the host's report with ten and more players, and the launcher's line. The memory
 * is written here; no disc and no server. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coop_online.h"
#include "mp_front.h"
#include "mp_front_live.h"
#include "mp_match.h"
#include "mp_net.h"
#include "mp_wide.h"
#include "openrac/game_host.h"
#include "openrac/net_blake2b.h"
#include "openrac/net_wire.h"
#include "openrac/ps2float.h"
#include "openrac/social.h"
#include "rac4_game.h"

#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            printf("%s:%d: %s\n", __FILE__, __LINE__, #x);                                         \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

#define ITEMS 0x003DF150u
#define RULES 0x00401000u
#define SETTINGS 0x00400000u
#define HERO 0x00500000u
#define PAD 0x00510000u

uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = 0x02000000u;
gaddr openrac_relocate_low, openrac_relocate_high;

static gaddr statics = 0x01000000u;
static struct mp_client client;
static int in_level = 1, front_open, teams, full, played;
static enum mp_match_phase phase;

static struct {
    int packet, count;
    uint8_t body[1024];
    size_t size;
} out;

gaddr openrac_relocate_code(gaddr address) {
    return address;
}

gaddr openrac_relocate_data(gaddr address) {
    return address;
}

gaddr openrac_relocate_level_data(int from, gaddr address) {
    (void)from;
    return address;
}

int func_00505B20(void) {
    return 0;
}

gaddr openrac_guest_static(uint32_t size) {
    const gaddr at = statics;

    statics += (size + 15) & ~15u;

    return at;
}

uint32_t rac4_program_loads(void) {
    return 1;
}

int rac4_in_level(void) {
    return in_level;
}

struct mp_client* rac4_mp_client(void) {
    return client.phase == MP_CLOSED ? NULL : &client;
}

gaddr mp_hero(int slot) {
    return slot == 17 ? HERO : 0;
}

int mp_hero_live(int slot) {
    return slot == 17;
}

float func_00548580(int item) {
    return item == 5 ? 1.0f : 0.1f; /* seconds between two shots */
}

int mp_client_packet(struct mp_client* c, int packet, const uint8_t* body, size_t size) {
    CHECK(c == &client && size <= sizeof out.body);

    if (full) {
        return 0;
    }

    out.packet = packet;
    out.count++;
    out.size = size;
    memcpy(out.body, body, size);

    return 1;
}

int rac4_front_teams(int mode, const uint8_t rules[RULE_BYTES]) {
    (void)mode, (void)rules;
    return teams;
}

static const char* map_name = "";
static struct coop_room campaign;
struct openrac_online_session openrac_online;

struct coop_room* rac4_coop_room(void) {
    return &campaign;
}

const char* rac4_front_map_name(int map) {
    (void)map;

    return map_name;
}

const char* rac4_front_mode_name(int mode, int team_play) {
    return mode != MODE_DEATHMATCH ? "" : team_play ? "Team Deathmatch" : "Deathmatch";
}

void rac4_front_planet(openrac_front_planet* planet, int level) {
    snprintf(planet->name, sizeof planet->name, "Planet %d", level);
}

int rac4_front_map_of(int level) {
    return level == 44 ? 2 : -1;
}

int rac4_front_is_open(void) {
    return front_open;
}

enum mp_match_phase rac4_mp_match_phase(void) {
    return phase;
}

int rac4_mp_match_played(int seen) {
    (void)seen;
    return played;
}

/* Sets up a running match for the host with one player per console. */
static void set_up(int capacity) {
    client.phase = MP_READY;
    client.session = 100;
    client.room =
        (struct mp_room){.in = 1, .count = 18, .capacity = capacity, .started = 1, .host = 100};
    client.room.epoch = 5;
    mp_wide_open(capacity);
    GREF(gaddr, NET_SETTINGS) = SETTINGS;
    GREF(gaddr, NET_RULES) = RULES;
    GREF(int32_t, CURRENT_LEVEL) = 44;
    GREF(int16_t, SETTINGS + SETTINGS_LEVEL) = 44;
    GREF(uint8_t, SETTINGS + SETTINGS_MODE) = MODE_DEATHMATCH;
    GREF(uint8_t, SETTINGS + kStartingPlayers) = (uint8_t)client.room.count;

    for (int slot = 0; slot < mp_wide_slots(); slot++) {
        GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, slot)) = (uint8_t)(slot < 18 ? slot : 0xFF);
        GREF(uint8_t, mp_wide_at(WIDE_GS_TEAMS, slot)) = (uint8_t)(slot % 2);
    }
}

static void receive(const uint8_t* body, size_t size) {
    rac4_mp_integrity_receive((openrac_net_reader){body, size});
}

static void test_digests(void) {
    uint8_t check[43], again[43], first[41];

    for (int i = 0; i < 43; i++) {
        check[i] = (uint8_t)(i * 7);
    }

    check[0] = 0;
    check[1] = 1;
    check[2] = 4;
    set_up(24);

    /* Nothing asked, nothing said; broken questions are none. */
    rac4_mp_integrity_tick();
    receive(check, 0);

    for (size_t size = 1; size < sizeof check; size++) {
        receive(check, size);
    }

    memcpy(again, check, sizeof again);
    again[1] = 2;
    receive(again, sizeof again);
    again[1] = 1;
    again[2] = 5;
    receive(again, sizeof again);
    rac4_mp_integrity_tick();
    CHECK(out.count == 0);

    /* It waits for the map, and for room on the link. */
    receive(check, sizeof check);
    in_level = 0;
    rac4_mp_integrity_tick();
    in_level = 1;
    full = 1;
    rac4_mp_integrity_tick();
    full = 0;
    CHECK(out.count == 0);
    rac4_mp_integrity_tick();
    rac4_mp_integrity_tick();
    CHECK(out.count == 1 && out.packet == PACKET_INTEGRITY && out.size == 41 && out.body[0] == 2);
    CHECK(!memcmp(out.body + 1, check + 3, 8));
    memcpy(first, out.body, sizeof first);

    /* The disc's own address changes the second digest alone; a weapon's rounds the first alone. */
    GREF(uint32_t, ITEMS + 5 * 0xB0 + 0xA0) = 0x415228;
    receive(check, sizeof check);
    rac4_mp_integrity_tick();
    CHECK(!memcmp(first + 9, out.body + 9, 16) && memcmp(first + 25, out.body + 25, 16));
    memcpy(first, out.body, sizeof first);
    GREF(int16_t, ITEMS + 5 * 0xB0 + 0x42) = 99;
    receive(check, sizeof check);
    rac4_mp_integrity_tick();
    CHECK(memcmp(first + 9, out.body + 9, 16) && !memcmp(first + 25, out.body + 25, 16));
    memcpy(first, out.body, sizeof first);

    /* A weapon taken by a player is no rule. */
    GREF(int16_t, ITEMS + 5 * 0xB0 + 0x40) = 0x20;
    receive(check, sizeof check);
    rac4_mp_integrity_tick();
    CHECK(!memcmp(first + 9, out.body + 9, 32));
    GREF(uint8_t, RULES + 0x57) = 1;
    receive(check, sizeof check);
    rac4_mp_integrity_tick();
    CHECK(memcmp(first + 9, out.body + 9, 16));

    /* Done before it was answered. */
    out.count = 0;
    receive(check, sizeof check);
    memcpy(again, check, sizeof again);
    again[0] = 3;
    memcpy(again + 1, check + 3, 8);
    receive(again, 9);
    rac4_mp_integrity_tick();
    CHECK(out.count == 0);
}

static void test_activity(void) {
    const uint8_t quiet[5] = {4, 0, 0, 0, 7}, asked[6] = {4, 0, 0, 0, 7, 1};

    out.count = 0;
    GREF(gaddr, HERO + HERO_PAD) = PAD;
    GREF(float, HERO + HERO_HEALTH) = 50;
    receive(quiet, sizeof quiet);
    rac4_mp_integrity_tick();
    receive(asked, sizeof asked);
    rac4_mp_integrity_tick();
    CHECK(out.count == 0); /* not a player of this console */
    GREF(uint8_t, HERO + HERO_LOCAL) = 1;
    rac4_mp_integrity_tick();
    CHECK(out.count == 1 && out.size == 7);
    CHECK(!memcmp(out.body, (uint8_t[]){6, 0, 0, 0, 7, 17, 0}, 7));
    GREF(float, PAD + 0x104) = -0.5f;
    rac4_mp_integrity_tick();
    CHECK(out.count == 1); /* one in five seconds */
    receive(asked, sizeof asked);
    rac4_mp_integrity_tick();
    CHECK(out.count == 2 && out.body[6] == 1);
    receive((uint8_t[]){4, 0, 0, 0, 0, 1}, 6); /* the match is over */
    rac4_mp_integrity_tick();
    receive(asked, sizeof asked);
    rac4_mp_integrity_reset();
    rac4_mp_integrity_tick();
    CHECK(out.count == 2);
}

/* A row of the report: kills, deaths, suicides, captures, saves, the mode's own. */
static const uint8_t* row(int slot) {
    return out.body + 1 + 16 + 8 + 26 + 10 * slot;
}

/* Checks that only the starting player count decides whether this host may report scores. */
static void test_solo_report(openrac_net_reader request, const uint8_t* end) {
    const uint8_t starters = GREF(uint8_t, SETTINGS + kStartingPlayers);

    /* Even a matching request after a late arrival cannot make a solo start count. */
    GREF(uint8_t, SETTINGS + kStartingPlayers) = 1;
    GREF(uint8_t, SETTINGS + SETTINGS_PLAYERS) = starters;
    rac4_mp_report_start(request);
    rac4_mp_report_sent(MP_RELIABLE, -1, CHANNEL_MATCH_STATE, end, MATCH_STATE_BYTES);
    CHECK(out.count == 0);

    /* A normal match can still report after all the guests leave. */
    GREF(uint8_t, SETTINGS + kStartingPlayers) = starters;
    GREF(uint8_t, SETTINGS + SETTINGS_PLAYERS) = 1;
    rac4_mp_report_start(request);
    rac4_mp_report_sent(MP_RELIABLE, -1, CHANNEL_MATCH_STATE, end, MATCH_STATE_BYTES);
    CHECK(out.count == 1 && out.packet == PACKET_RESULTS);
    GREF(uint8_t, SETTINGS + SETTINGS_PLAYERS) = starters;
    out.count = 0;
}

/* Checks the host's final report against the wire layout in MP_PROTOCOL.md. */
static void test_report(void) {
    uint8_t start[29] = {0}, end[MATCH_STATE_BYTES] = {0};

    start[19] = 5;   /* the room's epoch */
    start[23] = 100; /* the host's session */
    start[24] = 24;
    out.count = 0;
    rac4_mp_report_start((openrac_net_reader){start, sizeof start - 1});
    end[0x0C] = 0x82;
    rac4_mp_report_sent(MP_RELIABLE, -1, CHANNEL_MATCH_STATE, end, sizeof end);
    CHECK(out.count == 0);
    test_solo_report((openrac_net_reader){start, sizeof start}, end);
    rac4_mp_report_start((openrac_net_reader){start, sizeof start});

    const int16_t kills = 300, more = 12;

    memcpy(end + 0x3A8 + 2 * 3, &kills, 2);
    GREF(int16_t, mp_wide_at(WIDE_SCORE_KILLS, 17)) = more;
    GREF(int16_t, mp_wide_at(WIDE_SCORE_KILLS, 18)) = 77; /* nobody is there */
    GREF(uint8_t, mp_wide_at(WIDE_SCORE_BYTE_5, 17)) = 9;
    teams = 1;
    rac4_mp_report_sent(MP_RELIABLE, -1, CHANNEL_MATCH_STATE, end, sizeof end);
    CHECK(out.count == 1 && out.packet == PACKET_RESULTS && out.size == 1 + 16 + 8 + 26 + 240);
    CHECK(row(3)[0] == 1 && row(3)[1] == 44 && row(17)[1] == 12 && row(17)[7] == 9);
    CHECK(row(18)[1] == 0);
    /* The scores of the teams, after the width, the reason and the winner: both of team 1. */
    CHECK(out.body[33] == 1 && out.body[34] == 44 + 12);
    rac4_mp_report_sent(MP_RELIABLE, -1, CHANNEL_MATCH_STATE, end, sizeof end);
    CHECK(out.count == 1); /* a match has one end */

    /* Nor does it count sent to one alone, or in a way that may be lost. */
    rac4_mp_report_start((openrac_net_reader){start, sizeof start});
    rac4_mp_report_sent(0, -1, CHANNEL_MATCH_STATE, end, sizeof end);
    rac4_mp_report_sent(MP_RELIABLE, 1, CHANNEL_MATCH_STATE, end, sizeof end);
    CHECK(out.count == 1);

    /* Everybody alone: the winner is a slot, and no team has a score. */
    end[0x00] = 2;
    end[0x2C] = 1;
    end[0x30] = 17;
    teams = 0;
    rac4_mp_report_sent(MP_RELIABLE, -1, CHANNEL_MATCH_STATE, end, sizeof end);
    CHECK(out.count == 2 && out.body[25] == 24 && out.body[26] == 2 && out.body[30] == 17);

    for (int i = 0; i < 20; i++) {
        CHECK(out.body[31 + i] == 0);
    }

    /* One who left: his row is empty, and his team keeps what he did, as when the game counts. */
    GREF(uint8_t, mp_wide_at(WIDE_NET_SAVED_NAMES, 18)) = 'L';
    GREF(uint8_t, mp_wide_at(WIDE_NET_SAVED_TEAMS, 18)) = 1;
    teams = 1;
    rac4_mp_report_start((openrac_net_reader){start, sizeof start});
    rac4_mp_report_sent(MP_RELIABLE, -1, CHANNEL_MATCH_STATE, end, sizeof end);
    CHECK(out.count == 3 && out.body[34] == 44 + 12 + 77 && row(18)[1] == 0);

    /* Captures: the team's own count, whoever is still there, and the winner is a team. */
    GREF(uint8_t, SETTINGS + SETTINGS_MODE) = MODE_CAPTURE_THE_FLAG;
    end[0x448 + 2] = 3;
    GREF(uint8_t, mp_wide_at(WIDE_SCORE_TEAM_FLAGS, 0)) = 4;
    rac4_mp_report_start((openrac_net_reader){start, sizeof start});
    rac4_mp_report_sent(MP_RELIABLE, -1, CHANNEL_MATCH_STATE, end, sizeof end);
    CHECK(out.count == 4 && out.body[30] == 1 && out.body[32] == 4 && out.body[34] == 0);
    CHECK(row(2)[6] == 3 && row(3)[1] == 44);
    GREF(uint8_t, SETTINGS + SETTINGS_MODE) = MODE_DEATHMATCH;
    GREF(uint8_t, mp_wide_at(WIDE_NET_SAVED_NAMES, 18)) = 0;

    /* The running match has the message's columns, ten words more after the first floats. */
    CHECK(mp_wide_at(WIDE_SCORE_KILLS, 0) == 0x00354A48u);
    CHECK(mp_wide_at(WIDE_SCORE_BYTE_5, 1) == 0x00354AF3u);
    CHECK(mp_wide_at(WIDE_SCORE_HILL, 0) == 0x00354AFCu);
    CHECK(mp_wide_at(WIDE_SCORE_REAL, 0) == 0x00354B4Cu);
    CHECK(mp_wide_at(WIDE_SCORE_LAST_2, 0) == 0x00354B9Cu);
}

static void test_presence(void) {
    char line[128];

    phase = MATCH_PLAYING;
    CHECK(rac4_mp_presence(line, sizeof line) == 1);
    CHECK(!strcmp(line, "multiplayer stage=match map=44 mode=team-deathmatch players=18 max=24"));
    phase = MATCH_STAGING;
    teams = 0;
    CHECK(rac4_mp_presence(line, sizeof line) == 1);
    CHECK(!strcmp(line, "multiplayer stage=staging map=44 mode=deathmatch players=18 max=24"));
    played = 1;
    rac4_mp_presence(line, sizeof line);
    CHECK(!strncmp(line, "multiplayer stage=results", 25));

    /* Never past the end, wherever that is. */
    for (int size = 1; size < 80; size++) {
        memset(line, 'x', sizeof line);
        rac4_mp_presence(line, size);
        CHECK(memchr(line, 0, (size_t)size) != NULL && line[size] == 'x');
    }

    client.room.in = 0;
    phase = MATCH_NONE;
    rac4_mp_presence(line, sizeof line);
    CHECK(!strcmp(line, "multiplayer stage=lobby"));
    client.phase = MP_CLOSED;
    rac4_mp_presence(line, sizeof line);
    CHECK(!line[0]);
    front_open = 1;
    rac4_mp_presence(line, sizeof line);
    CHECK(!strcmp(line, "multiplayer stage=menus"));
}

static void test_status(void) {
    char line[OPENRAC_FRIEND_STATUS + 1];

    client.phase = MP_READY;
    client.room.in = 1;
    teams = 0;
    openrac_online.match = 1;
    map_name = "Sarathos Swamp";
    rac4_mp_status(line, sizeof line);
    CHECK(!strcmp(line, "In match: Deathmatch, Sarathos Swamp"));

    /* What does not fit, or not in plain letters, stays away. */
    openrac_online.match = 0;
    map_name = "A place whose name is long";
    rac4_mp_status(line, sizeof line);
    CHECK(!strcmp(line, "In staging: Deathmatch"));
    map_name = "Pr\351sidium";
    rac4_mp_status(line, sizeof line);
    CHECK(!strcmp(line, "In staging: Deathmatch"));

    /* A campaign: the plan's planet, then the level that is played. */
    client.room.campaign = 1;
    campaign.in = campaign.known = 1;
    campaign.plan.level = 21;
    client.room.started = 0;
    rac4_mp_status(line, sizeof line);
    CHECK(!strcmp(line, "In staging: Campaign, Planet 1"));
    client.room.started = campaign.playing = 1;
    GREF(int32_t, CURRENT_LEVEL) = 25;
    rac4_mp_status(line, sizeof line);
    CHECK(!strcmp(line, "Playing: Campaign, Planet 5"));
    GREF(int32_t, CURRENT_LEVEL) = 44;
    client.room.campaign = client.room.started = 0;

    client.room.in = 0;
    rac4_mp_status(line, sizeof line);
    CHECK(!strcmp(line, "In lobby"));
    client.phase = MP_CLOSED;
}

static void nap(int ms) {
    const int64_t until = openrac_net_ms() + ms;

    while (openrac_net_ms() < until) {
    }
}

/* The player of slot 17 seems to do what the game does not allow. */
static void test_fairplay(void) {
    float* const place = &GREF(float, HERO + 0xA0);

    set_up(24);
    out.count = 0;
    client.room.member[1] = (struct mp_member){.session = 117, .client = 17};
    client.slot_client[17] = 17;
    GREF(uint8_t, HERO + HERO_LOCAL) = 0;
    GREF(int32_t, HERO + HERO_HELD) = 5;
    GREF(float, HERO + HERO_HEALTH) = GREF(float, HERO + HERO_MAX_HEALTH) = 50;
    place[0] = place[1] = place[2] = 100;

    /* Nobody asked for it. */
    rac4_mp_fairplay_start(0);
    GREF(float, HERO + HERO_HEALTH) = 1000;
    rac4_mp_fairplay_tick();
    CHECK(out.count == 0);

    /* An honest player, then one with too much health: told once. */
    receive((uint8_t[]){4, 0, 0, 0, 9, 0}, 6);
    GREF(float, HERO + HERO_HEALTH) = 50;
    rac4_mp_fairplay_tick();
    CHECK(out.count == 0);
    GREF(float, HERO + HERO_HEALTH) = 1000;
    nap(5);
    rac4_mp_fairplay_tick();
    CHECK(out.count == 1 && out.packet == PACKET_INTEGRITY && out.size == 14 + 2 * 20);
    CHECK(!memcmp(out.body, (uint8_t[]){5, 0, 0, 0, 9, 0, 0, 0, 117, 17, 44, 2, 16, 2}, 14));
    CHECK(out.body[14 + 20] == 0 && out.body[14 + 21] == 0 && out.body[14 + 20 + 13] == 16);
    CHECK(out.body[14 + 10] == 5 && out.body[14 + 2] == 0x19 && out.body[14 + 3] == 0);
    rac4_mp_fairplay_tick();
    CHECK(out.count == 1);

    /* Three shots in a row far too soon, and a place too far away; not while a life begins. */
    receive((uint8_t[]){4, 0, 0, 0, 10, 0}, 6);
    GREF(float, HERO + HERO_HEALTH) = 50;
    rac4_mp_fairplay_tick();
    place[0] = 900;
    rac4_mp_fairplay_shot(17, 8, 5, 1000);
    rac4_mp_fairplay_tick();
    CHECK(out.count == 1);
    nap(700);
    rac4_mp_fairplay_tick();
    nap(700);
    rac4_mp_fairplay_tick();
    nap(700);
    rac4_mp_fairplay_shot(17, 8, 5, 2000);
    rac4_mp_fairplay_shot(17, 8, 5, 3000);
    rac4_mp_fairplay_shot(17, 1, 5, 3010);
    rac4_mp_fairplay_tick();
    CHECK(out.count == 1);
    rac4_mp_fairplay_shot(17, 8, 5, 3100);
    rac4_mp_fairplay_shot(17, 8, 5, 3200);
    rac4_mp_fairplay_shot(17, 8, 5, 3150);
    rac4_mp_fairplay_shot(17, 8, 5, 3300);
    rac4_mp_fairplay_tick();
    CHECK(out.count == 2 && out.body[12] == 4);

    receive((uint8_t[]){4, 0, 0, 0, 11, 0}, 6);
    rac4_mp_fairplay_tick();
    nap(700);
    rac4_mp_fairplay_tick();
    nap(700);
    rac4_mp_fairplay_tick();
    nap(700);
    rac4_mp_fairplay_tick();
    place[0] = 100;
    rac4_mp_fairplay_tick();
    CHECK(out.count == 3 && out.body[12] == 2);

    /* Not this console's to tell: it is not the host, nor is he. */
    receive((uint8_t[]){4, 0, 0, 0, 12, 0}, 6);
    client.room.host = 3;
    GREF(float, HERO + HERO_HEALTH) = 1000;
    rac4_mp_fairplay_tick();
    CHECK(out.count == 3);
    rac4_mp_integrity_reset();
}

int main(void) {
    openrac_guest_base = calloc(1, openrac_guest_ram_size);
    CHECK(openrac_guest_base != NULL);
    test_digests();
    test_activity();
    test_report();
    test_presence();
    test_status();
    test_fairplay();
    free(openrac_guest_base);
    printf("rac4_mp_trust: ok\n");

    return 0;
}
