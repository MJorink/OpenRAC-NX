/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The bots of a host without a second game: the pipes to the copies are arrays here. One bot is
 * asked for, started and heard, its movement goes to the server until the server has it, and none
 * comes that nobody chose. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "mp_bot.h"
#include "mp_bot_link.h"
#include "mp_bot_teams.h"
#include "mp_net_internal.h"
#include "openrac/game_host.h"

#define HOST 7
#define BOT 9
#define WORLD 3
#define TICKET "0123456789abcdef0123456789abcdef"

/* A whole movement packet: its stamp, its target and what makes it one. */
#define SAMPLE_BYTES 48
#define SAMPLE_CHANNEL 15
#define GENERATION 1
#define SEQUENCE 20

/* More than the link's wait between two flushes. */
#define FLUSH_WAIT_US 40000

struct openrac_game_copy {
    int runs;
    uint8_t told[OPENRAC_GAME_COPY_MESSAGE]; /* What the bot said last. */
    size_t told_size;
    size_t heard_size; /* What it was sent last. */
};

static struct openrac_game_copy copies[MP_BOTS_MOST];
static int started, stopped, sent, taken;
static uint8_t sent_body[OPENRAC_NET_STATE_BODY];
static int32_t taken_from;
static char order[128];

/* Fixed resources keep the test independent of its machine. */
unsigned openrac_game_copy_threads(void) {
    return ROOM_MAX;
}

/* Unknown by default, small during the pressure test. */
static uint64_t available;

uint64_t openrac_game_copy_available(void) {
    return available;
}

/* This test never loads a map. */
void mp_bot_drive_host(int enabled, enum mp_bot_skill skill) {
    (void)enabled;
    (void)skill;
}

int openrac_game_copy_possible(void) {
    return 1;
}

openrac_game_copy* openrac_game_copy_start(const char* const* variables) {
    snprintf(order, sizeof order, "%s", variables[0]);
    assert(started < MP_BOTS_MOST);
    copies[started].runs = 1;

    return &copies[started++];
}

void openrac_game_copy_send(openrac_game_copy* copy, const void* message, size_t size) {
    (void)message;

    /* A place without a copy is allowed. */
    if (copy != NULL) {
        copy->heard_size = size;
    }
}

size_t openrac_game_copy_receive(openrac_game_copy* copy, void* out) {
    const size_t size = copy->told_size;

    memcpy(out, copy->told, size);
    copy->told_size = 0;

    return size;
}

void openrac_game_copy_tell(const void* message, size_t size) {
    memcpy(copies[0].told, message, size);
    copies[0].told_size = size;
}

size_t openrac_game_copy_hear(void* out) {
    (void)out;
    return 0;
}

int openrac_game_copy_runs(openrac_game_copy* copy) {
    return copy->runs;
}

void openrac_game_copy_stop(openrac_game_copy* copy) {
    stopped += copy != NULL;
}

int mp_bot(void) {
    return 0;
}

const char* mp_bot_ticket(void) {
    return "";
}

/* The line to the server. */
static int send_state(const uint8_t* body, size_t size) {
    memcpy(sent_body, body, size);
    sent++;

    return 1;
}

static void take(const uint8_t* sample, size_t length) {
    assert(length == SAMPLE_BYTES);
    taken_from = sample[11];
    taken++;
}

/* The bot moves: its game tells the host's one sample for everybody. */
static void move_bot(void) {
    uint8_t sample[SAMPLE_BYTES] = {0};

    sample[3] = GENERATION;
    sample[7] = SEQUENCE;
    sample[SAMPLE_CHANNEL] = CHANNEL_PLAYER_STATE_STREAM;
    srv.session = BOT;
    mp_bot_link_tell(sample, sizeof sample);
    srv.session = HOST;
}

/* One network update after the link's wait. */
static void update(void) {
    usleep(FLUSH_WAIT_US);
    mp_bot_link_frame(take);
}

static void starts_one(void) {
    /* Before the login nobody offers bots. */
    assert(mp_bots_offered() == 0);
    mp_bots_limit(4);
    assert(mp_bots_offered() == 4);

    /* A ticket nobody asked for starts nothing. */
    mp_bots_want(1, MP_BOT_HARD);
    mp_bots_ticket(TICKET);
    assert(started == 0);

    room.in = 1;
    room.host = srv.session = HOST;
    room.world = WORLD;
    mp_bots_frame();
    mp_bots_ticket(TICKET);
    assert(started == 1 && mp_bots_run());
    assert(strcmp(order, "OPENRAC_RAC3_BOT=" TICKET ",2,0") == 0);

    /* One was wanted, so no other is asked for. */
    mp_bots_ticket(TICKET);
    assert(started == 1);
}

