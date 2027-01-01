/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * DME's object library for Deadlocked (mp_net.h): the settings of the room and each player's data,
 * kept by mp_objects.c in memory the game reads and writes. The game asks for an object's record by
 * its id and finds the data through it. */
#include <string.h>

#include "mp_net.h"
#include "mp_wide.h"

/* The record the game gets: type, three flags, owner, creator, name, and the data at +0x1C. */
#define RECORD_BYTES 0x30u
#define RECORD_OWNER 0x04u
#define RECORD_CREATOR 0x08u
#define RECORD_NAME 0x0Cu
#define RECORD_DATA 0x1Cu
#define DATA_BYTES 0x1D0u
_Static_assert(DATA_BYTES >= GAME_SETTINGS_BYTES, "a row holds either object");

#define OBJECT_FAILED 0x17

static struct {
    gaddr records;   /* MP_OBJECTS records, then as many data */
    int fields;      /* of the type being described */
    int32_t current; /* the object a callback is about */

    struct {
        gaddr name, create, update, destroy;
    } type[MP_OBJECT_TYPES];
} store;

int func_01EC9238(void);
int func_01EC9340(gaddr out, int offset, int size, int kind, int count, gaddr extra);
int func_01EC93E8(
    gaddr id_out,
    int mode,
    int owner_flag,
    int delay,
    int flag,
    int value,
    int other,
    gaddr source,
    gaddr name,
    int type
);
int func_01EC94C0(gaddr out, int id);
int func_01EC9530(int id);
int func_01EC9580(int id);
int func_01EC95D0(gaddr type_out, gaddr name, int size);
int func_01EC9640(int type, gaddr create, gaddr update, gaddr destroy);
int func_01EC96C0(int to, int id);

static gaddr records(void) {
    if (!store.records) {
        store.records = openrac_guest_static(MP_OBJECTS * (RECORD_BYTES + DATA_BYTES));
    }

    return store.records;
}

static gaddr record_at(int row) {
    return records() + (unsigned)row * RECORD_BYTES;
}

static gaddr data_at(int row) {
    return records() + MP_OBJECTS * RECORD_BYTES + (unsigned)row * DATA_BYTES;
}

static void fill_record(int row, const struct mp_object* o) {
    const gaddr r = record_at(row);

    memset(G(r), 0, RECORD_BYTES);
    GREF(uint8_t, r) = (uint8_t)o->type;
    GREF(int32_t, r + RECORD_OWNER) = o->owner;
    GREF(int32_t, r + RECORD_CREATOR) = o->creator;
    GREF(gaddr, r + RECORD_DATA) = data_at(row);

    if (store.type[o->type].name) {
        strncpy(G(r + RECORD_NAME), G(store.type[o->type].name), RECORD_DATA - RECORD_NAME - 1);
    }
}

/* ---- What mp_objects.c tells ---- */

static uint8_t* data(void* user, int row, int type) {
    (void)user, (void)type;
    return G(data_at(row));
}

static uint8_t* wide(void* user) {
    (void)user;
    return mp_wide_settings();
}

/* The callbacks look their object up again, and some leave the id out of that call: the register
 * still has it on the console. */
static void tell(gaddr function, const struct mp_object* o, int field) {
    const int32_t before = store.current;

    if (!function) {
        return;
    }

    store.current = o->id;
    GFN(void (*)(int, int, int), function)(o->creator, o->id, field);
    store.current = before;
}

static void created(void* user, int row, const struct mp_object* o) {
    (void)user;
    fill_record(row, o);
    tell(store.type[o->type].create, o, 0);
}

static void updated(void* user, int row, const struct mp_object* o, int field) {
    (void)user;
    fill_record(row, o);

    /* The players' callback shifts a bit by the field's number, so it hears of each field. */
    if (o->type == OBJECT_PLAYER_DATA && field == MP_FIELD_ALL) {
        for (int i = 0; i < PLAYER_FIELDS; i++) {
            tell(store.type[o->type].update, o, i);
        }

        return;
    }

    tell(store.type[o->type].update, o, field);
}

static void destroyed(void* user, int row, const struct mp_object* o) {
    (void)user, (void)row;
    tell(store.type[o->type].destroy, o, 0);
}

const struct mp_object_host mp_netobj_host = {
    .data = data,
    .wide = wide,
    .created = created,
    .updated = updated,
    .destroyed = destroyed,
};

void mp_netobj_reset_types(void) {
    memset(store.type, 0, sizeof store.type);
    store.fields = 0;
}

/* ---- The game's calls ---- */

int func_01EC9238(void) {
    store.fields = 0;
    return 0;
}

/* The fields are the port's own table (rac4_mp_player_fields); the game keeps their numbers. */
int func_01EC9340(gaddr out, int offset, int size, int kind, int count, gaddr extra) {
    (void)offset, (void)size, (void)kind, (void)count, (void)extra;

    if (!out) {
        return OBJECT_FAILED;
    }

    GREF(int32_t, out) = store.fields++;

    return 0;
}

int func_01EC95D0(gaddr type_out, gaddr name, int size) {
    for (int type = 0; type_out && type < MP_OBJECT_TYPES; type++) {
        if (mp_object_bytes(type) == (size_t)size) {
            GREF(int32_t, type_out) = type;
            store.type[type].name = name;

            return 0;
        }
    }

    return OBJECT_FAILED;
}

int func_01EC9640(int type, gaddr create, gaddr update, gaddr destroy) {
    if (type < 0 || type >= MP_OBJECT_TYPES) {
        return OBJECT_FAILED;
    }

    store.type[type].create = create;
    store.type[type].update = update;
    store.type[type].destroy = destroy;

    return 0;
}

int func_01EC93E8(
    gaddr id_out,
    int mode,
    int owner_flag,
    int delay,
    int flag,
    int value,
    int other,
    gaddr source,
    gaddr name,
    int type
) {
    struct mp_objects* s = mp_net_objects();

    (void)mode, (void)owner_flag, (void)delay, (void)flag, (void)value, (void)other, (void)name;

    if (!id_out || !source || !mp_dme_joined()) {
        return OBJECT_FAILED;
    }

    const int row = mp_objects_create(s, type);

    if (row < 0) {
        return OBJECT_FAILED;
    }

    memcpy(G(data_at(row)), G(source), mp_object_bytes(type));
    fill_record(row, &s->row[row]);
    GREF(int32_t, id_out) = s->row[row].id;

    return 0;
}

int func_01EC94C0(gaddr out, int id) {
    const struct mp_objects* s = mp_net_objects();

    if (!out) {
        return OBJECT_FAILED;
    }

    const int row = mp_objects_find(s, store.current ? store.current : id);

    GREF(gaddr, out) = row >= 0 ? record_at(row) : 0;

    /* The library answers 0 with no record for an id it does not know. A callback without its
     * object would follow that null pointer, so it gets the error. */
    return row < 0 && store.current ? OBJECT_FAILED : 0;
}

/* Names the local player's own object, by which the library votes for a host. The server does. */
int func_01EC9530(int id) {
    (void)id;
    return 0;
}

/* The host gives the settings up when the match starts, so that they outlive it. Here they pass to
 * the next host by themselves, and he goes on sending them. */
int func_01EC9580(int id) {
    (void)id;
    return 0;
}

/* Everything is sent as it changes; a whole one goes out with the next dme_update. */
int func_01EC96C0(int to, int id) {
    struct mp_objects* s = mp_net_objects();
    const int row = mp_objects_find(s, id);

    (void)to;

    if (row >= 0 && mp_dme_joined() && s->row[row].session == s->client->session) {
        s->row[row].shown = 0;
    }

    return 0;
}
