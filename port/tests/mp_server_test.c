/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What a game server says beside the game (openrac/mp_server.h, openrac/mp_hub.h's ladder), byte by
 * byte: the staff's roles, acts and reports with proof, notices, a locked lobby, invitations, times,
 * and the statistics. Broken packets change nothing. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openrac/game_host.h"
#include "openrac/mp_hub.h"
#include "openrac/mp_server.h"
#include "openrac/mp_ui.h"
#include "openrac/net_wire.h"
#include "openrac/player_login.h"
#include "openrac/social.h"

static void check(int ok, int line) {
    if (!ok) {
        fprintf(stderr, "mp server check failed at line %d\n", line);
        exit(1);
    }
}

#define CHECK(value) check((value), __LINE__)
#define KEY "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"

/* ---- What the files ask for ---- */

struct openrac_online_session openrac_online;
int openrac_game_language = 1;
static const char* news = NULL;

int openrac_game_option(const char* key, int fallback) {
    (void)key;
    return fallback;
}

void openrac_game_set_option(const char* key, int value) {
    (void)key, (void)value;
}

int openrac_front_describe(const char* json, size_t size) {
    return json != NULL && size > 0;
}

openrac_mp_ui* openrac_mp_ui_create(void) {
    static int one;
    return (openrac_mp_ui*)&one;
}

void openrac_mp_ui_destroy(openrac_mp_ui* ui) {
    (void)ui;
}

int openrac_mp_ui_describe(openrac_mp_ui* ui, const char* json, size_t size) {
    (void)ui;
    news = size == 4 && memcmp(json, "{..}", 4) == 0 ? "Welcome" : NULL;
    return news != NULL;
}

const char* openrac_mp_ui_text(openrac_mp_ui* ui, int n) {
    (void)ui;
    return n == 0 ? news : NULL;
}

int openrac_mp_ui_max_players(openrac_mp_ui* ui, int most) {
    (void)ui, (void)most;
    return 12;
}

int openrac_player_social(const char* command, char* answer, size_t capacity) {
    (void)command, (void)answer, (void)capacity;
    return 0;
}

void openrac_social_reset_peers(void) {}

void openrac_social_bind(int32_t session, const char* key) {
    (void)session, (void)key;
}

const char* openrac_social_key(int32_t session) {
    (void)session;
    return "";
}

int openrac_social_blocked(const char* key) {
    (void)key;
    return 0;
}

/* ---- The wire ---- */

static uint8_t packet[4096], sent[8192];
static size_t size, sent_size;
static int sent_packet;

static int send(int kind, const uint8_t* body, size_t n) {
    sent_packet = kind;
    memcpy(sent, body, n);
    sent_size = n;
    return 1;
}

static openrac_server_link link =
    {.send = send,
     .family = "test-1",
     .session = 5,
     .secure = 1,
     .admin = 1,
     .features = FEATURE_UI,
     .offer = OFFER_NOTICES | OFFER_ROOMS | OFFER_INVITES,
     .locals = 1,
     .code = ""};

static void u8(int v) {
    openrac_net_put_u8(packet, &size, v);
}

static void u16(int v) {
    u8(v >> 8), u8(v & 0xFF);
}

static void i32(int32_t v) {
    openrac_net_put_i32(packet, &size, v);
}

static void text(const char* v) {
    openrac_net_put_text(packet, &size, v);
}

static void arrive(int kind) {
    CHECK(openrac_server_packet(kind, (openrac_net_reader){packet, size}));
    size = 0;
}

static void login(int offer) {
    link.ready = 0;
    openrac_server_use(&link);
    openrac_server_opened();
    link.offer = offer;
    link.ready = 1;
    openrac_server_ready();
}

/* ---- The tests ---- */

static void test_notices(void) {
    login(OFFER_NOTICES);
    /* The texts are asked for with the family and the newest schema. */
    CHECK(sent_packet == PACKET_UI && sent[0] == UI_GET && sent[sent_size - 1] == UI_SCHEMA);
    u8(UI_DESCRIPTION), i32(1);
    memcpy(packet + size, "{..}", 4), size += 4;
    arrive(PACKET_UI);
    CHECK(strcmp(openrac_server_news(0), "Welcome") == 0 && openrac_server_news(1)[0] == 0);
    CHECK(openrac_server_room_size(24) == 12);
    /* A broken description leaves the last one. */
    u8(UI_DESCRIPTION), i32(2), u8('{'), u8('x');
    arrive(PACKET_UI);
    CHECK(openrac_server_room_size(24) == 12);

    u8(UI_NOTICE), text("Restart soon"), u8(3), text("server:vote_1");
    arrive(PACKET_UI);
    u8(UI_NOTICE), text("Odd"), u8(9), text("server:x");
    arrive(PACKET_UI);
    u8(UI_NOTICE), text("Worse"), u8(1), text("evil:x");
    arrive(PACKET_UI);

    const openrac_server_notice* first = openrac_server_first_notice();

    CHECK(first->kind == 3 && strcmp(first->action, "vote_1") == 0);
    openrac_server_drop_notice(first->id);
    first = openrac_server_first_notice();
    CHECK(strcmp(first->text, "Odd") == 0 && first->kind == 0 && first->action[0] == 0);
    openrac_server_drop_notice(first->id);
    first = openrac_server_first_notice();
    CHECK(strcmp(first->text, "Worse") == 0 && first->action[0] == 0);
    openrac_server_drop_notice(first->id);
    CHECK(openrac_server_first_notice() == NULL);
    CHECK(openrac_server_action("vote_1", 2, "yes") && sent[0] == UI_ACTION);
}

static void test_lock(void) {
    login(OFFER_LOCKED);
    CHECK(openrac_server_locked() == OPENRAC_LOCK_ASKS);
    CHECK(!openrac_server_unlock("") && openrac_server_unlock("wrong"));
    CHECK(sent_packet == PACKET_PARTY && sent[0] == PARTY_CHANNEL2);
    CHECK(openrac_server_locked() == OPENRAC_LOCK_WAITS && !openrac_server_unlock("again"));
    u8(PARTY_CHANNEL2), u8(ERROR_ROOM_PASSWORD + 1);
    arrive(PACKET_PARTY);
    CHECK(openrac_server_locked() == OPENRAC_LOCK_WRONG && openrac_server_unlock("right"));
    u8(PARTY_CHANNEL2), u8(0);
    arrive(PACKET_PARTY);
    CHECK(openrac_server_locked() == OPENRAC_LOCK_OPEN);
    /* A password never goes over a plain link. */
    login(OFFER_LOCKED);
    link.secure = 0;
    CHECK(!openrac_server_unlock("secret"));
    link.secure = 1;
}

static void put_peer(int32_t session, const char* name, const char* key, const char* game) {
    i32(session), text(name), i32(0), i32(session), text(key), text(game);
}

static void test_invitations(void) {
    int count;

    login(OFFER_INVITES);
    CHECK(openrac_server_ask_peers() && sent[0] == 4);
    u8(3), u8(0), u8(2), put_peer(6, "Bob", KEY, "ABC123"), put_peer(7, "Cat", "", "");
    arrive(PACKET_INVITE);
    CHECK(openrac_server_peers(&count)[0].account == 6 && count == 2);
    u8(3), u8(0), u8(1), put_peer(6, "Bob", "not a key", "");
    arrive(PACKET_INVITE);
    openrac_server_peers(&count);
    CHECK(count == 2);

    u8(0), i32(0), i32(44), u8(60), i32(6), text("Bob"), i32(0), i32(6), u8(2), u8(24), u16(3);
    u8(1), u8(2), u8(3);
    arrive(PACKET_INVITE);
    CHECK(openrac_server_invitations(&count)->id == 44 && count == 1);
    CHECK(!openrac_server_answer(45, 1) && openrac_server_answer(44, 1));
    CHECK(sent[0] == 1 && sent_size == 10 && openrac_server_granting());
    openrac_server_invitations(&count);
    CHECK(count == 0);

    /* Only somebody in a room invites. */
    CHECK(!openrac_server_invite(6));
    link.in_room = 1;
    link.host = 5;
    CHECK(openrac_server_invite(6) && openrac_server_invited() == 0);
    u8(2), u8(0);
    arrive(PACKET_INVITE);
    CHECK(openrac_server_invited() == 1 && openrac_server_invited() == 0);
    link.in_room = 0;
}

static void test_times(void) {
    login(OFFER_ROOMS);
    link.in_room = 1;
    link.host = 6;
    u8(2), i32(5), u16(30), i32(6), u16(65535);
    arrive(PACKET_TIME);
    CHECK(openrac_server_ping(5) == 30 && openrac_server_ping(6) == -1);
    u8(2), i32(5), u16(31);
    arrive(PACKET_TIME);
    CHECK(openrac_server_ping(5) == 30);

    /* The way to the host and back. */
    openrac_server_tick();
    CHECK(sent_packet == PACKET_ROOMS && sent[0] == 2 && openrac_server_host_ping() == -1);
    u8(5), i32(6);
    memcpy(packet + size, sent + 1, 8), size += 8;
    arrive(PACKET_ROOMS);
    CHECK(openrac_server_host_ping() >= 0);
    link.in_room = 0;
    openrac_server_tick();
    CHECK(openrac_server_ping(5) == -1 && openrac_server_host_ping() == -1);
    /* The chat rooms are somebody else's. */
    CHECK(!openrac_server_packet(PACKET_ROOMS, (openrac_net_reader){(const uint8_t*)"\1\0\1", 3}));
}

static void roles(int own, int powers) {
    u8(PARTY_ROLES), u8(2);
    i32(5), u16(0), text(KEY), u8(own);
    i32(6), u16(powers), text(""), u8(OPENRAC_STAFF_PLAYER);
    text("the_hub"), u8(1);
    arrive(PACKET_PARTY);
}

static void test_staff(void) {
    login(OFFER_CHAT);
    roles(OPENRAC_STAFF_ADMIN, 1 << OPENRAC_STAFF_KICK | 1 << OPENRAC_STAFF_REPORT | 1 << OPENRAC_STAFF_BAN_KEY);
    CHECK(openrac_staff_role(5) == OPENRAC_STAFF_ADMIN && openrac_staff_manages(OPENRAC_STAFF_ADMIN));
    CHECK(strcmp(openrac_staff_key(5), KEY) == 0 && strcmp(openrac_staff_issuer(), "the_hub") == 0);
    CHECK(!openrac_staff_act(6, OPENRAC_STAFF_MUTE_CHAT, 10, 0, "Spam"));
    CHECK(openrac_staff_act(6, OPENRAC_STAFF_BAN_KEY, 1440, 0, "Spam"));
    CHECK(sent_packet == PACKET_ADMIN && sent[1] == OPENRAC_STAFF_BAN_KEY);
    CHECK(!openrac_staff_act(6, OPENRAC_STAFF_BAN_KEY, 11, 0, "Spam"));
    CHECK(openrac_staff_report(6, 0, "He spams", 1) && sent_packet == PACKET_REPORT);

    const size_t bare = sent_size;

    /* A line with its proof goes with the next report. */
    u8(PARTY_EVIDENCE), i32(6), i32(12);

    for (int n = 0; n < 40; n++) {
        u8(n + 1);
    }

    arrive(PACKET_PARTY);
    openrac_staff_capture(PACKET_CHAT2, (openrac_net_reader){(const uint8_t*)"a line of chat", 14});
    openrac_staff_delivered(6, 12);
    CHECK(openrac_staff_report(6, 0, "He spams", 1) && sent_size == bare + 8 + 2 + 15);

    /* Lost powers end everything. */
    roles(OPENRAC_STAFF_PLAYER, 0);
    CHECK(!openrac_staff_act(6, OPENRAC_STAFF_KICK, 0, 0, "Spam"));
    CHECK(!openrac_staff_ask(OPENRAC_STAFF_BANS, 0));
}

static void values(int points) {
    u8(9), i32(points), i32(10), i32(4), i32(30), i32(20), i32(2), i32(28), i32(1), i32(3725);
}

static void ladder_arrives(void) {
    openrac_ladder_packet((openrac_net_reader){packet, size});
    size = 0;
}

static void test_ladder(void) {
    const openrac_ladder_source source = {.send = send, .account = 6, .family = "test-1"};
    const openrac_front_command opened = {.kind = OPENRAC_FRONT_DO_OPENED, .id = OPENRAC_FRONT_STATS};
    openrac_front_state state = {.stage = OPENRAC_FRONT_STAGE_MENU};

    openrac_ladder_use(&source);
    openrac_ladder_command(&opened);
    sent_packet = 0;
    openrac_ladder_fill(&state);
    CHECK(sent_packet == PACKET_STATS && sent[0] == STATS_LADDER_READ && state.board_count == 4);
    CHECK(state.me.games == -1 && state.fact_count == 0);
    /* Another account's row is not this player's. */
    u8(STATS_LADDER_READ), i32(0), i32(7), i32(0), values(900);
    ladder_arrives();
    u8(STATS_LADDER_READ), i32(0), i32(6), i32(0), values(800);
    ladder_arrives();
    openrac_ladder_fill(&state);
    CHECK(state.me.games == 10 && state.me.wins == 4 && state.fact_count > 8);
    CHECK(strcmp(state.facts[state.fact_count - 1].value, "1 h 02 min 05 s") == 0);

    /* The position, then the page, one question at a time. */
    for (int64_t until = openrac_net_ms() + 3000; sent[0] != STATS_LADDER_POSITION;) {
        CHECK(openrac_net_ms() < until);
        openrac_ladder_fill(&state);
    }

    u8(STATS_LADDER_POSITION), i32(0), i32(6), i32(2), i32(9);
    ladder_arrives();

    for (int64_t until = openrac_net_ms() + 3000; sent[0] != STATS_LADDER_PAGE;) {
        CHECK(openrac_net_ms() < until);
        openrac_ladder_fill(&state);
    }

    u8(STATS_LADDER_PAGE), i32(2), u8(2);
    i32(1), i32(0), i32(9), text("Bob #0A1B"), values(900);
    i32(2), i32(0), i32(6), text("Ann #1234"), values(800);
    ladder_arrives();
    openrac_ladder_fill(&state);
    CHECK(state.me.rank == 2 && state.rank_count == 2 && state.ladder_size == 2);
    CHECK(strcmp(state.ranks[0].score, "900") == 0 && (state.ranks[1].flags & OPENRAC_FRONT_SELF));
    CHECK(strcmp(state.ranks[0].record, "4W/10G") == 0);

    /* A page that breaks off leaves what was there. */
    const openrac_front_command again = {.kind = OPENRAC_FRONT_DO_REFRESH, .id = OPENRAC_FRONT_STATS};

    openrac_ladder_command(&again);
    openrac_ladder_refused();
    openrac_ladder_fill(&state);
    CHECK(state.rank_count == 2);

    /* Without a ladder nothing is left of the last one. */
    const openrac_ladder_source none = {0};

    openrac_ladder_use(&none);
    memset(&state, 0, sizeof state);
    openrac_ladder_fill(&state);
    CHECK(state.rank_count == 0 && state.me.games == -1);
}

int main(void) {
    test_notices();
    test_lock();
    test_invitations();
    test_times();
    test_staff();
    test_ladder();
    puts("mp server passed");

    return 0;
}
