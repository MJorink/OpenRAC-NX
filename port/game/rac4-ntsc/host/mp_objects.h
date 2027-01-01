/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's net objects, the replicated records of a room: the settings, which the host owns,
 * and each player's data. The port keeps them instead of DME's object library (Up Your Arsenal's
 * mp_netobj.c). The bytes stay where the game keeps them: struct mp_object_host reaches them. */
#ifndef OPENRAC_RAC4_MP_OBJECTS_H
#define OPENRAC_RAC4_MP_OBJECTS_H

#include "mp_client.h"

/* The settings and ten players', with room for a leaver's beside a newcomer's. */
#define MP_OBJECTS 32

/* The field numbers the game's update callback knows beside a field's own: the owner changed, and
 * the whole record came (net_session_on_update and 0x0015F1D0 read them). */
#define MP_FIELD_OWNER (-2)
#define MP_FIELD_ALL (-1)

struct mp_object {
    int32_t id; /* 0: a free row. The creator's client in the high half, then a count */
    int type;
    int owner, creator; /* DME clients */
    int32_t session;    /* the publisher's */
    int shown;          /* the others have it */
    uint8_t sent[GAME_SETTINGS_BYTES];
};

struct mp_object_host {
    void* user;
    /* The game's memory of the object in row `row`. */
    uint8_t* (*data)(void* user, int row, int type);
    /* The rows of slots 10 to 23 beside the settings, MP_SETTINGS_WIDE bytes. */
    uint8_t* (*wide)(void* user);
    void (*created)(void* user, int row, const struct mp_object* o);
    void (*updated)(void* user, int row, const struct mp_object* o, int field);
    void (*destroyed)(void* user, int row, const struct mp_object* o);
};

struct mp_objects {
    struct mp_client* client;
    struct mp_object_host host;
    struct mp_object row[MP_OBJECTS];
    uint8_t sent_wide[MP_SETTINGS_WIDE];
    int settings_started; /* Last start seen in the settings, independent of host changes. */

    /* The rows that came last, for the settings object right after them. */
    struct {
        int32_t id, session;
        uint8_t rows[MP_SETTINGS_WIDE];
    } came;

    int32_t next;
};

void mp_objects_init(
    struct mp_objects* s, struct mp_client* client, const struct mp_object_host* host
);

/* Returns the size of a type's data, 0 for no type. */
size_t mp_object_bytes(int type);

/* Creates an object of this console's. Returns its row, -1 when the store is full. The data is the
 * game's to fill before the next mp_objects_send. */
int mp_objects_create(struct mp_objects* s, int type);
int mp_objects_find(const struct mp_objects* s, int32_t id);
int mp_objects_release(struct mp_objects* s, int32_t id);

/* Sends what changed in this console's objects since the last call. Call every frame. */
void mp_objects_send(struct mp_objects* s);

/* Every object of this console's to one member who came or came back. */
void mp_objects_send_all(struct mp_objects* s, int32_t session);

/* The client's events: a relay, a member gone, the host changed, the room gone. */
void mp_objects_receive(struct mp_objects* s, int32_t session, int kind, openrac_net_reader body);
void mp_objects_departed(struct mp_objects* s, int client);
void mp_objects_host(struct mp_objects* s, int now);
/* Forgets every object and any unfinished settings update. */
void mp_objects_reset(struct mp_objects* s);
/* Releases local players before the settings retire the roster, then forgets all records. */
void mp_objects_leave(struct mp_objects* s);

#endif
