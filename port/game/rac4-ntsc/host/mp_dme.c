/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * DME's room for Deadlocked (mp_net.h): the functions its network code calls in SCE-RT's DME, with
 * the room of the OpenRAC server behind them. The port's screens enter the room first; the game then
 * connects (0x0015A170) and joins (0x0015AA58) as on the console, and finds it done. The callbacks
 * run in dme_update, where the library runs them. */
#include <stdio.h>
#include <string.h>

#include "mp_ids.h"
#include "mp_net.h"
#include "mp_wide.h"
#include "openrac/net_playback.h"

/* The library's own answers: 0x17 for a missing pointer, 8 for a connection that is none, 12 for
 * nothing to do. */
#define DME_OK 0
#define DME_NO_CONNECTION 8
#define DME_IDLE 12
#define DME_NO_POINTER 0x17

#define STATUS_UP 1

static struct {
    gaddr handler[MP_CHANNELS]; /* in the order of registering */
    int handlers;
    int connected, joining, joined;
    gaddr on_joined, on_member, on_host;
    uint32_t told; /* the clients the game knows, a bit each */
    /* The rows past ten of the match state that comes next, and whose. */
    int32_t rows_from;
    uint8_t rows[MP_MATCH_WIDE_ROW * (MP_ROOM_MAX - MP_DISC_SLOTS)];
} dme;

int func_01E9DE38(gaddr config, gaddr result);
int func_01E9DF88(void);
int func_01E9E060(gaddr out, int client);
int func_01E9E0C0(int connection, int send_wait, int receive_wait);
int func_01E9E138(gaddr id_out, gaddr handler);
/* Sends a game message through the relay, including the extra rows of a wide match. */
int func_01E9E198(int flags, int connection, int to, int group, int id, int size, gaddr body);
int func_01E9E270(int flags, int connection, int to, int channel, int size, gaddr body);
int func_01E9E360(gaddr request, gaddr result);
int func_01E9E3E0(gaddr options);
int func_01E9E428(gaddr settings, gaddr result);
int func_01E9E580(gaddr text);
int func_01E9E5D0(gaddr out, int connection);
int func_01E9E630(gaddr out);
int func_01E9E668(int connection, gaddr out);
int func_01E9E6B0(gaddr out, int connection);
int func_01E9E710(gaddr config);
int func_01E9E798(void);
int func_01E9E7E8(gaddr out);
int func_01E9E838(int connection);
int func_01E9E898(gaddr request);
int func_01E9E8C8(gaddr request);
int func_01E9E918(int connection, gaddr options);
int func_01E9EB08(gaddr options, gaddr result);
int func_01EA2750(gaddr request);
int func_01EC9730(gaddr out, int connection);
int func_0015DBB8(void);
/* Counts kills waiting for the next frame (seen in game code: match_flush_kill_queue). */
void func_00543338(void);

/* A room whose seats are known: before that this console has no number. */
static int in_room(void) {
    const struct mp_client* c = mp_net_client();

    return c && c->room.in && !c->room.campaign && mp_client_index(c) >= 0;
}

int mp_dme_joined(void) {
    return dme.joined;
}

void mp_dme_reset(void) {
    dme.connected = dme.joining = dme.joined = 0;
    dme.told = 0;
}

void mp_dme_handlers_reset(void) {
    memset(dme.handler, 0, sizeof dme.handler);
    dme.handlers = 0;
}

static void call(gaddr function, int32_t a, int32_t b, int32_t c) {
    if (function) {
        GFN(void (*)(gaddr), function)(mp_net_words(a, b, c));
    }
}

void mp_dme_member(int client, int leaves) {
    if (client < 0 || client >= MP_ROOM_MAX || (int)(dme.told >> client & 1) != leaves) {
        return;
    }

    dme.told ^= 1u << client;
    call(dme.on_member, leaves, MP_CONNECTION, client);
}

void mp_dme_host(int client) {
    call(dme.on_host, MP_CONNECTION, client, 0);
}

void mp_dme_wide_match(int32_t session, const uint8_t* body, size_t size) {
    const struct mp_client* c = mp_net_client();
    const int slots = mp_slots(c->room.capacity);

    dme.rows_from = 0;

    if (session == c->room.host && size > 1 && body[0] == slots
        && mp_wide_match_valid(body + 1, size - 1, slots)) {
        memcpy(dme.rows, body + 1, size - 1);
        dme.rows_from = session;
    }
}

