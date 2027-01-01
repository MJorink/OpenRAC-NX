/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A game server's notices, its own pages and texts, its lobby's password, the invitations between
 * its players and their times (openrac/mp_server.h). The packets are in the server's
 * docs/protocol.md and docs/lobby.md. */
#include "openrac/mp_server.h"

#include <stdio.h>
#include <string.h>

#include "mp_text.h"
#include "openrac/game_host.h"
#include "openrac/mp_front.h"
#include "openrac/mp_ui.h"
#include "openrac/net_wire.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof(a)[0]))
#define NOTICES 8
#define NOTICE_KINDS 4
#define ACTION "server:"
#define PEERS 64
#define INVITATIONS 16
#define INVITATION_S 60
#define ROOM_MOST 24
#define SLOWEST_MS 10000
#define UNKNOWN_MS 65535
#define POLICY 1 /* the version of the server's room rules */
#define GRANT_MS 8000
#define HOST_EVERY_MS 3000
#define HOST_OLD_MS 9000
#define LISTED_ADVERT 512
#define LISTED_RULES 15 /* a row's rules before the host's key */

typedef openrac_net_reader reader;
typedef struct openrac_server_frame frame;

static struct {
    const openrac_server_link* link;

    openrac_mp_ui* ui;
    int described;
    openrac_server_notice notices[NOTICES];
    int notice_count;
    unsigned notice_id;

    enum openrac_server_lock lock;

    openrac_server_peer peers[PEERS];
    int peer_count;
    openrac_server_invitation inbox[INVITATIONS];
    int64_t until[INVITATIONS];
    int inbox_count, invited;
    int64_t granting; /* a room was asked for, at this time */
    int granted;
    char code[8];
    int32_t revision;

    int32_t pinged[ROOM_MOST];
    int ping[ROOM_MOST], pings;

    struct {
        int32_t host;
        int64_t sent, next, last;
        int ms;
    } probe;
} server;

static void put_u8(frame* f, int v) {
    openrac_net_put_u8(f->bytes, &f->size, v);
}

static void put_i32(frame* f, int32_t v) {
    openrac_net_put_i32(f->bytes, &f->size, v);
}

static void put_i64(frame* f, uint64_t v) {
    put_i32(f, (int32_t)(v >> 32));
    put_i32(f, (int32_t)v);
}

const openrac_server_link* openrac_server_link_now(void) {
    return server.link != NULL && server.link->ready ? server.link : NULL;
}

static int send(int packet, const frame* f) {
    const openrac_server_link* link = openrac_server_link_now();

    return link != NULL && link->send(packet, f->bytes, f->size);
}

static int offers(int bits) {
    const openrac_server_link* link = openrac_server_link_now();

    return link != NULL && (link->offer & bits) == bits;
}

/* ---- Its texts, pages and notices ---- */

static void describe(const char* json, size_t size) {
    if (server.ui == NULL) {
        server.ui = openrac_mp_ui_create();
    }

    /* A description that is refused leaves the one before it. */
    if (server.ui != NULL && openrac_mp_ui_describe(server.ui, json, size)) {
        server.described = 1;
        openrac_front_describe(json, size);
    }
}

const char* openrac_server_news(int n) {
    const char* text = server.ui != NULL && server.described ? openrac_mp_ui_text(server.ui, n) : NULL;

    return text != NULL ? text : "";
}

int openrac_server_room_size(int most) {
    const int limit =
        server.ui != NULL && server.described ? openrac_mp_ui_max_players(server.ui, most) : most;

    return limit >= 2 && limit < most ? limit : most;
}

/* What follows a notice's text: its kind, then what the player may choose. Anything wrong in it
 * leaves the text alone. */
static int read_trailer(reader r, int* kind, char out[32]) {
    char action[40];

    *kind = openrac_net_read_u8(&r);

    if (*kind >= NOTICE_KINDS || !openrac_net_read_field(&r, action, sizeof action) || r.n) {
        return 0;
    }

    const char* name = action + (sizeof ACTION - 1);

    if (!action[0]) {
        out[0] = 0;
        return 1;
    }

    if (strncmp(action, ACTION, sizeof ACTION - 1) != 0 || !name[0] || strlen(name) > 31
        || strspn(name, "abcdefghijklmnopqrstuvwxyz0123456789_") != strlen(name)) {
        return 0;
    }

    snprintf(out, 32, "%s", name);

    return 1;
}

