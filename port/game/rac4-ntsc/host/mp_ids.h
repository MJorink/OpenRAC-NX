/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The players a message names. The game packs a player into 4 bits: the top of a guber's or a
 * shot's id, a nibble of a shot, a push or an event. That ends at 16. A room wider than that has the
 * fifth bit where the game keeps nothing: bit 23 of an id, whose count never gets there, bit 4 of a
 * shot's player byte, and the free last byte of a push. Up Your Arsenal's rooms have the same form,
 * and a room of 16 or fewer has the game's own bytes. */
#ifndef OPENRAC_RAC4_MP_IDS_H
#define OPENRAC_RAC4_MP_IDS_H

#include <stdint.h>

#define MP_NOBODY (-1)
/* The widest room of the game's own ids. */
#define MP_NARROW 16

/* The DME client an id was made by, MP_NOBODY for the map's own and for -1, which is no id. */
int mp_uid_creator(uint32_t uid, int capacity);

/* An id with its creator (MP_NOBODY for the map) in a room of `capacity`: `uid` has type and count. */
uint32_t mp_uid_make(uint32_t uid, int creator, int capacity);

/* Names the pushed player of a CHANNEL_KNOCKBACK; `kick` is the game's -1 to 14. */
void mp_push_write(uint8_t body[16], int slot, int kick, int capacity);
int mp_push_slot(const uint8_t body[16], int capacity);

/* The player who fires in a CHANNEL_WEAPON_FIRE. */
int mp_shot_slot(const uint8_t* body, int capacity);

/* Whether every player that a checked message names can be in a room of `capacity`. */
int mp_ids_valid(int channel, const uint8_t* body, int capacity);

#endif
