/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The profile between the game and the launcher (game/common/lib/mp_account.c), with a launcher
 * here that answers what the test wants. */
#include <stdio.h>
#include <string.h>

#include "../game/common/lib/mp_account.h"
#include "mp_account_worker.h"
#include "openrac/host_env.h"

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "%s:%d: check failed: %s\n", __FILE__, __LINE__, #condition);          \
            failed++;                                                                              \
        }                                                                                          \
    } while (0)

static int failed;
static int64_t now;

/* The launcher. */
static struct {
    const char* state;
    const char* code;
    int refuses; /* a step is not taken */
    int absent;  /* The game was started without a launcher. */
    int gone;
    int unavailable; /* Code reads that lose the lock. */
    char step[1100];
    int steps;
} launcher;

const char* openrac_env_string(const char* name) {
    return !launcher.absent && !strcmp(name, "OPENRAC_SIGNER") ? "pipe" : NULL;
}

int openrac_player_social(const char* command, char* answer, size_t capacity) {
    CHECK(account_worker.working && !launcher.absent);

    if (launcher.gone) {
        return 0;
    }
    if (strcmp(command, "account state") == 0) {
        snprintf(answer, capacity, "%s", launcher.state);
        return 1;
    }
    if (strcmp(command, "account code") == 0) {
        /* A friends update may hold the profile for several ticks. */
        if (launcher.unavailable > 0) {
            launcher.unavailable--;
            return 0;
        }

        snprintf(answer, capacity, "%s", launcher.code);
        return 1;
    }

    launcher.steps++;
    snprintf(launcher.step, sizeof launcher.step, "%s", command);

    return !launcher.refuses;
}

/* The next frame that asks the launcher. */
static openrac_front_account look(void) {
    openrac_front_account view;

    now += 5000;
    mp_account_tick(now);
    mp_account_fill(&view);

    return view;
}

static void choose(int id, const char* name, const char* text) {
    openrac_front_command command = {.kind = OPENRAC_FRONT_DO_ACCOUNT, .id = id};

    snprintf(command.name, sizeof command.name, "%s", name);
    snprintf(command.text, sizeof command.text, "%s", text);
    mp_account_command(&command);
}

/* A new player waits at the way in until the code was seen. */
static void test_a_new_profile(void) {
    launcher.state = "opening 0 0 0 0 0 0 0 0 0";
    mp_account_begin();
    CHECK(look().ask == 0 && mp_account_waiting());

    launcher.state = "empty 0 0 0 0 0 0 0 0 0";
    CHECK(look().ask == 1 && mp_account_waiting());

    choose(OPENRAC_FRONT_PROFILE_CREATE, "Nova", "");
    CHECK(strcmp(launcher.step, "account create 4e6f7661") == 0);

    /* A second press while the first is under way. */
    choose(OPENRAC_FRONT_PROFILE_CREATE, "Nova", "");
    CHECK(launcher.steps == 1);
    launcher.state = "empty 1 0 0 0 0 0 0 0 0";
    CHECK(look().busy == 1);

    launcher.state = "ready 0 1 ok 4e6f7661 30343231 1 0 0 0";
    launcher.code = "414243442d454647482d4a4b4c4d2d4e505152";

    const openrac_front_account view = look();

    CHECK(view.busy == 0 && view.step == 1 && strcmp(view.result, "ok") == 0);
    CHECK(strcmp(view.name, "Nova") == 0 && strcmp(view.tag, "0421") == 0);
    CHECK(strcmp(view.code, "ABCD-EFGH-JKLM-NPQR") == 0 && view.coded == OPENRAC_FRONT_CODE_UNSEEN);
    CHECK(mp_account_waiting());
    choose(OPENRAC_FRONT_PROFILE_PLAY, "", "");
    CHECK(!mp_account_waiting() && !mp_account_cancelled());
    CHECK(mp_account_take_need() == MP_ACCOUNT_STAY);
}

/* Who has a profile is asked nothing. */
static void test_a_profile_goes_in(void) {
    mp_account_begin();
    CHECK(look().ask == 0 && !mp_account_waiting());
    CHECK(strcmp(mp_account_login_name("Player"), "Nova") == 0);
}

