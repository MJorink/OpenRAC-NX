/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors */
#ifndef OPENRAC_RAC4_MP_LIVE_TALK_H
#define OPENRAC_RAC4_MP_LIVE_TALK_H

#include <stdint.h>

struct mp_advert;
struct mp_client;

/* Between mp_client_init and mp_client_open. */
void live_talk_open(struct mp_client* client);
/* Each frame; `since` is how long the match runs in milliseconds, below 0 before it. */
void live_talk_turn(int64_t since);
/* Asks for a room of the advert's that takes controllers only. Returns 0 when it cannot. */
int live_talk_create(struct mp_client* client, const struct mp_advert* advert);
/* Prints the devices the match does not take, the chat, the marks and the voices this console has. */
void live_talk_report(void);

#endif