static void moves_one(void) {
    /* The pipe identifies a bot before it moves. */
    assert(mp_bots_waiting());
    room.m[0] = (member){.id = BOT};
    room.count = 1;
    srv.session = BOT;
    mp_bot_link_join();
    srv.session = HOST;
    mp_bot_link_frame(take);
    assert(mp_bot_link_owns(BOT) && !mp_bots_waiting());

    openrac_online.state_send = send_state;
    move_bot();
    update();

    /* The host sees it at once, and the server gets it marked as a bot's. */
    assert(taken == 1 && taken_from == BOT && mp_bot_link_owns(BOT));
    assert(sent == 1 && sent_body[4] == 255);

    /* It goes along again until the server has it. */
    update();
    assert(sent == 2 && taken == 1);
    mp_bot_link_confirm(BOT, GENERATION, SEQUENCE);
    update();
    assert(sent == 2);
}

/* A backlog can fill the entire message before the next flush. */
static void full_share(void) {
    uint8_t sample[SAMPLE_BYTES + 10] = {0}; /* Four ticks of 19 bits each. */
    const size_t record = 6 + sizeof sample; /* Length and target precede the sample. */

    sample[SAMPLE_CHANNEL] = CHANNEL_PLAYER_STATE_STREAM;
    sample[39] = 0xF0; /* All four ticks present. */

    /* The last sample has no room even for its header. */
    for (size_t i = 0; i <= OPENRAC_GAME_COPY_MESSAGE / record; i++) {
        mp_bot_link_share(HOST, 0, sample, sizeof sample);
    }

    update();
    assert(copies[0].heard_size == OPENRAC_GAME_COPY_MESSAGE);
    mp_bot_link_share(HOST, 0, sample, sizeof sample);
    update();
    assert(copies[0].heard_size == record);
}

/* A bot that gave its place to a player does not come back by itself. */
static void stays_away(void) {
    copies[0].runs = 0;
    mp_bots_frame();
    /* The server's word clears the wait between two requests. */
    mp_bots_limit(4);
    mp_bots_frame();
    mp_bots_ticket(TICKET);
    assert(started == 1 && !mp_bots_run());
}

/* A room that this player only takes over gets none of the bots chosen for another. */
static void none_in_a_room_taken_over(void) {
    mp_bots_want(2, MP_BOT_NORMAL);
    room.in = 1;
    room.world = WORLD + 1;
    room.host = HOST + 1;
    mp_bots_frame();
    room.host = HOST;
    mp_bots_limit(4);
    mp_bots_frame();
    mp_bots_ticket(TICKET);
    assert(started == 1);
    room.in = 0;
    mp_bots_frame();
}

static void ends_with_room(void) {
    room.in = 0;
    mp_bots_frame();
    assert(stopped > 0 && !mp_bots_run());
    assert(!mp_bot_link_owns(BOT));

    /* The next room may have them again, another server may not. */
    assert(mp_bots_offered() == 4);
    mp_bots_forget();
    assert(mp_bots_offered() == 0);
}

/* Checks a full room without waiting for a real server's ticket budget. */
static void test_full_room(void) {
    started = 0;
    room = (struct net_room_state){.host = HOST, .in = 1, .world = WORLD, .capacity = ROOM_MAX};
    room.m[room.count++].id = HOST;
    mp_bots_want(ROOM_MAX, MP_BOT_NORMAL);

    /* The host's seat is the last bot. Only the others need tickets. */
    for (int i = 0; i < ROOM_MAX - 1; i++) {
        mp_bots_limit(ROOM_MAX);
        assert(mp_bots_offered() == ROOM_MAX - 1);
        assert(mp_bots_waiting());
        mp_bots_frame();
        mp_bots_ticket(TICKET);
        assert(started == i + 1);
        const int session = BOT + i;

        room.m[room.count++].id = session;
        state_word(copies[i].told, session);
        copies[i].told_size = sizeof(int32_t);
        mp_bot_link_frame(take);
        assert(mp_bot_link_owns(session));
    }

    assert(!mp_bots_waiting());
    mp_bots_frame();
    mp_bots_ticket(TICKET);
    assert(started == ROOM_MAX - 1);
    room.in = 0;
    mp_bots_frame();
    assert(!mp_bots_run());
}

