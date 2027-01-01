/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See mp_objects.h. A record goes whole: s32 id, type, owner and creator (big-endian), then the
 * game's bytes. The game's own library sends the changed fields; here the receiver finds them. */
#include "mp_objects.h"

#include <string.h>

/* A field of the settings that is each console's own: its handle. */
#define LOCAL_BYTES 4

void mp_objects_init(
    struct mp_objects* s, struct mp_client* client, const struct mp_object_host* host
) {
    memset(s, 0, sizeof *s);
    s->client = client;
    s->host = *host;
}

size_t mp_object_bytes(int type) {
    return type == OBJECT_GAME_SETTINGS ? GAME_SETTINGS_BYTES
           : type == OBJECT_PLAYER_DATA ? PLAYER_DATA_BYTES
                                        : 0;
}

/* The bytes every console has alike. */
static size_t shared_bytes(int type) {
    return mp_object_bytes(type) - (type == OBJECT_GAME_SETTINGS ? LOCAL_BYTES : 0);
}

int mp_objects_find(const struct mp_objects* s, int32_t id) {
    for (int i = 0; id && i < MP_OBJECTS; i++) {
        if (s->row[i].id == id) {
            return i;
        }
    }

    return -1;
}

static int free_row(const struct mp_objects* s) {
    for (int i = 0; i < MP_OBJECTS; i++) {
        if (!s->row[i].id) {
            return i;
        }
    }

    return -1;
}

/* Whether the room has more slots than the settings object. */
static int is_wide(const struct mp_objects* s) {
    return mp_slots(s->client->room.capacity) > MP_DISC_SLOTS;
}

static uint8_t* wide_rows(const struct mp_objects* s) {
    return s->host.wide(s->host.user);
}

/* Whether the bytes the game shares differ. */
static int differs(int type, const uint8_t* a, const uint8_t* b) {
    if (type == OBJECT_GAME_SETTINGS) {
        return memcmp(a, b, shared_bytes(type)) != 0;
    }

    for (int i = 0; i < PLAYER_FIELDS; i++) {
        const struct rac4_mp_field f = rac4_mp_player_fields[i];

        if (memcmp(a + f.offset, b + f.offset, f.size)) {
            return 1;
        }
    }

    return 0;
}

/* Tells the game before clearing the row so its callback can still look it up by id. */
static void destroy_row(struct mp_objects* s, int row) {
    s->host.destroyed(s->host.user, row, &s->row[row]);
    memset(&s->row[row], 0, sizeof s->row[row]);
}

/* Retires remote players together, as the server can no longer relay their individual releases. */
static void forget_remote_players(struct mp_objects* s) {
    /* A replay can have brought back any player of the finished match. */
    for (int i = 0; i < MP_OBJECTS; i++) {
        const struct mp_object* o = &s->row[i];

        /* The local players stay with the game until it leaves its own session. */
        if (o->id && o->type == OBJECT_PLAYER_DATA && o->session != s->client->session) {
            destroy_row(s, i);
        }
    }
}

/* Ends the record and any players that depended on its slot assignments. */
static void destroy(struct mp_objects* s, int row) {
    /* Until the next settings, every slot is unassigned, even for a replay of the same room. */
    if (s->row[row].type == OBJECT_GAME_SETTINGS) {
        forget_remote_players(s);
        memset(s->client->slot_client, 0xFF, sizeof s->client->slot_client);
        s->settings_started = 0;
    }

    destroy_row(s, row);
}

/* Updates who speaks for each slot and whether the settings still describe a running match. */
static void read_slots(struct mp_objects* s, int row) {
    uint8_t clients[MP_ROOM_MAX];
    int32_t map_at;

    if (s->row[row].type != OBJECT_GAME_SETTINGS) {
        return;
    }

    const uint8_t* data = s->host.data(s->host.user, row, OBJECT_GAME_SETTINGS);

    memset(clients, 0xFF, sizeof clients);
    memcpy(clients, data + SETTINGS_CLIENTS, MP_DISC_SLOTS);

    if (is_wide(s)) {
        const size_t rows = MP_ROOM_MAX - MP_DISC_SLOTS;

        memcpy(clients + MP_DISC_SLOTS, wide_rows(s) + rows * WIDE_CLIENTS_AT, rows);
    }

    mp_client_slots(s->client, clients, MP_ROOM_MAX);

    /* A departing host can mark his slot started without a map time (see mp_wide_room.c). */
    memcpy(&map_at, data + SETTINGS_MAP_AT, sizeof map_at);
    const int started = data[SETTINGS_STATES] >= SLOT_STARTED && map_at != -1;

    /* An elected host can return to staging with the same settings id (mp_match.c). */
    if (s->settings_started && !started) {
        forget_remote_players(s);
    }

    s->settings_started = started;

    /* The server tells the host alone whether his match runs. */
    if (mp_client_index(s->client) != mp_client_host(s->client)) {
        s->client->room.started = started;
    }
}