static void read_notice(reader r) {
    openrac_server_notice next = {0};

    openrac_net_read_text(&r, next.text, sizeof next.text);

    if (!next.text[0]) {
        return;
    }

    if (r.n && offers(OFFER_NOTICES) && !read_trailer(r, &next.kind, next.action)) {
        next.kind = 0;
        next.action[0] = 0;
    }

    next.id = ++server.notice_id;

    if (server.notice_count == NOTICES) {
        openrac_server_drop_notice(server.notices[0].id);
    }

    server.notices[server.notice_count++] = next;
}

const openrac_server_notice* openrac_server_first_notice(void) {
    return server.notice_count > 0 ? &server.notices[0] : NULL;
}

void openrac_server_drop_notice(unsigned id) {
    for (int i = 0; i < server.notice_count; i++) {
        if (server.notices[i].id == id) {
            server.notice_count--;
            memmove(
                &server.notices[i],
                &server.notices[i + 1],
                (size_t)(server.notice_count - i) * sizeof server.notices[0]
            );
            return;
        }
    }
}

int openrac_server_action(const char* name, int value, const char* text) {
    frame f = {.size = 0};

    put_u8(&f, UI_ACTION);
    openrac_net_put_text(f.bytes, &f.size, name);
    put_i32(&f, value);

    /* Only a page of the third schema asks for a text, and only its server reads one. */
    if (text != NULL && text[0] != 0) {
        openrac_net_put_text(f.bytes, &f.size, text);
    }

    return send(PACKET_UI, &f);
}

static void ui_packet(reader r) {
    const int operation = r.n ? openrac_net_read_u8(&r) : -1;

    if (operation == UI_NOTICE) {
        read_notice(r);
    } else if (operation == UI_DESCRIPTION && r.n > 4) {
        openrac_net_read_i32(&r); /* its revision */
        describe((const char*)r.p, r.n);
    }
}

/* ---- The lobby's password ---- */

enum openrac_server_lock openrac_server_locked(void) {
    return openrac_server_link_now() != NULL ? server.lock : OPENRAC_LOCK_OPEN;
}

int openrac_server_unlock(const char* password) {
    const openrac_server_link* link = openrac_server_link_now();
    frame f = {.size = 0};

    if (link == NULL || !link->secure || strlen(password) > 32 || !password[0]
        || (server.lock != OPENRAC_LOCK_ASKS && server.lock != OPENRAC_LOCK_WRONG)) {
        return 0;
    }

    put_u8(&f, PARTY_CHANNEL2);
    put_u8(&f, POLICY);
    openrac_net_put_text(f.bytes, &f.size, password);

    if (!send(PACKET_PARTY, &f)) {
        return 0;
    }

    server.lock = OPENRAC_LOCK_WAITS;

    return 1;
}

static void read_unlock(reader r) {
    if (r.n != 1 || server.lock != OPENRAC_LOCK_WAITS) {
        return;
    }

    /* 0, or an error's number and one more. */
    server.lock = r.p[0] == 0                        ? OPENRAC_LOCK_OPEN
                  : r.p[0] - 1 == ERROR_ROOM_PASSWORD ? OPENRAC_LOCK_WRONG
                                                      : OPENRAC_LOCK_REFUSED;
}

/* ---- Players and invitations ---- */

static void ask_page(int32_t after) {
    frame f = {.size = 0};

    put_u8(&f, 4);
    put_i32(&f, after);
    put_u8(&f, server.link->locals);
    send(PACKET_INVITE, &f);
}

int openrac_server_ask_peers(void) {
    if (!offers(OFFER_INVITES)) {
        return 0;
    }

    ask_page(0);

    return 1;
}

const openrac_server_peer* openrac_server_peers(int* count) {
    *count = server.peer_count;
    return server.peers;
}

