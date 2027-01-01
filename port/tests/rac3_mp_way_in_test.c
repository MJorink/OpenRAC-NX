/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Drives the online entry with a fake menu and clock. Event numbers and screen fields come
 * from mp_profiles_screen_input and mp_online_input (seen in game code). */
#include <stdio.h>
#include <string.h>

#include "../game/common/lib/mp_account.h"
#include "mp_account_worker.h"
#include "mp_menus.h"
#include "mp_net_internal.h"
#include "mp_way_in.h"

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "line %d: %s\n", __LINE__, #condition);                                \
            failed++;                                                                              \
        }                                                                                          \
    } while (0)

/* Screen ids, events and fields from mp_profiles_screen_input (seen in game code). */
enum {
    PROFILES = 0,
    PLAY = 0x18,
    LIST = 3,
    ROW = 0x290,
    ACTIVE = 0xEC,
    STRIDE = 0x1F0,
    LOGIN = 6,
    BACK = 5,
    SCREEN = 0x4000,
    PICKER = 0x5000,
    MANAGER = 0x8000
};

/* The fake menu needs only the bottom of RAM, through the manager pointer. */
static uint8_t ram[0x300000];
uint8_t* openrac_guest_base = ram;
struct net_lobby_state lobby;
static int failed;
static int id;
static int64_t now = 1;
static const char* script;
static const char* state;

/* A launcher may start the game with an empty profile. */
const char* openrac_env_string(const char* name) {
    /* A visit without a launcher can proceed without posting a request. */
    if (!strcmp(name, "OPENRAC_SIGNER")) {
        return state ? "pipe" : NULL;
    }

    return strcmp(name, "OPENRAC_RAC3_PROFILE") == 0 ? script : NULL;
}

/* Keeps the test independent of the host clock. */
int64_t mp_net_host_ms(void) {
    return now;
}

/* Models a single current screen. */
int32_t rac3_mp_ui_screen(gaddr* object) {
    *object = SCREEN;
    return id;
}

/* Discards game diagnostics. */
void rac3_mp_log(const char* format, ...) {
    (void)format;
}

/* Supplies the two profile reads and accepts the player's steps. */
int openrac_player_social(const char* command, char* answer, size_t capacity) {
    CHECK(account_worker.working);

    /* Only the worker may poll the launcher. */
    if (!strcmp(command, "account state")) {
        /* A missing launcher leaves the player a guest. */
        if (!state) {
            return 0;
        }

        snprintf(answer, capacity, "%s", state);
    } else if (!strcmp(command, "account code")) {
        snprintf(answer, capacity, "414243442d454647482d4a4b4c4d2d4e505152");
    } else {
        CHECK(!strcmp(command, "account create 4e6f7661") || !strcmp(command, "account seen"));
        answer[0] = 0;
    }

    return 1;
}

/* Starts from the choice of play, even on a quick second visit. */
static void visit(void) {
    id = PLAY;
    rac3_way_in_covers();
    id = PROFILES;
    GREF(int32_t, PROFILES_SUBSTATE) = LIST;
}

/* Runs one frame in which the list can take a choice. */
static int update(void) {
    now++;
    const int event = rac3_way_in_event(SCREEN, 0);

    rac3_way_in_updated(event != 0);
    return event;
}

/* Checks that a local card stays empty and the player still controls the list. */
static void test_local(void) {
    GREF(int32_t, NET_LOCAL_PLAY) = 1;
    visit();
    rac3_way_in_make_record();
    CHECK(!rac3_way_in_scripted() && !rac3_way_in_covers());
    CHECK(rac3_way_in_event(SCREEN, BACK) == BACK);
    CHECK(!GREF(uint8_t, NET_PROFILES + ACTIVE));
    GREF(int32_t, NET_LOCAL_PLAY) = 0;
}

/* Checks that the first draw hides the list and cancellation ends only this visit. */
static void test_cancel(void) {
    state = "empty 0 0 ok 0 0 0 0 0 0";
    visit();
    CHECK(rac3_way_in_covers());
    CHECK(update() == 0 && mp_account_waiting());
    mp_account_command(&(openrac_front_command){.id = OPENRAC_FRONT_PROFILE_CANCEL});
    CHECK(update() == BACK);
    visit();
    CHECK(update() == 0 && mp_account_waiting() && !mp_account_cancelled());
}