int mp_objects_create(struct mp_objects* s, int type) {
    const int me = mp_client_index(s->client);
    const int row = free_row(s);

    if (row < 0 || me < 0 || !mp_object_bytes(type)
        || (type == OBJECT_GAME_SETTINGS && me != mp_client_host(s->client))) {
        return -1;
    }

    s->next = (s->next + 1) & 0xFFFF;
    s->next += !s->next;
    s->row[row] = (struct mp_object){
        .id = (me + 1) << 16 | s->next,
        .type = type,
        .owner = me,
        .creator = me,
        .session = s->client->session,
    };
    memset(s->host.data(s->host.user, row, type), 0, mp_object_bytes(type));

    return row;
}

int mp_objects_release(struct mp_objects* s, int32_t id) {
    const int row = mp_objects_find(s, id);

    if (row < 0 || s->row[row].session != s->client->session) {
        return 0;
    }

    mp_client_relay(s->client, 0, RELAY_OBJECT_RELEASE, &id, 1, NULL, 0);
    destroy(s, row);

    return 1;
}

/* The game leaves, and so do this console's own objects. The server keeps the settings until then, and
 * takes no other host's record in their place: the next match in the room has new ones. */
void mp_objects_leave(struct mp_objects* s) {
    /* Releasing the settings first would invalidate the host's own player releases. */
    for (int type = OBJECT_PLAYER_DATA; type <= OBJECT_GAME_SETTINGS; type++) {
        /* The players of a split screen have separate objects. */
        for (int i = 0; i < MP_OBJECTS; i++) {
            /* Only this console can release its own records. */
            if (s->row[i].id && s->row[i].type == type) {
                mp_objects_release(s, s->row[i].id);
            }
        }
    }

    mp_objects_reset(s);
}

static int send_row(struct mp_objects* s, int row, int32_t session) {
    const struct mp_object* o = &s->row[row];
    const int32_t head[4] = {o->id, o->type, o->owner, o->creator};

    if (o->type == OBJECT_GAME_SETTINGS && is_wide(s)
        && !mp_client_relay(
            s->client, session, RELAY_WIDE_SETTINGS, head, 1, wide_rows(s), MP_SETTINGS_WIDE
        )) {
        return 0;
    }

    return mp_client_relay(
        s->client,
        session,
        RELAY_OBJECT,
        head,
        4,
        s->host.data(s->host.user, row, o->type),
        mp_object_bytes(o->type)
    );
}

void mp_objects_send(struct mp_objects* s) {
    for (int i = 0; i < MP_OBJECTS; i++) {
        struct mp_object* o = &s->row[i];

        if (!o->id || o->session != s->client->session) {
            continue;
        }

        const uint8_t* data = s->host.data(s->host.user, i, o->type);

        read_slots(s, i);

        const int wide = o->type == OBJECT_GAME_SETTINGS && is_wide(s);

        if (o->shown && !differs(o->type, o->sent, data)
            && !(wide && memcmp(s->sent_wide, wide_rows(s), MP_SETTINGS_WIDE))) {
            continue;
        }

        /* The settings come first of all: without them nobody's slot is known. */
        if (send_row(s, i, 0)) {
            memcpy(o->sent, data, mp_object_bytes(o->type));

            if (wide) {
                memcpy(s->sent_wide, wide_rows(s), MP_SETTINGS_WIDE);
            }

            o->shown = 1;
        }
    }
}

void mp_objects_send_all(struct mp_objects* s, int32_t session) {
    /* The settings first: a player's data is refused until its slot is known. */
    for (int type = OBJECT_GAME_SETTINGS; type >= OBJECT_PLAYER_DATA; type--) {
        for (int i = 0; i < MP_OBJECTS; i++) {
            if (s->row[i].id && s->row[i].type == type && s->row[i].session == s->client->session) {
                send_row(s, i, session);
            }
        }
    }
}

