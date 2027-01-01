/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Read contacts on the pipe worker and publish them on the game thread. Only blocked ids go on the wire.
 */
#include "mp_net_internal.h"
#include "mp_rooms.h"
#include "openrac/player_login.h"

/* The launcher lists up to 32 friends and 64 saved blocks. Blocks made here also cover guests.
 * The server takes 128 in all, so the two kinds of block have half each. */
#define FRIENDS_MOST 32
#define BLOCKS_MOST 64

static struct {
    int64_t friends[FRIENDS_MOST], ignored[BLOCKS_MOST], local[BLOCKS_MOST];
    int known, blocked, count;
    int available;    /* Negative while waiting for the first buddy list. */
    unsigned request; /* Only the latest refresh may publish. */
} contacts;

/* A zero id is never a friend or a block. */
static int contact_index(const int64_t* ids, int count, int64_t id) {
    for (int i = 0; i < count; ++i) {
        if (ids[i] == id) {
            return i;
        }
    }
    return -1;
}

/* Parse id, presence and hex name atomically, `most` rows at the most. A failed refresh keeps the
 * existing list. */
static void contact_rows(const char* request, int64_t* ids, int most, int* count) {
    char answer[8192];
    int64_t next[BLOCKS_MOST] = {0};
    int n = 0;
    if (!openrac_player_social(request, answer, sizeof answer)) {
        return;
    }
    const char* at = answer;
    while (*at) {
        char* end;
        const long long id = strtoll(at, &end, 10);
        if (id <= 0 || id == INT64_MAX || n == most || *end != ' '
            || (end[1] != '0' && end[1] != '1') || end[2] != ' ') {
            return;
        }
        at = end + 3;
        const size_t len = strspn(at, "0123456789abcdefABCDEF");
        if (!len || (len & 1) || (at[len] && at[len] != ',')) {
            return;
        }
        next[n++] = id;
        at += len + (at[len] == ',');
    }
    memcpy(ids, next, (size_t)most * sizeof *ids);
    *count = n;
}

/* An explicit disconnect can switch users. */
void mp_contacts_close(void) {
    const unsigned request = contacts.request + 1;

    memset(&contacts, 0, sizeof contacts);
    contacts.request = request;
}

int mp_room_friend(uint64_t account) {
    return account && contact_index(contacts.friends, contacts.known, (int64_t)account) >= 0;
}

/* Check both the saved account and the current session. */
int mp_contacts_blocked(int32_t session, uint64_t account) {
    return contact_index(contacts.ignored, contacts.blocked, (int64_t)account) >= 0
           || contact_index(contacts.local, contacts.count, (int64_t)account) >= 0
           || contact_index(contacts.local, contacts.count, -(int64_t)session) >= 0;
}

/* Replace the complete set in one packet so updates cannot expose a partial list. */
static void contact_publish(void) {
    int64_t ids[2 * BLOCKS_MOST];
    int n = contacts.count;
    memcpy(ids, contacts.local, sizeof contacts.local);
    for (int i = 0; i < contacts.blocked; ++i) {
        if (contact_index(ids, n, contacts.ignored[i]) < 0) {
            ids[n++] = contacts.ignored[i];
        }
    }
    mp_net_srv_begin(PACKET_ROOMS, 1);
    mp_net_srv_u8(n);
    for (int i = 0; i < n; ++i) {
        mp_net_srv_i32((int32_t)((uint64_t)ids[i] >> 32));
        mp_net_srv_i32((int32_t)ids[i]);
    }
    mp_net_srv_end();
}

/* The worker owns both replies until the game can swap the complete lists. */
typedef struct {
    unsigned request;              /* Retired when the player disconnects. */
    int known;                     /* Negative when the launcher did not reply. */
    int blocked;                   /* A failed read preserves the previous list. */
    int64_t friends[FRIENDS_MOST]; /* Friends by account. */
    int64_t ignored[BLOCKS_MOST];  /* Blocks by account. */
} ContactRead;

/* Reads both lists without accessing the game's live contacts. */
static void read_contacts(void* record) {
    ContactRead* next = record;

    contact_rows("buddies", next->friends, FRIENDS_MOST, &next->known);
    contact_rows("ignored", next->ignored, BLOCKS_MOST, &next->blocked);
}

/* Sends the new blocks only to the city that asked for them. */
static void publish_contacts(void* record) {
    const ContactRead* next = record;

    /* An account change retires both lists. */
    if (next->request != contacts.request) {
        return;
    }

    contacts.available = next->known >= 0;

    /* A failed refresh leaves the last good list on screen. */
    if (contacts.available) {
        memcpy(contacts.friends, next->friends, sizeof contacts.friends);
        contacts.known = next->known;
    }

    /* A failed read cannot clear an existing block. */
    if (next->blocked >= 0) {
        memcpy(contacts.ignored, next->ignored, sizeof contacts.ignored);
        contacts.blocked = next->blocked;
    }

    /* Only a logged-in game server understands room blocks. */
    if (srv.rooms && srv.stream && srv.login == LOGIN_READY) {
        contact_publish();
    }
}

int mp_contacts_status(void) {
    return contacts.available;
}

void mp_room_refresh(void) {
    ContactRead next = {.request = ++contacts.request, .known = -1, .blocked = -1};

    /* An existing buddy list remains usable during a refresh. */
    if (!contacts.available) {
        contacts.available = -1;
    }

    /* A rejected request has no later callback. */
    if (!openrac_player_post(read_contacts, publish_contacts, &next, sizeof next)) {
        publish_contacts(&next);
    }
}

int mp_room_block(int32_t session, uint64_t account, int blocked) {
    if (!srv.rooms || !srv.stream || srv.login != LOGIN_READY || session <= 0
        || session == srv.session || account > INT64_MAX) {
        return 0;
    }
    const int64_t id = account ? (int64_t)account : -(int64_t)session;
    const int index = contact_index(contacts.local, contacts.count, id);
    if (blocked && index < 0) {
        if (contacts.count == BLOCKS_MOST) {
            return 0;
        }
        contacts.local[contacts.count++] = id;
    } else if (!blocked && index >= 0) {
        contacts.local[index] = contacts.local[--contacts.count];
    }
    contact_publish();
    return 1;
}