/* Waits for an idle list update even when card setup returns zero on the way to state 3. */
static void test_card_setup(void) {
    state = NULL;
    visit();
    /* The previous state starts input, without checking the card dialog. */
    GREF(int32_t, PROFILES_SUBSTATE) = LIST - 1;
    CHECK(rac3_way_in_event(SCREEN, 0) == 0);
    GREF(int32_t, PROFILES_SUBSTATE) = LIST;
    rac3_way_in_updated(0);
    CHECK(update() == 0);
    CHECK(update() == LOGIN);
}

/* Checks an idle list, no launcher and no active save, then a failed login. */
static void test_failed_login(void) {
    state = NULL;
    visit();
    CHECK(update() == 0 && !mp_account_waiting());
    CHECK(update() == LOGIN && !mp_account_waiting());
    CHECK(GREF(int32_t, SCREEN + ROW) == 1 && GREF(uint8_t, NET_PROFILES + ACTIVE));
    int event = 0;

    /* A pending Medius reply can outlast the list's one-second idle limit. */
    lobby.login_waiting = 1;

    /* More than a second of idle updates at sixty frames per second. */
    for (int n = 0; n < 65; n++) {
        CHECK(update() == 0);
    }

    lobby.login_waiting = 0;

    /* A failed login gets a second to leave the list. */
    for (int n = 0; n < 65 && !event; n++) {
        event = update();
    }

    CHECK(event == BACK);
}

/* Checks that a profile made during entry starts one login after its code is shown. */
static void test_create_while_waiting(void) {
    state = "ready 0 1 ok 53616d 30343231 1 0 0 0";
    visit();
    CHECK(update() == 0 && account_worker.reply);

    /* The previous visit's ready answer must not skip this visit's choice. */
    state = "empty 0 2 ok 0 0 0 0 0 0";
    visit();
    CHECK(update() == 0 && mp_account_waiting());
    CHECK(update() == 0 && mp_account_waiting());
    const openrac_front_command create = {.id = OPENRAC_FRONT_PROFILE_CREATE, .name = "Nova"};
    const openrac_front_command play = {.id = OPENRAC_FRONT_PROFILE_PLAY};

    mp_account_command(&create);
    state = "ready 0 3 ok 4e6f7661 30343231 2 0 0 0";
    CHECK(update() == 0 && update() == 0);
    mp_account_command(&play);
    CHECK(mp_account_waiting() && update() == 0);
    openrac_front_account view;

    mp_account_fill(&view);
    CHECK(view.ask && view.coded == OPENRAC_FRONT_CODE_UNSEEN && view.code[0]);
    mp_account_command(&play);
    CHECK(update() == LOGIN && !strcmp(mp_account_login_name("Player"), "Nova"));
    openrac_player_pump();
    CHECK(update() == 0 && mp_account_take_need() == MP_ACCOUNT_STAY);
    state = NULL;
}

/* The disc runs the city picker inside PROFILES, before it opens the licence or news. */
static void test_login_city_picker(void) {
    enum {
        REVISION = 0x2B0,
        COUNT = 0x2B4
    };

    state = NULL;
    visit();
    GREF(int32_t, PICKER + ROW) = 1;
    GREF(int32_t, PICKER + COUNT) = 1;
    CHECK(!rac3_way_in_press(SCREEN_CITIES, PICKER));
    CHECK(update() == 0 && update() == LOGIN);

    /* A reopened picker starts with a waiting row and the old list's data. */
    GREF(int32_t, PICKER + REVISION) = -1;
    CHECK(!rac3_way_in_press(SCREEN_CITIES, PICKER));
    GREF(int32_t, PICKER + REVISION) = 1;
    GREF(int32_t, PICKER + COUNT) = 0;
    CHECK(!rac3_way_in_press(SCREEN_CITIES, PICKER));
    GREF(int32_t, PICKER + COUNT) = 1;
    GREF(int32_t, PICKER + ROW) = 0;
    CHECK(!rac3_way_in_press(SCREEN_CITIES, PICKER));
    GREF(int32_t, PICKER + ROW) = 1;
    CHECK(rac3_way_in_covers() && rac3_way_in_press(SCREEN_CITIES, PICKER) == GAME_CROSS);
    rac3_way_in_arrived();
    CHECK(!rac3_way_in_press(SCREEN_CITIES, PICKER));
}