/* A running match has no end reason (seen in game code: net_apply_score_message). These four bytes
 * distinguish a complete score update from the disc's initial clock broadcast. */
static const uint8_t kLiveScores[] = {'R', '4', 'L', 'S'};

/* Returns whether this running state also carries scores for a late console. */
static int has_live_scores(const uint8_t* body) {
    return body[MATCH_STATE_KIND] == 1 && !memcmp(body, kLiveScores, sizeof kLiveScores);
}

/* Requires the host's preceding rows whenever a score update would also replace the first ten. */
static int has_rows(int client, const uint8_t* body) {
    const struct mp_client* c = mp_net_client();
    const int slots = mp_wide_slots();
    const struct mp_member* from = mp_client_member_at(c, client);

    /* A clock broadcast on its own takes no scores. */
    if (slots <= MP_DISC_SLOTS
        || (body[MATCH_STATE_KIND] != MATCH_FINAL && !has_live_scores(body))) {
        return 1;
    }

    return from && dme.rows_from && from->session == dme.rows_from;
}

void mp_dme_finish_scores(void) {
    const int slots = mp_wide_slots();

    if (slots > MP_DISC_SLOTS && dme.rows_from) {
        mp_wide_match_read(dme.rows, (size_t)(slots - MP_DISC_SLOTS) * MP_MATCH_WIDE_ROW, slots);
    }
}

/* The scores past ten, before each match state and to the same players. */
static int send_rows(struct mp_client* c, int to) {
    const int slots = mp_wide_slots();
    const struct mp_member* m = to == -1 || to == 0xFFFE ? NULL : mp_client_member_at(c, to);
    uint8_t rows[1 + sizeof dme.rows];

    if (slots <= MP_DISC_SLOTS) {
        return 1;
    }

    rows[0] = (uint8_t)slots;

    const size_t size = 1 + mp_wide_match_write(rows + 1, sizeof rows - 1, slots);

    return mp_client_relay(c, m ? m->session : 0, RELAY_WIDE_MATCH, NULL, 0, rows, size);
}

void mp_dme_message(int client, int channel, const uint8_t* body, size_t size) {
    static gaddr buffer;

    if (channel < 0 || channel >= dme.handlers || !dme.handler[channel] || size > MP_PACKET_MAX
        || !(dme.told >> client & 1)) {
        return;
    }

    if (channel == CHANNEL_MATCH_STATE && !has_rows(client, body)) {
        return;
    }

    if (!buffer) {
        buffer = openrac_guest_static(MP_PACKET_MAX);
    }

    memcpy(G(buffer), body, size);

    /* Count queued kills before replacing the totals, as for a final result in mp_results.c. */
    if (channel == CHANNEL_MATCH_STATE && has_live_scores(body)) {
        func_00543338();

        /* A bad first table also rules out the rows past ten. */
        if (mp_read_live_scores(body)) {
            mp_dme_finish_scores();
        }
    }

    /* Who sent an event is who it came from. */
    if (channel == CHANNEL_GUBER_EVENT && mp_wide_slots() > MP_NARROW) {
        mp_event_sender(G(buffer), client);
    }

    const int movement = channel == CHANNEL_PLAYER_STATE_STREAM;

    if (movement) {
        openrac_net_playback_receive(client, G(buffer), size);
    }

    GFN(int (*)(int, int, int, gaddr),
        dme.handler[channel])(MP_CONNECTION, channel, client, buffer);

    if (channel == CHANNEL_MATCH_STATE) {
        dme.rows_from = 0;
    }

    if (movement) {
        openrac_net_playback_received();
    }
}

/* The game is in the room: it hears its own success, who is there, and who the host is. */
static void join_now(void) {
    const struct mp_client* c = mp_net_client();

    dme.joining = 0;

    if (!in_room()) {
        call(dme.on_joined, 1, 0, 0);
        return;
    }

    dme.joined = 1;
    dme.told = 0;
    dme.rows_from = 0;
    mp_wide_open(c->room.capacity);
    call(dme.on_joined, 0, MP_CONNECTION, 0);

    for (int i = 0; i < c->room.count; i++) {
        if (c->room.member[i].session != c->session) {
            mp_dme_member(c->room.member[i].client, 0);
        }
    }

    mp_dme_host(mp_client_host(c));
    mp_client_relay(mp_net_client(), 0, RELAY_REPLAY, NULL, 0, NULL, 0);
}

