/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The launcher worker for the account and online entry tests. Each test supplies the pipe
 * and pumps replies on the test thread, so a visit can end between a request and its answer. */
#ifndef OPENRAC_TESTS_MP_ACCOUNT_WORKER_H
#define OPENRAC_TESTS_MP_ACCOUNT_WORKER_H

#include <stdlib.h>
#include <string.h>

#include "openrac/player_login.h"

/* One copied job is enough for a profile poll or a step. */
static struct {
    int working;           /* Only work may use the pipe. */
    int full;              /* Force a queue refusal before the command reaches the launcher. */
    int defer;             /* Hold the answer for the next frame. */
    void* reply;           /* The worker's copy until the game pumps it. */
    void (*finish)(void*); /* The callback that consumes the copy. */
    int guest;             /* The game went on without the launcher. */
} account_worker = {.defer = 1};

void openrac_player_guest(void) {
    account_worker.guest = 1;
}

void openrac_player_pump(void) {
    void* reply = account_worker.reply;

    /* Free the slot first because a state reply may ask for the code. */
    if (reply) {
        account_worker.reply = NULL;
        account_worker.finish(reply);
        free(reply);
    }
}

int openrac_player_post(
    void (*work)(void*), void (*finish)(void*), const void* record, size_t size
) {
    /* A rejected post never reached the desk. */
    if (account_worker.full || account_worker.reply) {
        return 0;
    }

    void* copy = malloc(size);

    if (!copy) {
        return 0;
    }

    memcpy(copy, record, size);
    account_worker.working = 1;
    work(copy);
    account_worker.working = 0;

    /* A one-way acknowledgement needs no game callback. */
    if (!finish) {
        free(copy);
        return 1;
    }

    account_worker.reply = copy;
    account_worker.finish = finish;

    /* A test that needs only the result can collect it in the same frame. */
    if (!account_worker.defer) {
        openrac_player_pump();
    }

    return 1;
}

#endif
