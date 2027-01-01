/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Checks of everything another player sends, before the game reads a byte of it. */
#ifndef OPENRAC_RAC4_MP_VALIDATE_H
#define OPENRAC_RAC4_MP_VALIDATE_H

#include <stddef.h>
#include <stdint.h>

/* Who sent a message, in the receiver's room. */
struct mp_sender {
    int client;     /* its DME client, 0 to MP_ROOM_MAX - 1 */
    int host;       /* it is the room's host */
    int capacity;   /* the room's, which decides the form of an id (mp_ids.h) */
    unsigned slots; /* the game slots that belong to it, a bit each */
};

#define MP_GUBERS 8

/* What the loaded map holds, for the ids a message indexes it with. */
struct mp_world {
    unsigned heroes;       /* a bit for each slot with a live hero */
    int mobys;             /* the map's moby table */
    int gubers[MP_GUBERS]; /* the pool of each guber category, 0 for none */
    int events_free;       /* the free event nodes, of which one message takes one */
    int kills_free;        /* what the kill feed still takes */
};

/* Returns the bytes a packed pad takes after its head, 0 when `size` bytes do not hold it. */
size_t mp_pad_bytes(const uint8_t* body, size_t size);

/* Returns whether `size` bytes are one whole message of the game's `channel` that `from` may send.
 * The channels of a match need its `world`: with NULL, as in the lobby, they are refused. */
int mp_message_valid(
    int channel,
    const uint8_t* body,
    size_t size,
    const struct mp_sender* from,
    const struct mp_world* world
);

/* The same for the data of a net object of `type`. */
/* The rows of slots 10 to 23 beside a settings object (RELAY_WIDE_SETTINGS). */
int mp_settings_wide_valid(const uint8_t rows[MP_SETTINGS_WIDE], const struct mp_sender* from);

int mp_object_valid(int type, const uint8_t* data, size_t size, const struct mp_sender* from);

#endif