/* The game leaves its room. The server's stays: the same players meet again in the next match, and
 * the port's screens leave it for good. */
static void leave_now(void) {
    if (dme.joined) {
        mp_objects_leave(mp_net_objects());
    }

    dme.joined = dme.joining = 0;
    dme.told = 0;
}

/* ---- The library ---- */

/* 0x0015DBB8, net_library_start: SCE-RT's libraries stay as they are. The game goes on to register
 * its messages and objects, which is all a match with no network needs. */
int func_0015DBB8(void) {
    leave_now();
    dme.connected = 0;
    mp_dme_handlers_reset();
    mp_netobj_reset_types();

    return 0;
}

int func_01E9DE38(gaddr config, gaddr result) {
    (void)config, (void)result;
    return DME_OK;
}

int func_01E9DF88(void) {
    leave_now();
    dme.connected = 0;

    return DME_OK;
}

int func_01E9E138(gaddr id_out, gaddr handler) {
    if (!id_out || !handler) {
        return DME_NO_POINTER;
    }

    if (dme.handlers >= MP_CHANNELS) {
        return DME_NO_CONNECTION;
    }

    GREF(int32_t, id_out) = dme.handlers;
    dme.handler[dme.handlers++] = handler;

    return DME_OK;
}

int func_01E9E580(gaddr text) {
    if (!text) {
        return DME_NO_POINTER;
    }

    GREF(uint8_t, text) = 0;

    return DME_OK;
}

/* ---- The connection ---- */

int func_01EA2750(gaddr request) {
    return request ? DME_OK : DME_NO_POINTER;
}

int func_01E9E360(gaddr request, gaddr result) {
    if (!request || !result) {
        return DME_NO_POINTER;
    }

    if (!in_room()) {
        return DME_NO_CONNECTION;
    }

    dme.connected = 1;
    GREF(int32_t, result + 8) = MP_CONNECTION;

    return DME_OK;
}

/* A session by broadcast on the local network, which only the disc's own LAN menu opens. */
int func_01E9E428(gaddr settings, gaddr result) {
    (void)settings, (void)result;
    return DME_NO_CONNECTION;
}

int func_01E9E6B0(gaddr out, int connection) {
    if (!out) {
        return DME_NO_POINTER;
    }

    if (connection != MP_CONNECTION || !dme.connected || !in_room()) {
        return DME_NO_CONNECTION;
    }

    GREF(int32_t, out) = STATUS_UP;

    return DME_OK;
}

int func_01E9E898(gaddr request) {
    (void)request;
    return DME_OK;
}

/* The game waits for its callback, and there is nothing to wait for. */
int func_01E9E8C8(gaddr request) {
    if (!request) {
        return DME_NO_POINTER;
    }

    const gaddr done = GREF(gaddr, request + 8);

    leave_now();
    dme.connected = 0;

    if (done) {
        GFN(void (*)(gaddr), done)(mp_net_words(0, 0, 0));
    }

    return DME_OK;
}

int func_01E9E3E0(gaddr options) {
    if (!options) {
        return DME_NO_POINTER;
    }

    memset(G(options), 0, 80);

    return DME_OK;
}

int func_01E9EB08(gaddr options, gaddr result) {
    (void)result;

    if (!options) {
        return DME_NO_POINTER;
    }

    if (!dme.connected || dme.joined || !in_room()) {
        return DME_NO_CONNECTION;
    }

    dme.on_joined = GREF(gaddr, options + 0x20);
    dme.on_member = GREF(gaddr, options + 0x28);
    dme.on_host = GREF(gaddr, options + 0x30);
    dme.joining = 1;

    return DME_OK;
}

int func_01E9E838(int connection) {
    (void)connection;
    leave_now();

    return DME_OK;
}

int func_01E9E5D0(gaddr out, int connection) {
    if (!out) {
        return DME_NO_POINTER;
    }

    if (connection != MP_CONNECTION || !in_room()) {
        return DME_NO_CONNECTION;
    }

    GREF(int32_t, out) = mp_client_index(mp_net_client());

    return DME_OK;
}

int func_01EC9730(gaddr out, int connection) {
    if (!out) {
        return DME_NO_POINTER;
    }

    if (connection != MP_CONNECTION || !in_room()) {
        return DME_NO_CONNECTION;
    }

    GREF(int32_t, out) = mp_client_host(mp_net_client());

    return DME_OK;
}