/* Checks slow logins, even with no intervening frames, and both intermediate screens. */
static void test_blocking_login(void) {
    /* Network waits of five, twenty and sixty seconds. */
    const int delays[] = {5000, 20000, 60000};

    /* The wait inside LOGIN can draw frames or block completely. */
    for (unsigned n = 0; n < sizeof delays / sizeof delays[0]; n++) {
        visit();
        CHECK(update() == 0);
        rac3_way_in_updated(1);
        CHECK(update() == 0);
        CHECK(update() == LOGIN);
        now += delays[n];
        CHECK(update() == 0);
        CHECK(update() == 0 && !mp_account_waiting());
        id = SCREEN_LICENCE;
        CHECK(rac3_way_in_covers() && rac3_way_in_press(id, SCREEN) == LICENCE_ACCEPT);
        id = SCREEN_NEWS;
        CHECK(rac3_way_in_covers() && rac3_way_in_press(id, SCREEN) == GAME_CROSS);
        id = SCREEN_HUB;
        CHECK(!rac3_way_in_covers());
        rac3_way_in_arrived();
    }
}

/* Checks each possible parent of the hub, including a logout within the same second. */
static void test_logout(void) {
    id = PROFILES;
    CHECK(update() == 0);
    CHECK(rac3_way_in_event(SCREEN, 0) == BACK);
    CHECK(rac3_way_in_question() == 0xF5F);
    rac3_way_in_updated(1);
    CHECK(!rac3_way_in_question());
    rac3_way_in_arrived();
    rac3_way_in_again();
    CHECK(rac3_way_in_question() == 0xF64);
    CHECK(update() == 0 && update() == LOGIN);
    CHECK(!rac3_way_in_question());
    rac3_way_in_arrived();
    rac3_way_in_again();
    id = PLAY;
    CHECK(rac3_way_in_covers());
    CHECK(rac3_way_in_press(id, SCREEN) == GAME_CROSS);
    CHECK(!rac3_way_in_press(id, SCREEN) && !GREF(int32_t, SCREEN + ROW));
    id = PROFILES;
    CHECK(update() == 0 && update() == LOGIN);
}

/* Checks a saved record with no stored password, then a bot on an empty card. */
static void test_records_and_scripts(void) {
    /* A later slot is active. The first one and the saved password flag must stay empty. */
    memset(G(NET_PROFILES), 0, STRIDE * 2);
    GREF(uint8_t, NET_PROFILES + STRIDE + ACTIVE) = 1;
    visit();
    CHECK(update() == 0 && update() == LOGIN);
    CHECK(GREF(int32_t, SCREEN + ROW) == 2 && !GREF(uint8_t, NET_PROFILES + ACTIVE));
    CHECK(!GREF(uint8_t, NET_PROFILES + STRIDE + 0x50));

    GREF(uint8_t, NET_PROFILES + STRIDE + ACTIVE) = 0;
    script = "Bot:local";
    state = "empty 0 0 ok 0 0 0 0 0 0";
    visit();
    CHECK(rac3_way_in_scripted() && !rac3_way_in_covers());
    CHECK(update() == 0 && update() == LOGIN);
    CHECK(!rac3_way_in_press(SCREEN_CITIES, PICKER));
    CHECK(!mp_account_waiting() && !rac3_way_in_covers());
    /* Name and password offsets from mp_profiles_login (seen in game code). */
    CHECK(strcmp(G(NET_PROFILES + 0x1D), "Bot") == 0);
    CHECK(strcmp(G(NET_PROFILES + 0x3D), "local") == 0);
    CHECK(update() == 0 && update() == 0);
    CHECK(rac3_way_in_event(SCREEN, BACK) == BACK);
}

int main(void) {
    GREF(gaddr, SCREEN_MANAGER) = MANAGER;
    GREF(int32_t, MANAGER + MGR_REQUESTS) = MGR_NO_REQUEST;
    test_local();
    test_cancel();
    test_failed_login();
    test_create_while_waiting();
    test_card_setup();
    test_login_city_picker();
    test_blocking_login();
    test_logout();
    test_records_and_scripts();

    return failed != 0;
}
