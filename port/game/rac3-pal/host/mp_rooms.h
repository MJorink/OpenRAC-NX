/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Named city rooms. All views last until the next game thread pump.
 */
#ifndef OPENRAC_RAC3_MP_ROOMS_H
#define OPENRAC_RAC3_MP_ROOMS_H

#include <stdint.h>

/* The rooms, their players and lines, and private messages. */
#include "../../common/lib/mp_talk.h"

/* Return a public player key, or the empty string for a guest or missing peer. */
const char* mp_room_key(int32_t session);
/* Attach up to twenty recent receipts from this player to a report. */
int mp_room_report(int32_t session, const char* reason);
/* Refresh friends and blocks after a change made through the launcher pipe. */
void mp_room_refresh(void);
/* Set a local contact block. Use the account when known, otherwise the guest session. */
int mp_room_block(int32_t session, uint64_t account, int blocked);
/* Test a verified account against the launcher's friends. */
int mp_room_friend(uint64_t account);

#endif
