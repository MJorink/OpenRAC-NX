/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Size Matters' room for two computers (game/rac5-ntsc/host/coop_room.c): what the menu's page
 * shows on the way to a match, in it and after it. The match, the front end and the way to a server
 * are stand-ins here. */
#include <stdio.h>
#include <string.h>

#include "game/rac5-ntsc/host/coop.h"
#include "game/rac5-ntsc/host/coop_room.h"
#include "game/rac5-ntsc/host/coop_start.h"
#include "openrac/coop_link.h"
#include "openrac/game_host.h"
#include "openrac/match_room.h"

static int failures;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                        \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

/* What the stand-ins answer, and what they were asked. */
static struct {
    int front_end, title;
    const char* mod;
    int party;      /* coop_link_party_state's answer */
    unsigned here;  /* the link's */
    int opened;     /* how often a server was asked for */
    char asked[64]; /* the server and the code of the last time */
    int meetings;   /* rac5_coop_meet's calls, and the last one's player */
    int own;
    enum rac5_coop_phase phase;
} world;

const struct openrac_match_room* openrac_game_match_room;

struct openrac_online_mod openrac_game_online_mod(unsigned index) {
    return (struct openrac_online_mod){.id = index == 0 ? world.mod : NULL};
}

const char* rac5_coop_build(void) {
    return "build";
}

int rac5_coop_in_front_end(void) {
    return world.front_end;
}

int rac5_coop_at_title(void) {
    return world.title;
}

enum rac5_coop_phase rac5_coop_phase(void) {
    return world.phase;
}

int rac5_coop_on(void) {
    return world.phase > RAC5_COOP_MEETING;
}

int rac5_coop_own(void) {
    return world.own;
}

int rac5_coop_delay_ms(void) {
    return 100;
}

const char* rac5_coop_ended(void) {
    return "";
}

enum openrac_match_room_reason rac5_coop_ended_by(void) {
    return OPENRAC_MATCH_ROOM_NO_REASON;
}

void rac5_coop_meet(const struct coop_link* link, int own) {
    CHECK(link != NULL);
    world.meetings++;
    world.own = own;
    world.phase = RAC5_COOP_MEETING;
}

void rac5_coop_leave(enum openrac_match_room_reason reason, const char* why) {
    (void)reason;
    (void)why;
    world.phase = RAC5_COOP_OFF;
}

int coop_link_party_begin(const struct coop_party* party) {
    world.opened++;
    world.party = COOP_PARTY_OPENING;
    snprintf(
        world.asked,
        sizeof world.asked,
        "%s %s",
        party->server,
        party->code != NULL ? party->code : "new"
    );

    return 1;
}

int coop_link_party_state(void) {
    return world.party;
}

void coop_link_party_close(void) {
    world.party = COOP_PARTY_OFF;
}

const char* coop_link_party_code(void) {
    return world.party == COOP_PARTY_OPEN ? "ABC234" : "";
}

const char* coop_link_party_trouble(void) {
    return "no room has that code";
}

enum openrac_match_room_reason coop_link_party_reason(void) {
    return OPENRAC_MATCH_ROOM_NOT_FOUND;
}

static unsigned link_here(void) {
    return world.here;
}

const struct coop_link* coop_link_party_link(void) {
    static const struct coop_link LINK = {.here = link_here};

    return world.party == COOP_PARTY_OPEN ? &LINK : NULL;
}

static struct openrac_match_room_view view(void) {
    struct openrac_match_room_view out;

    openrac_game_match_room->look(&out);

    return out;
}

/* At the title, with nothing asked for. */
static void at_the_title(void) {
    memset(&world, 0, sizeof world);
    world.front_end = world.title = world.here = 1;
    CHECK(view().state == OPENRAC_MATCH_ROOM_NONE);
}

/* No server hears of the player before he asks, and none does where no match can begin. */
static void test_nothing_unasked(void) {
    at_the_title();
    rac5_coop_room_tick();
    CHECK(world.opened == 0 && view().cannot == NULL);

    world.title = 0;
    openrac_game_match_room->open("here", NULL);
    CHECK(world.opened == 0 && view().cannot != NULL);
    CHECK(view().obstacle == OPENRAC_MATCH_ROOM_ELSEWHERE);

    world.title = 1;
    world.mod = "some-mod";
    openrac_game_match_room->open("here", NULL);
    CHECK(world.opened == 0 && view().cannot != NULL);
    CHECK(view().obstacle == OPENRAC_MATCH_ROOM_MODS);
}

/* From the button to the match, to the title again, and into a second room as the other player. */
static void test_two_matches(void) {
    at_the_title();
    openrac_game_match_room->open("here", NULL);
    CHECK(view().state == OPENRAC_MATCH_ROOM_OPENING && strcmp(world.asked, "here new") == 0);

    /* A second press opens no second room. */
    openrac_game_match_room->open("here", NULL);
    CHECK(world.opened == 1);

    world.party = COOP_PARTY_OPEN;
    rac5_coop_room_tick();
    rac5_coop_room_tick();
    CHECK(world.meetings == 1 && world.own == 0);
    CHECK(view().state == OPENRAC_MATCH_ROOM_WAITING && strcmp(view().code, "ABC234") == 0);
    CHECK(!view().other);
    world.here = 3;
    CHECK(view().other);

    /* The match leaves the front end, which is no reason to close the room. */
    world.phase = RAC5_COOP_PLAYING;
    world.front_end = world.title = 0;
    rac5_coop_room_tick();
    CHECK(view().state == OPENRAC_MATCH_ROOM_PLAYING && world.party == COOP_PARTY_OPEN);

    /* The match closes its link at the title. */
    world.phase = RAC5_COOP_OFF;
    world.front_end = world.title = 1;
    coop_link_party_close();
    rac5_coop_room_tick();
    CHECK(view().state == OPENRAC_MATCH_ROOM_NONE && view().why[0] == 0);

    openrac_game_match_room->open("here", "ABC234");
    CHECK(world.opened == 2 && strcmp(world.asked, "here ABC234") == 0);
    world.party = COOP_PARTY_OPEN;
    rac5_coop_room_tick();
    CHECK(world.meetings == 2 && world.own == 1);
    openrac_game_match_room->leave();
    openrac_game_match_room->leave();
    rac5_coop_room_tick();
    CHECK(view().state == OPENRAC_MATCH_ROOM_NONE && world.party == COOP_PARTY_OFF);
}

/* The page says why a room did not open or was closed before a match. */
static void test_reasons(void) {
    at_the_title();
    openrac_game_match_room->open("here", "ZZZZZZ");
    world.party = COOP_PARTY_FAILED;
    rac5_coop_room_tick();
    CHECK(view().state == OPENRAC_MATCH_ROOM_NONE);
    CHECK(strcmp(view().why, "no room has that code") == 0);
    CHECK(view().reason == OPENRAC_MATCH_ROOM_NOT_FOUND);

    /* A new game was begun instead of waiting. */
    openrac_game_match_room->open("here", NULL);
    CHECK(view().why[0] == 0);
    world.party = COOP_PARTY_OPEN;
    rac5_coop_room_tick();
    world.front_end = world.title = 0;
    rac5_coop_room_tick();
    CHECK(view().state == OPENRAC_MATCH_ROOM_NONE && world.party == COOP_PARTY_OFF);
    CHECK(strcmp(view().why, "you left the title menu") == 0);
    CHECK(view().reason == OPENRAC_MATCH_ROOM_ELSEWHERE);
}

int main(void) {
    rac5_coop_room_install();
    test_nothing_unasked();
    test_two_matches();
    test_reasons();

    return failures != 0;
}