/* A new name counts at the server from the next login, a refused one changes nothing. */
static void test_who_logs_in_again(void) {
    choose(OPENRAC_FRONT_PROFILE_RENAME, "Sam", "");
    launcher.state = "ready 0 2 cooldown 4e6f7661 30343231 1 0 0 0";
    CHECK(strcmp(look().result, "cooldown") == 0);
    CHECK(mp_account_take_need() == MP_ACCOUNT_STAY);

    choose(OPENRAC_FRONT_PROFILE_RENAME, "Sam", "");
    launcher.state = "ready 0 3 ok 53616d 30343231 1 0 0 0";
    look();
    CHECK(mp_account_take_need() == MP_ACCOUNT_LOG_IN_AGAIN);
    CHECK(mp_account_take_need() == MP_ACCOUNT_STAY);

    /* After a logout there is no code left to show. */
    choose(OPENRAC_FRONT_PROFILE_LEAVE, "", "");
    launcher.state = "empty 0 4 ok 0 0 0 0 0 0";
    CHECK(look().code[0] == 0);
    CHECK(mp_account_take_need() == MP_ACCOUNT_LOG_IN_AGAIN);
}

/* A guest is asked once, and makes a profile later from the menu: the code comes first. */
static void test_a_guest(void) {
    mp_account_begin();
    CHECK(look().ask == 1);
    choose(OPENRAC_FRONT_PROFILE_PLAY, "", "");
    CHECK(!mp_account_waiting());
    CHECK(strcmp(mp_account_login_name("Player"), "Player") == 0);
    mp_account_begin();
    CHECK(look().ask == 0 && !mp_account_waiting());

    choose(OPENRAC_FRONT_PROFILE_RESTORE, "", "abcd");
    launcher.state = "ready 0 5 ok 53616d 30343231 1 0 0 0";
    look();
    CHECK(mp_account_take_need() == MP_ACCOUNT_STAY);
    choose(OPENRAC_FRONT_PROFILE_PLAY, "", "");
    CHECK(mp_account_take_need() == MP_ACCOUNT_LOG_IN_AGAIN);
}

/* Who turns back does not go online, and is asked again the next time. */
static void test_turning_back(void) {
    launcher.state = "empty 0 5 ok 0 0 0 0 0 0";
    mp_account_begin();
    look();
    choose(OPENRAC_FRONT_PROFILE_CANCEL, "", "");
    CHECK(mp_account_cancelled() && !mp_account_waiting());
    mp_account_begin();
    CHECK(look().ask == 1 && !mp_account_cancelled());
}

/* Checks that a lost state reply cannot release login or hide a pending error. */
static void test_a_launcher_in_trouble(void) {
    mp_account_begin();
    const uint32_t step = look().step;

    launcher.refuses = 1;
    choose(OPENRAC_FRONT_PROFILE_CREATE, "Nova", "");
    launcher.refuses = 0;

    openrac_front_account view = look();

    CHECK(view.busy == 0 && view.step == step + 1 && strcmp(view.result, "failed") == 0);

    choose(OPENRAC_FRONT_PROFILE_CREATE, "Nova", "");
    const int sent = launcher.steps;

    launcher.gone = 1;
    view = look();
    CHECK(view.busy && view.ask && view.step == step + 1 && mp_account_waiting());
    CHECK(view.phase == OPENRAC_FRONT_ACCOUNT_EMPTY);
    launcher.gone = 0;
    launcher.state = "empty 0 6 taken 0 0 0 0 0 0";
    view = look();
    CHECK(!view.busy && view.ask && view.step == step + 2 && !strcmp(view.result, "taken"));
    CHECK(launcher.steps == sent && mp_account_waiting());
}

/* Checks the first poll with a silent launcher, bad replies and no launcher at all. */
static void test_first_poll(void) {
    mp_account_begin();
    launcher.gone = 1;
    CHECK(look().phase == OPENRAC_FRONT_ACCOUNT_OPENING && mp_account_waiting());
    launcher.gone = 0;

    const char* bad[] = {"", "ready", "ready 0 1 ok", "unknown 0 1 ok 0 0 0 0 0 0"};

    /* Neither a short state nor an unknown phase can authorize guest entry. */
    for (size_t n = 0; n < sizeof bad / sizeof bad[0]; n++) {
        launcher.state = bad[n];
        CHECK(look().phase == OPENRAC_FRONT_ACCOUNT_OPENING && mp_account_waiting());
    }

    launcher.absent = 1;
    mp_account_begin();
    CHECK(look().phase == OPENRAC_FRONT_ACCOUNT_NONE && !mp_account_waiting());
    launcher.absent = 0;
}