static int read_peer(reader* r, openrac_server_peer* out) {
    char name[129], clean[129];

    out->session = r->n >= 4 ? openrac_net_read_i32(r) : 0;

    if (out->session <= 0 || !openrac_net_read_field(r, name, sizeof name) || r->n < 8
        || !mp_text_clean(
            clean, (const uint8_t*)name, strlen(name), openrac_game_option("game_chat_filter", 1)
        )) {
        return 0;
    }

    mp_text_label(out->name, sizeof out->name, clean);
    out->account = openrac_net_read_u64(r);

    return 1;
}

static int is_code(const char* code) {
    return strlen(code) == 6 && strspn(code, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") == 6;
}

/* Everybody here, up to a page: a friend past it is found by the launcher's list. */
static void read_page(reader r) {
    openrac_server_peer page[PEERS] = {0};

    if (r.n < 2) {
        return;
    }

    const int more = openrac_net_read_u8(&r);
    const int count = openrac_net_read_u8(&r);

    if (more > 1 || count > PEERS) {
        return;
    }

    for (int i = 0; i < count; i++) {
        openrac_server_peer* peer = &page[i];

        if (!read_peer(&r, peer) || !openrac_net_read_field(&r, peer->key, sizeof peer->key)
            || !openrac_net_read_field(&r, peer->game, sizeof peer->game)
            || (peer->key[0] && strspn(peer->key, "0123456789abcdef") != 64)
            || (peer->game[0] && !is_code(peer->game))) {
            return;
        }
    }

    if (r.n) {
        return;
    }

    memcpy(server.peers, page, sizeof page);
    server.peer_count = count;
}

int openrac_server_invite(int32_t session) {
    const openrac_server_link* link = openrac_server_link_now();
    frame f = {.size = 0};

    if (!offers(OFFER_INVITES) || !link->in_room || session <= 0 || session == link->session
        || openrac_staff_blocked(session)) {
        return 0;
    }

    server.invited = 0;
    put_u8(&f, 0);
    put_i32(&f, session);

    return send(PACKET_INVITE, &f);
}

int openrac_server_invited(void) {
    const int answer = server.invited;

    server.invited = 0;

    return answer;
}

static void forget_invitation(uint64_t id) {
    const int64_t now = openrac_net_ms();
    int kept = 0;

    for (int i = 0; i < server.inbox_count; i++) {
        openrac_server_invitation note = server.inbox[i];

        if (note.id == id || now >= server.until[i]
            || openrac_staff_blocked(note.from.session)) {
            continue;
        }

        note.seconds_left = (int)((server.until[i] - now + 999) / 1000);
        server.until[kept] = server.until[i];
        server.inbox[kept++] = note;
    }

    server.inbox_count = kept;
}

const openrac_server_invitation* openrac_server_invitations(int* count) {
    forget_invitation(0);
    *count = server.inbox_count;

    return server.inbox;
}

static void read_invitation(reader r) {
    openrac_server_invitation note = {0};

    if (r.n < 9) {
        return;
    }

    note.id = openrac_net_read_u64(&r);
    note.seconds_left = openrac_net_read_u8(&r);

    if (!note.id || !note.seconds_left || note.seconds_left > INVITATION_S
        || !read_peer(&r, &note.from) || r.n < 4) {
        return;
    }

    note.players = openrac_net_read_u8(&r);
    note.capacity = openrac_net_read_u8(&r);
    note.advert_size = (size_t)openrac_net_read_u16(&r);

    if (!note.players || note.players > note.capacity || note.capacity > ROOM_MOST
        || note.advert_size != r.n || r.n > sizeof note.advert) {
        return;
    }

    memcpy(note.advert, r.p, r.n);
    /* The same one again, or no place for it. */
    forget_invitation(note.id);

    if (server.inbox_count < INVITATIONS) {
        server.until[server.inbox_count] = openrac_net_ms() + note.seconds_left * 1000;
        server.inbox[server.inbox_count++] = note;
    }
}

static void begin_grant(void) {
    server.granting = openrac_net_ms();
    server.granted = 0;
}

int openrac_server_answer(uint64_t id, int accept) {
    const openrac_server_link* link = openrac_server_link_now();
    frame f = {.size = 0};
    int known = 0;

    forget_invitation(0);

    for (int i = 0; i < server.inbox_count; i++) {
        known |= server.inbox[i].id == id;
    }

    if (!known || !offers(OFFER_INVITES) || (accept && link->in_room)) {
        return 0;
    }

    forget_invitation(id);
    put_u8(&f, accept ? 1 : 2);
    put_i64(&f, id);

    if (accept) {
        put_u8(&f, link->locals);
        begin_grant();
    }

    return send(PACKET_INVITE, &f);
}

int openrac_server_follow(int32_t session) {
    const openrac_server_link* link = openrac_server_link_now();
    frame f = {.size = 0};

    if (!offers(OFFER_INVITES) || link->in_room || session <= 0) {
        return 0;
    }

    put_u8(&f, 3);
    put_i32(&f, session);
    put_u8(&f, link->locals);
    begin_grant();

    return send(PACKET_INVITE, &f);
}

/* One row of the game list, about the room this player may enter: its code, its host, how full it
 * is, its advert, then its rules, which begin with their revision. */
static void read_grant(reader r) {
    char code[8], host[129], about[129];

    if (!server.granting || !openrac_net_read_field(&r, code, sizeof code) || !is_code(code)
        || !openrac_net_read_field(&r, host, sizeof host) || r.n < 2) {
        return;
    }

    r.p += 2;
    r.n -= 2;

    if (!openrac_net_read_field(&r, about, sizeof about) || r.n < 2) {
        return;
    }

    const size_t advert = (size_t)openrac_net_read_u16(&r);

    if (advert > LISTED_ADVERT || r.n < advert + LISTED_RULES) {
        return;
    }

    r.p += advert;
    r.n -= advert;
    server.revision = openrac_net_read_i32(&r);
    memcpy(server.code, code, sizeof server.code);
    server.granted = 1;
}

int openrac_server_granting(void) {
    if (server.granting && openrac_net_ms() - server.granting > GRANT_MS) {
        server.granting = 0;
    }

    return server.granting != 0;
}

const char* openrac_server_granted(int32_t* revision) {
    if (!server.granting || !server.granted) {
        return NULL;
    }

    server.granting = server.granted = 0;
    *revision = server.revision;

    return server.code;
}

static void invite_packet(reader r) {
    const int operation = r.n ? openrac_net_read_u8(&r) : -1;

    switch (operation) {
        case 0:
            read_invitation(r);
            break;
        case 1:
            if (r.n == 8) {
                forget_invitation(openrac_net_read_u64(&r));
            }

            break;
        case 2:
            if (r.n == 1) {
                server.invited = r.p[0] ? -1 : 1;
            }

            break;
        case 3:
            read_page(r);
            break;
        case 4:
            read_grant(r);
            break;
        default:
            break;
    }
}

/* ---- Times ---- */

/* What follows a TIME in a room: everybody's round trip, as the server measured it. */
static void read_pings(reader r) {
    int32_t sessions[ROOM_MOST];
    int times[ROOM_MOST];
    const int count = r.n ? openrac_net_read_u8(&r) : 0;

    if (count > ROOM_MOST || r.n != 6u * (unsigned)count) {
        return;
    }

    for (int i = 0; i < count; i++) {
        sessions[i] = openrac_net_read_i32(&r);

        const int ms = openrac_net_read_u16(&r);

        if (sessions[i] <= 0 || (ms > SLOWEST_MS && ms != UNKNOWN_MS)) {
            return;
        }

        times[i] = ms == UNKNOWN_MS ? -1 : ms;
    }

    memcpy(server.pinged, sessions, (size_t)count * sizeof sessions[0]);
    memcpy(server.ping, times, (size_t)count * sizeof times[0]);
    server.pings = count;

    /* The scoreboards read it from the roster. */
    for (int i = 0; i < openrac_online.count && i < COUNT(openrac_online.members); i++) {
        openrac_online.members[i].ping_ms_plus_one =
            openrac_server_ping(openrac_online.members[i].session) + 1;
    }
}

int openrac_server_ping(int32_t session) {
    for (int i = 0; i < server.pings; i++) {
        if (server.pinged[i] == session) {
            return server.ping[i];
        }
    }

    return -1;
}

/* A round trip to the host passes the same two links as the game's own messages. */
static void probe_host(void) {
    const openrac_server_link* link = openrac_server_link_now();
    const int64_t now = openrac_net_ms();
    frame f = {.size = 0};

    if (link == NULL || !link->in_room || link->host != server.probe.host) {
        memset(&server.probe, 0, sizeof server.probe);
    }

    if (!offers(OFFER_ROOMS) || !link->in_room || link->host <= 0 || link->host == link->session
        || now < server.probe.next) {
        return;
    }

    server.probe.host = link->host;
    server.probe.sent = now;
    server.probe.next = now + HOST_EVERY_MS;
    put_u8(&f, 2);
    put_i64(&f, (uint64_t)now);
    send(PACKET_ROOMS, &f);
}

/* Returns 0 for the packets of the chat rooms, which are not this file's. */
static int rooms_packet(reader r) {
    const openrac_server_link* link = openrac_server_link_now();
    const int operation = r.n ? r.p[0] : -1;

    if (operation != 4 && operation != 5) {
        return 0;
    }

    if (link == NULL || !link->in_room || r.n != 13) {
        return 1;
    }

    openrac_net_read_u8(&r);

    const int32_t session = openrac_net_read_i32(&r);

    if (operation == 4 && link->host == link->session && session != link->session) {
        /* Somebody asks this host: the answer goes back to him. */
        frame f = {.size = 0};

        put_u8(&f, 3);
        put_i32(&f, session);
        openrac_net_put_bytes(f.bytes, &f.size, r.p, 8);
        send(PACKET_ROOMS, &f);
    } else if (operation == 5 && session == server.probe.host && server.probe.sent) {
        const int64_t now = openrac_net_ms();

        if (openrac_net_read_u64(&r) == (uint64_t)server.probe.sent) {
            server.probe.ms = (int)(now - server.probe.sent);
            server.probe.last = now;
            server.probe.sent = 0;
        }
    }

    return 1;
}

int openrac_server_host_ping(void) {
    const openrac_server_link* link = openrac_server_link_now();

    if (link == NULL || !link->in_room) {
        return -1;
    }

    if (link->host == link->session) {
        return 0;
    }

    return server.probe.last && server.probe.host == link->host
                   && openrac_net_ms() - server.probe.last < HOST_OLD_MS
               ? server.probe.ms
               : -1;
}

/* ---- The link ---- */

int32_t openrac_server_extensions(void) {
    return EXT_FILTERS | EXT_NOTICES | EXT_ROOMS | EXT_ADMIN | EXT_INVITES | EXT_MODERATOR
           | EXT_QUICK_MATCH | EXT_SCORE_PING;
}

void openrac_server_use(const openrac_server_link* link) {
    server.link = link;
}

void openrac_server_opened(void) {
    const openrac_server_link* link = server.link;
    const unsigned id = server.notice_id;

    openrac_mp_ui_destroy(server.ui);
    memset(&server, 0, sizeof server);
    server.link = link;
    server.notice_id = id;
    openrac_front_describe(NULL, 0);
    openrac_staff_opened();
}

void openrac_server_ready(void) {
    const openrac_server_link* link = openrac_server_link_now();
    frame f = {.size = 0};

    if (link == NULL) {
        return;
    }

    server.lock = link->offer & OFFER_LOCKED ? OPENRAC_LOCK_ASKS : OPENRAC_LOCK_OPEN;

    if (link->features & FEATURE_UI) {
        put_u8(&f, UI_GET);
        openrac_net_put_text(f.bytes, &f.size, link->family);
        put_u8(&f, UI_SCHEMA);
        send(PACKET_UI, &f);
    }
}

void openrac_server_tick(void) {
    probe_host();

    if (server.pings && (openrac_server_link_now() == NULL || !server.link->in_room)) {
        server.pings = 0;
    }
}

int openrac_server_packet(int packet, reader body) {
    switch (packet) {
        case PACKET_UI:
            ui_packet(body);
            return 1;
        case PACKET_INVITE:
            invite_packet(body);
            return 1;
        case PACKET_TIME:
            read_pings(body);
            return 1;
        case PACKET_ROOMS:
            return rooms_packet(body);
        case PACKET_PARTY:
            if (body.n && body.p[0] == PARTY_CHANNEL2) {
                read_unlock((reader){body.p + 1, body.n - 1});
                return 1;
            }

            return openrac_staff_packet(packet, body);
        default:
            return openrac_staff_packet(packet, body);
    }
}
