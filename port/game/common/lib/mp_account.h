/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The player's profile, which the launcher keeps and the game shows (launcher/docs/PLAYER_KEYS.md).
 * The way into online play asks here first: without a profile the player makes one, brings theirs
 * back or goes on as a guest. */
#ifndef OPENRAC_MP_ACCOUNT_H
#define OPENRAC_MP_ACCOUNT_H

#include <stdint.h>

#include "mpui/front/contract.h"

/* What the game has to do after a command. */
enum mp_account_need {
    MP_ACCOUNT_STAY,
    MP_ACCOUNT_LOG_IN_AGAIN /* the server knows the player as somebody else until then */
};

/* Queues a poll on the launcher worker. The game pumps replies each frame, including during
 * login. `now` is the game's clock in milliseconds. */
void mp_account_tick(int64_t now);

/* The way into online play begins: the player is asked for a profile, unless there is one or they
 * chose to be a guest since the game started. */
void mp_account_begin(void);

/* Whether the way in still waits, for the launcher or for the player. */
int mp_account_waiting(void);

/* Whether the player turned back instead of choosing. */
int mp_account_cancelled(void);

/* The profile's spelling for login, or the game's own name for a guest. */
const char* mp_account_login_name(const char* fallback);

/* Fills what the front end shows. */
void mp_account_fill(openrac_front_account* out);

/* Carries out OPENRAC_FRONT_DO_ACCOUNT. */
void mp_account_command(const openrac_front_command* command);

/* Returns what the last step the player asked for needs now that it ended, once. */
enum mp_account_need mp_account_take_need(void);

#endif