/* Checks that neither a full queue nor a late acknowledgement sends a creation twice. */
static void test_worker_step(void) {
    const int before = launcher.steps;

    launcher.state = "empty 0 6 ok 0 0 0 0 0 0";
    mp_account_begin();
    look();
    account_worker.full = 1;
    choose(OPENRAC_FRONT_PROFILE_CREATE, "Nova", "");
    CHECK(look().busy && launcher.steps == before);
    account_worker.full = 0;
    account_worker.defer = 1;
    CHECK(look().busy);
    openrac_player_pump();
    CHECK(launcher.steps == before + 1 && account_worker.reply);
    mp_account_begin();
    CHECK(look().busy && mp_account_waiting());
    openrac_player_pump();
    account_worker.defer = 0;
    launcher.gone = 1;
    CHECK(look().busy && mp_account_waiting());
    launcher.gone = 0;
    launcher.state = "ready 0 7 ok 4e6f7661 30343231 2 0 0 0";
    CHECK(look().code[0] && mp_account_waiting() && launcher.steps == before + 1);
    choose(OPENRAC_FRONT_PROFILE_PLAY, "", "");
    launcher.state = "ready 0 7 ok 4e6f7661 30343231 1 0 0 0";
    look();
}

/* Checks every byte of the next menu state after confirming and closing a code. */
static void test_hide_code(void) {
    openrac_front_account view;
    const char blank[sizeof view.code] = {0};

    mp_account_fill(&view);
    CHECK(!memcmp(view.code, blank, sizeof blank));
    choose(OPENRAC_FRONT_PROFILE_SHOW_CODE, "", "");
    CHECK(look().code[0]);
    choose(OPENRAC_FRONT_PROFILE_HIDE_CODE, "", "");
    mp_account_fill(&view);
    CHECK(!memcmp(view.code, blank, sizeof blank));

    /* An answer in flight cannot put the code back after Back. */
    choose(OPENRAC_FRONT_PROFILE_SHOW_CODE, "", "");
    account_worker.defer = 1;
    look();
    openrac_player_pump();
    CHECK(account_worker.reply);
    choose(OPENRAC_FRONT_PROFILE_HIDE_CODE, "", "");
    openrac_player_pump();
    account_worker.defer = 0;
    view = look();
    CHECK(!memcmp(view.code, blank, sizeof blank));
}

/* What the player types goes over whole, however long and whatever it holds. */
static void test_what_is_typed(void) {
    char text[256];

    launcher.state = "empty 0 9 ok 0 0 0 0 0 0";
    look();
    memset(text, 'a', 255);
    text[255] = 0;
    choose(OPENRAC_FRONT_PROFILE_UNLOCK, "", text);
    CHECK(strlen(launcher.step) == strlen("account unlock ") + 510);
    launcher.state = "empty 0 10 password 0 0 0 0 0 0";
    look();

    choose(OPENRAC_FRONT_PROFILE_RESTORE, "", "a b\nc");
    CHECK(strcmp(launcher.step, "account restore 6120620a63") == 0);
    launcher.state = "empty 0 11 code 0 0 0 0 0 0";
    look();

    choose(OPENRAC_FRONT_PROFILE_RESTORE, "", "");
    CHECK(strcmp(launcher.step, "account restore 0") == 0);
    launcher.state = "empty 0 12 code 0 0 0 0 0 0";
    look();

    /* An id that is no step. */
    const int steps = launcher.steps;

    choose(-1, "", "");
    choose(OPENRAC_FRONT_PROFILE_HIDE_CODE + 1, "", "");
    CHECK(launcher.steps == steps);
}