/* Gives the host of the current room `count` bots with a seat each, sessions from `first` up. */
void test_seat_bots(int32_t first, int count) {
    started = 0;
    mp_bots_want(count, MP_BOT_NORMAL);

    /* Each renewed offer clears the wait between ticket requests. */
    for (int i = 0; i < count; i++) {
        mp_bots_limit(count);
        mp_bots_frame();
        mp_bots_ticket(TICKET);
        room.m[room.count] = (member){.id = first + i, .index = room.count};
        room.count++;
        state_word(copies[i].told, first + i);
        copies[i].told_size = sizeof(int32_t);
        mp_bot_link_frame(take);
        assert(mp_bot_link_owns(first + i));
    }
}

/* A failed start gets one new ticket. Two loads can overlap, a third has to wait. */
static void test_slow_starts(void) {
    started = 0;
    room = (struct net_room_state){.host = HOST, .in = 1, .world = WORLD};
    mp_bots_want(3, MP_BOT_NORMAL);

    /* Each renewed offer clears the wait between ticket requests. */
    for (int i = 0; i < 3; i++) {
        mp_bots_limit(3);
        mp_bots_frame();
        mp_bots_ticket(TICKET);
    }

    assert(started == 2);
    copies[0].runs = 0;
    mp_bots_limit(3);
    mp_bots_frame();
    mp_bots_ticket(TICKET);
    assert(started == 3 && mp_bots_copy(0) == &copies[2]);
    assert(mp_bots_waiting());
    room.in = 0;
    mp_bots_frame();
}

/* Checks that memory pressure cuts off new launches while a copy finishes joining. */
static void test_pressure(void) {
    started = 0;
    room = (struct net_room_state){.host = HOST, .in = 1, .world = WORLD};
    mp_bots_want(3, MP_BOT_NORMAL);
    mp_bots_limit(3);
    mp_bots_frame();
    mp_bots_ticket(TICKET);
    assert(started == 1);

    available = 1;
    mp_bots_limit(3);
    mp_bots_frame();
    mp_bots_ticket(TICKET);
    assert(started == 1 && mp_bots_waiting());
    room.m[room.count++].id = BOT;
    state_word(copies[0].told, BOT);
    copies[0].told_size = sizeof(int32_t);
    mp_bot_link_frame(take);
    assert(!mp_bots_waiting());
    room.in = 0;
    mp_bots_frame();
    available = 0;
}

/* For each human count, no movable player can be more than one above the smallest side. */
static void test_team_sizes(void) {
    struct mp_bot_seat seats[ROOM_MAX];

    /* Each width includes all-bot and all-human games, and both limits of team play. */
    for (int teams = 2; teams <= kRac3MaxTeams; teams++) {
        for (int width = 1; width <= ROOM_MAX; width++) {
            for (int people = 0; people <= width; people++) {
                int totals[kRac3MaxTeams] = {0};

                /* All humans choose the same colour, even when that makes equality impossible. */
                for (int i = 0; i < width; i++) {
                    seats[i] = (struct mp_bot_seat){teams - 1, i >= people};
                }

                mp_bot_balance(seats, width, teams);

                /* The opposite colours must absorb every excess bot. */
                for (int i = 0; i < width; i++) {
                    assert(seats[i].team >= 0 && seats[i].team < teams);
                    assert(i >= people || seats[i].team == teams - 1);
                    totals[seats[i].team]++;
                }

                /* A movable seat on a larger side would contradict the smallest-team rule. */
                for (int i = people; i < width; i++) {
                    for (int team = 0; team < teams; team++) {
                        assert(totals[seats[i].team] <= totals[team] + 1);
                    }
                }
            }
        }
    }
}

/* Reuses a hole, changes one human vote, and checks that free for all leaves every slot alone. */
static void test_roster_edits(void) {
    struct mp_bot_seat seats[] = {{0, 0}, {0, 1}, {-1, 0}, {0, 1}, {0, 0}};
    const int width = sizeof seats / sizeof *seats;

    mp_bot_balance(seats, width, 2);
    assert(seats[1].team == 1 && seats[3].team == 1);
    seats[2].team = 1;
    seats[0].team = 1;
    mp_bot_balance(seats, width, 2);
    assert(seats[0].team == 1 && seats[2].team == 1 && seats[4].team == 0);
    assert(seats[1].team == 0);
    seats[4].team = -1;
    mp_bot_balance(seats, width, 2);
    assert(seats[1].team == 0 && seats[3].team == 0);
    seats[1].team = 1;
    mp_bot_balance(seats, width, 0);
    assert(seats[1].team == 1 && seats[3].team == 0);
}

int test_bots(void) {
    starts_one();
    moves_one();
    full_share();
    stays_away();
    none_in_a_room_taken_over();
    ends_with_room();
    test_full_room();
    test_slow_starts();
    test_pressure();
    test_team_sizes();
    test_roster_edits();
    puts("rac3 bots: PASS");

    return 0;
}