int func_01E9E798(void) {
    struct mp_client* c = mp_net_client();

    if (!c) {
        return DME_IDLE;
    }

    rac4_mp_pump();

    if (dme.joining) {
        join_now();
    }

    if (dme.joined) {
        mp_client_deliver(c);
    }

    /* A callback may have left the room. */
    if (dme.joined && c->room.in) {
        mp_objects_send(mp_net_objects());
        rac4_mp_pump();
    }

    return DME_OK;
}

/* ---- Messages ---- */

int func_01E9E198(int flags, int connection, int to, int group, int id, int size, gaddr body) {
    struct mp_client* c = mp_net_client();
    uint8_t bytes[MP_PACKET_MAX];

    if (!c || connection != MP_CONNECTION || !dme.joined) {
        return DME_NO_CONNECTION;
    }

    if (!body) {
        return DME_NO_POINTER;
    }

    if (group != MP_CLASS_GAME || size < 1 || size > (int)sizeof bytes) {
        return DME_NO_CONNECTION;
    }

    memcpy(bytes, G(body), (size_t)size);

    /* Only the slot and state are filled for a load report (seen in game code: level_main_loop).
     * Older receivers check both text fields for terminators even on this path. */
    if (id == CHANNEL_SLOT_UPDATE && size == kSlotBytes && bytes[kSlotState] == SLOT_LOADED) {
        memset(bytes + sizeof(int32_t), 0, (size_t)size - sizeof(int32_t));
        bytes[kSlotState] = SLOT_LOADED;
    }

    if (id == CHANNEL_PLAYER_STATE_STREAM) {
        openrac_net_playback_own_send(bytes, (size_t)size);
    }

    if (id == CHANNEL_KNOCKBACK && size == 16) {
        mp_push_whole(bytes);
    }

    /* A late console also needs the current scores. Ordinary broadcasts keep their disc format. */
    if (id == CHANNEL_MATCH_STATE) {
        /* State 1 is the running match (seen in game code: match_update). */
        if (to >= 0 && to < MP_ROOM_MAX && size == MATCH_STATE_BYTES
            && bytes[MATCH_STATE_KIND] == 1) {
            memcpy(bytes, kLiveScores, sizeof kLiveScores);
            mp_write_live_scores(bytes);
        }

        /* The receiver needs the extra rows before the first ten. */
        if (!send_rows(c, to)) {
            return DME_NO_CONNECTION;
        }
    }

    if (!mp_client_send(c, flags, to, id, bytes, (size_t)size)) {
        return DME_NO_CONNECTION;
    }

    rac4_mp_report_sent(flags, to, id, bytes, (size_t)size);

    return DME_OK;
}

int func_01E9E270(int flags, int connection, int to, int channel, int size, gaddr body) {
    return func_01E9E198(flags, connection, to, MP_CLASS_GAME, channel, size, body);
}

/* ---- Clocks and the rest ---- */

int func_01E9E630(gaddr out) {
    if (!out) {
        return DME_NO_POINTER;
    }

    GREF(int32_t, out) = (int32_t)openrac_net_ms();

    return DME_OK;
}

int func_01E9E668(int connection, gaddr out) {
    const struct mp_client* c = mp_net_client();

    if (!out) {
        return DME_NO_POINTER;
    }

    if (!c || connection != MP_CONNECTION) {
        return func_01E9E630(out);
    }

    GREF(int32_t, out) = (int32_t)mp_client_time(c);

    return DME_OK;
}

int func_01E9E060(gaddr out, int client) {
    (void)client;

    if (!out) {
        return DME_NO_POINTER;
    }

    GREF(int32_t, out) = 0;

    return DME_OK;
}

int func_01E9E0C0(int connection, int send_wait, int receive_wait) {
    (void)connection, (void)send_wait, (void)receive_wait;
    return DME_OK;
}

int func_01E9E7E8(gaddr out) {
    if (!out) {
        return DME_NO_POINTER;
    }

    memset(G(out), 0, 0x28);

    return DME_OK;
}

/* DME's voice stream. The port's voice is its own (voice.c). */
int func_01E9E918(int connection, gaddr options) {
    (void)connection, (void)options;
    return DME_OK;
}

int func_01E9E710(gaddr config) {
    if (!config) {
        return DME_NO_POINTER;
    }

    memset(G(config), 0, 0x70);

    return DME_OK;
}