/* Applies a publication from its owner and tells the game which fields changed. */
static void take_object(struct mp_objects* s, int32_t session, openrac_net_reader r) {
    if (r.n < 16) {
        return;
    }

    const int32_t id = openrac_net_read_i32(&r);
    const int32_t type = openrac_net_read_i32(&r);
    const int32_t owner = openrac_net_read_i32(&r);
    const int32_t creator = openrac_net_read_i32(&r);

    const struct mp_sender from = mp_client_sender(s->client, session);
    int row = mp_objects_find(s, id);

    if (id <= 0 || type < 0 || type >= MP_OBJECT_TYPES || r.n != mp_object_bytes(type)
        || owner != from.client || creator < 0 || creator >= MP_ROOM_MAX) {
        s->client->dropped++;
        return;
    }

    /* A player's data can come before the settings that give its sender the slot. It is asked for
     * again once they are here. */
    if (!mp_object_valid(type, r.p, r.n, &from)
        || (row >= 0 && (s->row[row].type != type || s->row[row].session != session))) {
        s->client->dropped++;
        return;
    }

    const int wide = type == OBJECT_GAME_SETTINGS && is_wide(s);

    if (wide && (s->came.id != id || s->came.session != session)) {
        s->client->dropped++;
        return;
    }

    const int created = row < 0;

    /* Check the creator before replacing any settings. They can predate their present host. */
    if (created
        && (id >> 16 != creator + 1 || (type != OBJECT_GAME_SETTINGS && creator != owner))) {
        s->client->dropped++;
        return;
    }

    /* A room has one settings object: another of the host's replaces it. */
    for (int i = 0; type == OBJECT_GAME_SETTINGS && i < MP_OBJECTS; i++) {
        if (i != row && s->row[i].id && s->row[i].type == type) {
            destroy(s, i);
        }
    }

    if (created) {
        row = free_row(s);

        /* A full store has no space for a new record. */
        if (row < 0) {
            s->client->dropped++;
            return;
        }
    }

    struct mp_object* o = &s->row[row];
    uint8_t* data = s->host.data(s->host.user, row, type);
    uint8_t before[MP_ROOM_MAX];

    memcpy(before, s->client->slot_client, sizeof before);
    o->id = id;
    o->type = type;
    o->owner = owner;
    o->creator = creator;
    o->session = session;

    /* A player's record is changed field by field, as the rest of it is this console's own: the
     * weapon it holds here, and the mask of what is new. */
    if (!created && type == OBJECT_PLAYER_DATA) {
        for (int i = 0; i < PLAYER_FIELDS && o->id == id; i++) {
            const struct rac4_mp_field f = rac4_mp_player_fields[i];

            if (memcmp(data + f.offset, r.p + f.offset, f.size)) {
                memcpy(data + f.offset, r.p + f.offset, f.size);
                s->host.updated(s->host.user, row, o, i);
            }
        }

        return;
    }

    memcpy(data, r.p, shared_bytes(type));

    if (wide) {
        memcpy(wide_rows(s), s->came.rows, MP_SETTINGS_WIDE);
        s->came.id = 0;
    }

    read_slots(s, row);

    if (created) {
        s->host.created(s->host.user, row, o);
    }

    s->host.updated(s->host.user, row, o, MP_FIELD_ALL);

    /* A newcomer's own record may have overtaken the settings that name its slot, and was refused. */
    if (memcmp(before, s->client->slot_client, sizeof before)) {
        mp_client_relay(s->client, 0, RELAY_REPLAY, NULL, 0, NULL, 0);
    }
}

static void take_wide(struct mp_objects* s, int32_t session, openrac_net_reader r) {
    const struct mp_sender from = mp_client_sender(s->client, session);
    const int32_t id = r.n == 4 + MP_SETTINGS_WIDE ? openrac_net_read_i32(&r) : 0;

    if (id <= 0 || !mp_settings_wide_valid(r.p, &from)) {
        s->client->dropped++;
        return;
    }

    s->came.id = id;
    s->came.session = session;
    memcpy(s->came.rows, r.p, MP_SETTINGS_WIDE);
}

void mp_objects_receive(struct mp_objects* s, int32_t session, int kind, openrac_net_reader body) {
    if (kind == RELAY_OBJECT) {
        take_object(s, session, body);
    } else if (kind == RELAY_WIDE_SETTINGS) {
        take_wide(s, session, body);
    } else if (kind == RELAY_OBJECT_RELEASE && body.n == 4) {
        const int row = mp_objects_find(s, openrac_net_read_i32(&body));

        if (row >= 0 && s->row[row].session == session) {
            destroy(s, row);
        }
    } else if (kind == RELAY_REPLAY && body.n == 0) {
        mp_objects_send_all(s, session);
    }
}

void mp_objects_departed(struct mp_objects* s, int client) {
    for (int i = 0; i < MP_OBJECTS; i++) {
        /* The settings pass to the next host. */
        if (s->row[i].id && s->row[i].owner == client && s->row[i].type != OBJECT_GAME_SETTINGS) {
            destroy(s, i);
        }
    }
}

void mp_objects_host(struct mp_objects* s, int now) {
    const struct mp_member* host = mp_client_member_at(s->client, now);

    for (int i = 0; host && i < MP_OBJECTS; i++) {
        struct mp_object* o = &s->row[i];

        if (o->id && o->type == OBJECT_GAME_SETTINGS) {
            o->owner = now;
            o->session = host->session;
            o->shown = 0;
            s->host.updated(s->host.user, i, o, MP_FIELD_OWNER);
        }
    }
}

void mp_objects_reset(struct mp_objects* s) {
    /* A partial settings update belongs to the session that received it. */
    s->came.id = 0;

    for (int i = 0; i < MP_OBJECTS; i++) {
        if (s->row[i].id) {
            destroy(s, i);
        }
    }
}