/* Checks a five-second refresh, one queued CREATE, a lost stage and three refused reads. */
static void test_refresh_and_unseen_code(void) {
    launcher.state = "empty 1 12 ok 0 0 0 0 0 0";
    mp_account_begin();
    const uint32_t before = look().step;
    const int sent = launcher.steps;

    /* Button repeat cannot replace the first command. */
    for (int press = 0; press < 10; press++) {
        choose(OPENRAC_FRONT_PROFILE_CREATE, "Nova", "");
    }

    CHECK(look().busy && launcher.steps == sent);
    launcher.state = "empty 0 13 ok 0 0 0 0 0 0";
    CHECK(look().busy && launcher.steps == sent + 1);
    CHECK(strcmp(launcher.step, "account create 4e6f7661") == 0);
    mp_account_begin();
    launcher.state = "ready 0 14 ok 4e6f7661 30343231 1 0 0 0";
    launcher.unavailable = 3;
    launcher.code = "414243442d454647482d4a4b4c4d2d4e505152";
    const openrac_front_account view = look();

    CHECK(view.step == before + 1 && view.ask && !view.code[0]);
    choose(OPENRAC_FRONT_PROFILE_PLAY, "", "");
    CHECK(mp_account_waiting());
    mp_account_begin();
    CHECK(look().ask && !look().code[0]);
    CHECK(strcmp(look().code, "ABCD-EFGH-JKLM-NPQR") == 0);
    choose(OPENRAC_FRONT_PROFILE_PLAY, "", "");
    CHECK(!mp_account_waiting());
}

/* Restarts with an unacknowledged code and refuses to show a partial reply. */
static void test_recovered_code(void) {
    launcher.state = "empty 0 14 ok 0 0 0 0 0 0";
    look();
    launcher.state = "ready 0 14 ok 4e6f7661 30343231 2 0 0 0";
    launcher.code = "41424344";
    mp_account_begin();
    const openrac_front_account waiting = look();

    CHECK(waiting.ask && waiting.coded == OPENRAC_FRONT_CODE_UNSEEN && !waiting.code[0]);
    now += 30000;
    CHECK(strcmp(look().result, "slow") == 0);
    choose(OPENRAC_FRONT_PROFILE_PLAY, "", "");
    CHECK(mp_account_waiting());
    choose(OPENRAC_FRONT_PROFILE_CANCEL, "", "");
    CHECK(mp_account_cancelled());
    mp_account_begin();
    launcher.code = "414243442d454647482d4a4b4c4d2d4e505152";
    CHECK(strcmp(look().code, "ABCD-EFGH-JKLM-NPQR") == 0);
    choose(OPENRAC_FRONT_PROFILE_PLAY, "", "");
    CHECK(look().coded == 1 && strcmp(launcher.step, "account seen") == 0);
    launcher.state = "ready 0 14 ok 4e6f7661 30343231 1 0 0 0";
    CHECK(!look().ask);
}

/* Checks that cancellation cannot cut off an accepted login. */
static void test_late_back(void) {
    mp_account_begin();
    CHECK(!look().ask);
    choose(OPENRAC_FRONT_PROFILE_CANCEL, "", "");
    CHECK(!mp_account_cancelled());
}

/* Checks that the guest choice becomes available after ten seconds without a key. */
static void test_slow_open(void) {
    launcher.state = "opening 0 14 ok 0 0 0 0 0 0";
    mp_account_begin();
    CHECK(!look().ask);
    CHECK(!look().ask);
    CHECK(look().ask && mp_account_waiting());
    account_worker.defer = 1;
    choose(OPENRAC_FRONT_PROFILE_PLAY, "", "");
    CHECK(mp_account_waiting() && !strcmp(launcher.step, "account guest"));
    openrac_player_pump();
    account_worker.defer = 0;
    CHECK(!mp_account_waiting() && !mp_account_cancelled());
}

