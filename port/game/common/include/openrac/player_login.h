/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A login signature from the launcher, or a guest's scoped installation id.
 * No method accepts or returns a player secret. */
#ifndef OPENRAC_PLAYER_LOGIN_H
#define OPENRAC_PLAYER_LOGIN_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum openrac_login_result {
    OPENRAC_LOGIN_FAILED,
    OPENRAC_LOGIN_PLAYER,
    OPENRAC_LOGIN_GUEST
};

/* Runs a launcher request on the single pipe worker. Copies a plain C record of `size` bytes.
 * The worker only touches that copy. The game thread receives it in `finish` on a later pump.
 * Returns 0 if the queue is full or the worker could not start. */
int openrac_player_post(
    void (*work)(void*), void (*finish)(void*), const void* record, size_t size
);

/* Delivers completed requests without waiting for the launcher. */
void openrac_player_pump(void);

/* Takes one exact-length server challenge. An unavailable signer fails closed. */
enum openrac_login_result openrac_player_answer(
    int hub, const char* challenge, size_t length, char* answer, size_t capacity
);

/* Why the last openrac_player_answer of this thread returned OPENRAC_LOGIN_FAILED. */
enum openrac_login_failure {
    OPENRAC_LOGIN_FAILURE_NONE,
    OPENRAC_LOGIN_FAILURE_CHALLENGE, /* The server's challenge is malformed. */
    OPENRAC_LOGIN_FAILURE_SILENT,    /* The launcher gave no usable answer. */
    OPENRAC_LOGIN_FAILURE_CLOCK,     /* The launcher refused, and this device's clock is wrong. */
    OPENRAC_LOGIN_FAILURE_REFUSED,   /* The launcher refused for another reason: a locked key. */
    OPENRAC_LOGIN_FAILURE_GUEST      /* No installation id could be read or kept. */
};

/* Writes to `ahead` how many seconds this device's clock is ahead of the server's (negative when
 * behind), 0 unless the launcher refused. */
enum openrac_login_failure openrac_player_failure(int64_t* ahead);

/* Reads or writes this device's 256 cosmetic profile bytes. Returns 1 on success,
 * 0 for a missing profile and -1 if the launcher cannot service the request. */
int openrac_player_career(uint8_t* bytes, int write);

/* Keeps an opaque signed receipt in the player's card folder. */
int openrac_player_result(const uint8_t* data, size_t size);
/* A bounded social command on the inherited login pipe. Returns 0 for a guest,
 * a refusal or an unavailable launcher. A success may have an empty payload. */
int openrac_player_social(const char* command, char* answer, size_t capacity);

/* Whether the launcher has a profile to log in with. Without one the player is a guest. */
int openrac_player_signed(void);

/* Stops asking a launcher that does not answer: the player is a guest until the game ends. */
void openrac_player_guest(void);

/* Asks the launcher for consent to close the previous game on this server. */
void openrac_player_conflict(void);

#ifdef __cplusplus
}
#endif

#endif