/* A launcher that never answers (Android froze it) cannot hold the player at the way in. */
static void test_silent_launcher(void) {
    /* Bringing a profile back ends the guest play of the test before. */
    launcher.state = "empty 0 18 ok 0 0 0 0 0 0";
    look();
    choose(OPENRAC_FRONT_PROFILE_RESTORE, "", "abcd");
    launcher.state = "ready 0 19 ok 4e6f7661 30343231 1 0 0 0";
    look();
    choose(OPENRAC_FRONT_PROFILE_PLAY, "", "");
    launcher.gone = 1;
    mp_account_begin();
    CHECK(!look().ask);

    /* One read stays out while the time runs. */
    account_worker.defer = 1;
    CHECK(!look().ask);
    CHECK(look().ask && mp_account_waiting());

    const int before = launcher.steps;

    choose(OPENRAC_FRONT_PROFILE_PLAY, "", "");
    CHECK(!mp_account_waiting() && !mp_account_cancelled());
    CHECK(account_worker.guest && launcher.steps == before);

    /* The late answer changes nothing, and the launcher is not asked again. */
    launcher.gone = 0;
    openrac_player_pump();
    account_worker.defer = 0;
    CHECK(look().phase == OPENRAC_FRONT_ACCOUNT_NONE);
    mp_account_begin();
    CHECK(!mp_account_waiting() && !look().ask);
}

/* Checks the password byte limit before anything reaches the launcher. */
static void test_password_bytes(void) {
    const int before = launcher.steps;

    launcher.state = "empty 0 15 ok 0 0 0 0 0 0";
    look();
    char password[74];

    /* The website accepts 72 bytes. */
    memset(password, 'a', sizeof password - 1);
    password[sizeof password - 1] = 0;
    choose(OPENRAC_FRONT_PROFILE_ADOPT, "Nova", password);
    CHECK(launcher.steps == before && strcmp(look().result, "length") == 0);
    choose(OPENRAC_FRONT_PROFILE_ADOPT, "Nova", "ą ü🙂");
    CHECK(strcmp(launcher.step, "account adopt 4e6f7661 c48520c3bcf09f9982") == 0);
    launcher.state = "empty 0 16 password 0 0 0 0 0 0";
    look();
}

/* Back becomes available without resending a slow registration or losing a late code. */
static void test_slow_registration(void) {
    launcher.state = "empty 0 16 ok 0 0 0 0 0 0";
    mp_account_begin();
    look();
    choose(OPENRAC_FRONT_PROFILE_CREATE, "Nova", "");

    const int sent = launcher.steps;

    launcher.state = "empty 1 16 ok 0 0 0 0 0 0";
    CHECK(look().busy);
    choose(OPENRAC_FRONT_PROFILE_CANCEL, "", "");
    CHECK(mp_account_waiting());
    now += 30000;
    const openrac_front_account slow = look();

    CHECK(slow.busy && strcmp(slow.result, "slow") == 0);
    choose(OPENRAC_FRONT_PROFILE_CANCEL, "", "");
    CHECK(mp_account_cancelled() && launcher.steps == sent);
    launcher.state = "ready 0 17 ok 4e6f7661 30343231 2 0 0 0";
    mp_account_begin();
    const openrac_front_account done = look();

    CHECK(done.ask && !done.busy && done.coded == OPENRAC_FRONT_CODE_UNSEEN);
    CHECK(strcmp(done.code, "ABCD-EFGH-JKLM-NPQR") == 0 && launcher.steps == sent);
    choose(OPENRAC_FRONT_PROFILE_PLAY, "", "");
}

/* A stalled refresh cannot send an abandoned command later. */
static void test_slow_refresh(void) {
    launcher.state = "empty 1 17 ok 0 0 0 0 0 0";
    mp_account_begin();
    look();
    const int before = launcher.steps;

    choose(OPENRAC_FRONT_PROFILE_CREATE, "Nova", "");
    CHECK(look().busy);
    now += 30000;
    const openrac_front_account done = look();

    CHECK(!done.busy && strcmp(done.result, "timeout") == 0);
    launcher.state = "empty 0 18 ok 0 0 0 0 0 0";
    look();
    CHECK(launcher.steps == before);
}

int main(void) {
    account_worker.defer = 0;
    launcher.code = "0";
    test_a_new_profile();
    test_a_profile_goes_in();
    test_who_logs_in_again();
    test_a_guest();
    test_turning_back();
    test_a_launcher_in_trouble();
    test_first_poll();
    test_worker_step();
    test_hide_code();
    test_what_is_typed();
    test_refresh_and_unseen_code();
    test_recovered_code();
    test_late_back();
    test_password_bytes();
    test_slow_registration();
    test_slow_refresh();
    test_slow_open();
    CHECK(account_worker.guest);
    account_worker.guest = 0;
    test_silent_launcher();

    return failed != 0;
}
