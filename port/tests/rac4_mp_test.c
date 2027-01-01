/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's online play without a disc or a network: the checks of every message, and consoles
 * that log in, list, host, join, share net objects, play, lose their link and change host against a
 * small server in memory, whose links are slow, cut frames into pieces and drop movement. */
#undef NDEBUG
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The test's clock stands in for the host's: every wait passes at once. */
#include "openrac/net_frame.h"
static int64_t now_ms = 1000;
#define openrac_net_ms() now_ms
#include "../game/rac4-ntsc/host/mp_client.c"
#include "../game/rac4-ntsc/host/mp_ids.h"
#include "../game/rac4-ntsc/host/mp_objects.c"
#undef openrac_net_ms
#include "coop_room.h"
#include "openrac/game_host.h"
#include "openrac/net_timeline.h"

/* The test's own chance: rand() gives other numbers on every system. */
static uint64_t dice;

static void seed_dice(unsigned seed) {
    dice = seed;
}

static int roll(void) {
    dice += 0x9E3779B97F4A7C15u;

    uint64_t x = dice;

    x = (x ^ x >> 30) * 0xBF58476D1CE4E5B9u;
    x = (x ^ x >> 27) * 0x94D049BB133111EBu;

    return (int)(x >> 33);
}

uint8_t* openrac_guest_base; /* claims are checked here, never done */

#define CONSOLES 3
#define LATENCY 180

/* ---- The server ---- */

struct piece {
    struct piece* next;
    int64_t due;
    size_t size, at;
    uint8_t bytes[];
};

struct pipe {
    struct piece *first, *last;
};

struct openrac_transport {
    int open, broken, resumed;
    int connecting; /* DNS or TCP still pending. */
    int32_t session;
    struct pipe up, down;
    uint8_t in[MP_FRAME_MAX * 4];
    size_t in_len;
    char name[33];
};

static struct {
    struct openrac_transport links[16];
    int count, down; /* `down`: takes no connection */
    int connecting;
    int32_t next_session, host, epoch;
    int in_room, members, capacity;
    int changing; /* joins refused as the room changed just then */
    int campaigns, campaign; /* it knows rooms for the campaign; this one is */

    struct {
        int32_t session;
        int link, seat;
        char name[33];
    } member[MP_ROOM_MAX];

    uint8_t advert[512];
    size_t advert_size;
    int relayed, thinned, resumes;
    int32_t extensions; /* of the last HELLO */

    /* Secure datagrams: each may be lost, and each end repeats what is not confirmed. */
    int samples; /* it offers them */
    int compact; /* and their short form */
    uint32_t wanted[16];
    size_t up_bytes, down_bytes;
    uint32_t generation;
    int loss, udp_down, lost, bundles; /* percent; no datagram passes */

    struct {
        struct pipe down;
        uint32_t high; /* of this link's samples */
        struct openrac_net_repeat repeat;
    } udp[16];

    uint32_t counted[8], sent[8]; /* relays from and to a session, for its resume */

    struct {
        int32_t to;
        uint32_t number;
        size_t size;
        uint8_t bytes[4352];
    } kept[256];

    int keeps;
    int asked, answered; /* the round trips it measures */
} server;

static void pipe_put(struct pipe* p, const uint8_t* bytes, size_t size) {
    struct piece* piece = malloc(sizeof *piece + size);

    *piece = (struct piece){.due = now_ms + LATENCY / 2, .size = size};
    memcpy(piece->bytes, bytes, size);
    *(p->last ? &p->last->next : &p->first) = piece;
    p->last = piece;
}

/* At most `size` bytes that are due, in pieces of seven or 900 bytes to cut frames anywhere. */
static size_t pipe_take(struct pipe* p, uint8_t* out, size_t size) {
    struct piece* piece = p->first;
    static unsigned turn;

    if (!piece || piece->due > now_ms) {
        return 0;
    }

    size_t n = piece->size - piece->at;
    const size_t cut = turn++ % 3 ? 900 : 7;

    n = n < size ? n : size;
    n = n < cut ? n : cut;
    memcpy(out, piece->bytes + piece->at, n);
    piece->at += n;

    if (piece->at == piece->size) {
        p->first = piece->next;
        p->last = p->first ? p->last : NULL;
        free(piece);
    }

    return n;
}

/* An attempt can stay pending over many pumps. */
openrac_transport* openrac_transport_start(
    const char* host, const char* port, int wait, const char* plain, openrac_ticket** ticket
) {
    (void)wait, (void)plain, (void)ticket;
    assert(!strcmp(host, "play.example") && !strcmp(port, "7200"));

    if (server.down) {
        return NULL;
    }

    struct openrac_transport* t = &server.links[server.count++];

    memset(t, 0, sizeof *t);
    t->open = 1;
    t->connecting = server.connecting;

    return t;
}

/* Move only bytes the simulated socket can accept this frame. */
int openrac_transport_write(openrac_transport* t, const uint8_t* data, size_t size) {
    /* The greeting stays queued until the socket is ready. */
    if (t->connecting) {
        return -1;
    }

    if (t->broken) {
        return 0;
    }

    /* The socket takes part of a large batch. */
    size = size > 700 ? 700 : size;
    pipe_put(&t->up, data, size);
    return (int)size;
}

int openrac_transport_read(openrac_transport* t, uint8_t* data, size_t size) {
    const size_t n = pipe_take(&t->down, data, size);

    return n ? (int)n : t->broken ? 0 : -1;
}

static const char key[] = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
static char expected[65];
static const char rules[] = "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff";

void openrac_transport_close(openrac_transport* t) {
    t->open = 0;
}

void openrac_transport_forget(openrac_ticket** ticket) {
    *ticket = NULL;
}

void openrac_transport_expect_key(openrac_transport* t, const char* k) {
    (void)t;
    snprintf(expected, sizeof expected, "%s", k);
}

const char* openrac_transport_peer_key(const openrac_transport* t) {
    (void)t;
    return key;
}

/* The heartbeat starts only on a negotiated stream. */
const char* openrac_transport_protocol(const openrac_transport* t) {
    /* Pending connections cannot be used for keep-alives. */
    return t->connecting ? NULL : "TLS";
}

int openrac_transport_secure(const openrac_transport* t) {
    (void)t;
    return 1;
}

const char* openrac_env_string(const char* name) {
    (void)name;
    return NULL;
}

const char* openrac_build_commit(void) {
    return "test";
}

struct openrac_online_mod openrac_game_online_mod(unsigned index) {
    (void)index;
    return (struct openrac_online_mod){0};
}

int openrac_player_signed(void) {
    return 0;
}

enum openrac_login_result openrac_player_answer(
    int hub, const char* challenge, size_t length, char* answer, size_t capacity
) {
    assert(!hub && length == 5 && !memcmp(challenge, "prove", 5));
    snprintf(answer, capacity, "proof");
    return OPENRAC_LOGIN_PLAYER;
}

static uint8_t frame[MP_FRAME_MAX];
static size_t frame_len;

static void s_begin(int packet) {
    frame_len = 4;
    openrac_net_put_u8(frame, &frame_len, packet);
}

static void s_u8(int v) {
    openrac_net_put_u8(frame, &frame_len, v);
}

static void s_i32(int32_t v) {
    openrac_net_put_i32(frame, &frame_len, v);
}

static void s_text(const char* s) {
    openrac_net_put_text(frame, &frame_len, s);
}

static void s_bytes(const void* p, size_t n) {
    openrac_net_put_bytes(frame, &frame_len, p, n);
}

static void s_send(int link) {
    openrac_net_put_length(frame, 0, frame_len);

    if (!server.links[link].broken) {
        pipe_put(&server.links[link].down, frame, frame_len);
    }
}

static void s_room(void) {
    for (int i = 0; i < server.members; i++) {
        s_send(server.member[i].link);
    }
}

static void s_state(int link) {
    if (!server.samples) {
        return;
    }

    static const uint8_t keys[72];

    s_begin(PACKET_SECURE_UDP);
    s_u8(1);
    s_i32(
        EXT_SECURE_UDP | EXT_RELAY_STATE | EXT_STATE_REPEAT
        | (server.compact ? EXT_STATE_COMPACT : 0) | (server.campaigns ? EXT_CAMPAIGN : 0)
    );
    s_i32(server.links[link].session), s_bytes(keys, sizeof keys);
    s_send(link);
    s_begin(PACKET_STATE_GENERATION), s_i32((int32_t)server.generation), s_send(link);
}

static void s_generation(uint32_t generation) {
    server.generation = generation;

    /* A sender's numbers begin again. */
    for (int i = 0; i < 16; i++) {
        server.udp[i].high = 0;
    }

    s_begin(PACKET_STATE_GENERATION), s_i32((int32_t)generation);
    s_room();
}

static void s_offer(int link) {
    s_begin(PACKET_UDP);
    s_i32(0), s_i32(0), s_i32(7200);
    s_u8(FEATURE_KEYS | FEATURE_KICK);
    s_bytes("TOKEN123", 8);

    if (server.samples && server.links[link].resumed) {
        s_text(rules);
        s_i32((int32_t)server.counted[server.links[link].session]);
    } else if (server.samples) {
        s_text(rules);
    }

    s_u8(OFFER_CHAT | (server.samples ? OFFER_FILTERS : 0) | OFFER_ROOMS | OFFER_RECONNECT);
    s_send(link);
}

static void s_info(int link) {
    s_begin(PACKET_PARTY);
    s_u8(PARTY_INFO), s_text("ABCD"), s_i32(server.host), s_u8(server.members);

    for (int i = 0; i < server.members; i++) {
        s_i32(server.member[i].session), s_text(server.member[i].name);
    }

    s_text(""), s_i32(server.epoch), s_u8(0);
    s_send(link);
}

static void s_slots(void) {
    s_begin(PACKET_PARTY);
    s_u8(PARTY_SLOTS), s_u8(server.members);

    for (int i = 0; i < server.members; i++) {
        s_i32(server.member[i].session), s_u8(server.member[i].seat);
    }

    s_u8(server.capacity);

    if (server.campaigns) {
        s_u8(server.campaign);
    }

    s_room();
}

static void s_enter(int link) {
    int seat = 0;

    for (int i = 0; i < server.members; i++) {
        if (server.member[i].seat == seat) {
            seat++;
            i = -1;
        }
    }

    server.member[server.members].session = server.links[link].session;
    server.member[server.members].link = link;
    server.member[server.members].seat = seat;
    memcpy(server.member[server.members++].name, server.links[link].name, 33);
}

static void s_drop(int32_t session) {
    for (int i = 0; i < server.members; i++) {
        if (server.member[i].session == session) {
            server.members--;
            memmove(
                &server.member[i],
                &server.member[i + 1],
                (size_t)(server.members - i) * sizeof server.member[0]
            );
            break;
        }
    }

    if (session == server.host && server.members) {
        server.host = server.member[0].session;
        s_begin(PACKET_PARTY);
        s_u8(PARTY_HOST_CHANGED), s_i32(server.host), s_i32(++server.epoch);
        s_room();
    }

    s_begin(PACKET_PARTY);
    s_u8(PARTY_LEFT), s_i32(session);
    s_room();
}

/* Keeps the relay in `frame` for a member whose link may be broken. */
static void s_keep(int32_t session) {
    if (!server.samples) {
        return;
    }

    server.sent[session]++;

    /* Of no use to a member who comes back. */
    if (frame[9] == RELAY_TYPED && frame[12] < 32 && (MOMENTARY >> frame[12] & 1)) {
        return;
    }

    assert(server.keeps < 256 && frame_len <= sizeof server.kept[0].bytes);
    server.kept[server.keeps].to = session;
    server.kept[server.keeps].number = server.sent[session];
    server.kept[server.keeps].size = frame_len;
    memcpy(server.kept[server.keeps++].bytes, frame, frame_len);
}

static int s_seat(int32_t session) {
    for (int i = 0; i < server.members; i++) {
        if (server.member[i].session == session) {
            return server.member[i].seat;
        }
    }

    return -1;
}

/* Writes a bundle of the older form in the short one, by the text of MP_PROTOCOL.md alone. */
static size_t s_shorten(uint8_t* body, size_t size) {
    uint8_t out[OPENRAC_NET_STATE_BODY] = {0, 0, 0, 0, 0x82, body[12], 1, body[15], body[16]};
    size_t n = 9;

    assert(body[4] == 1); /* its one ack: source 0, generation, sequence */

    for (size_t at = 5 + 12; at < size;) {
        const size_t length = (size_t)body[at] << 8 | body[at + 1];
        const uint8_t* p = body + at + 2;
        openrac_net_reader source = {p + 8, 4};

        out[n++] = (uint8_t)((length - 10) >> 8);
        out[n++] = (uint8_t)(length - 10);
        out[n++] = (uint8_t)s_seat(openrac_net_read_i32(&source));
        out[n++] = p[3];
        out[n++] = p[6];
        out[n++] = p[7];
        out[n++] = p[13];
        memcpy(out + n, p + 15, length - 15);
        n += length - 15;
        at += 2 + length;
    }

    memcpy(body, out, n);

    return n;
}

/* A sample of a console: the others get it with its source, in a bundle of their own. */
static void s_sample(int link, const uint8_t* sample, size_t size) {
    const struct openrac_transport* t = &server.links[link];
    openrac_net_reader r = {sample, size};
    const uint32_t generation = (uint32_t)openrac_net_read_i32(&r);
    const uint32_t sequence = (uint32_t)openrac_net_read_i32(&r);

    if (generation != server.generation || (int32_t)(sequence - server.udp[link].high) <= 0) {
        return;
    }

    server.udp[link].high = sequence;

    for (int i = 0; i < server.members; i++) {
        const int to = server.member[i].link;

        if (server.member[i].session == t->session || server.links[to].broken) {
            continue;
        }

        uint8_t body[OPENRAC_NET_STATE_BODY], out[OPENRAC_NET_SAMPLE];
        size_t at = 8;

        memcpy(out, sample, size);
        openrac_net_put_i32(out, &at, t->session);
        openrac_net_repeat_add(&server.udp[to].repeat, out, size, now_ms);

        if (server.udp_down) {
            s_begin(PACKET_RELAY_STATE), s_bytes(out, size), s_send(to);
            continue;
        }

        const struct openrac_net_ack ack = {0, server.generation, server.udp[to].high};
        size_t n =
            openrac_net_repeat_pack(&server.udp[to].repeat, &ack, 1, body, sizeof body, now_ms);

        n = server.compact ? s_shorten(body, n) : n;
        server.down_bytes += n;

        if (!server.udp_down && roll() % 100 >= server.loss) {
            pipe_put(&server.udp[to].down, body, n);
        } else {
            server.lost++;
        }
    }
}

static int32_t s_word(const uint8_t* p) {
    openrac_net_reader r = {p, 4};

    return openrac_net_read_i32(&r);
}

static void s_short_datagram(int link, const uint8_t* body, size_t size) {
    size_t at = 14;
    int samples = 0;

    assert(size > at && !s_word(body) && body[4] == 0x81);
    server.bundles++;
    server.wanted[link] = (uint32_t)s_word(body + 6);

    for (int i = 0, acked = s_word(body + 10); i < 24; i++) {
        if (acked >> i & 1) {
            assert(s_seat(server.links[link].session) != i && at + 2 <= size);
            at += 2;
        }
    }

    while (at < size) {
        const size_t length = (size_t)body[at] << 8 | body[at + 1];
        const uint8_t* p = body + at + 2;
        const uint32_t high = server.udp[link].high;
        uint8_t full[OPENRAC_NET_SAMPLE] = {0};
        size_t n = 0;
        int32_t target = 0;

        assert(length > 6 && at + 2 + length <= size);

        for (int i = 0; i < server.members; i++) {
            target = server.member[i].seat == p[0] ? server.member[i].session : target;
        }

        assert((p[0] == 0xFF) == !target);
        openrac_net_put_i32(full, &n, (int32_t)((server.generation & ~0xFFu) | p[1]));
        openrac_net_put_i32(
            full,
            &n,
            (int32_t)(high + (uint32_t)(int16_t)((p[2] << 8 | p[3]) - (int)(high & 0xFFFF)))
        );
        openrac_net_put_i32(full, &n, target);
        full[n++] = RELAY_TYPED;
        full[n++] = p[4];
        full[n++] = MP_CLASS_GAME;
        memcpy(full + n, p + 5, length - 5);
        s_sample(link, full, n + length - 5);
        at += 2 + length;
        samples++;
    }

    assert(samples);
}

/* A console's datagram arrives at once: only the way down is slow here. */
static int s_datagram(int link, const uint8_t* body, size_t size) {
    server.up_bytes += size;

    if (server.compact) {
        s_short_datagram(link, body, size);
        return 1;
    }

    struct openrac_net_repeat acks = {0};
    size_t at = openrac_net_bundle_open(&acks, body, size, now_ms);
    const uint8_t* sample;
    size_t n;

    assert(at && !acks.ack_sequence);
    server.bundles++;

    while ((n = openrac_net_bundle_next(body, size, &at, &sample))) {
        s_sample(link, sample, n);
    }

    return 1;
}

static void s_join(int link) {
    const struct openrac_transport* t = &server.links[link];

    for (int i = 0; i < server.members; i++) {
        s_begin(PACKET_PARTY), s_u8(PARTY_JOINED), s_i32(t->session), s_text(t->name);
        s_send(server.member[i].link);
    }

    s_enter(link), s_info(link), s_slots();
}

/* What CREATE2 and JOIN2 begin with. */
/* Returns whether they name the campaign. */
static int s_policy(openrac_net_reader* r) {
    char family[32];

    assert(openrac_net_read_u8(r) == 1);
    assert(openrac_net_read_field(r, family, sizeof family));
    assert(!strcmp(family, MP_FAMILY) || (server.campaigns && !strcmp(family, MP_COOP_FAMILY)));
    assert(openrac_net_read_u8(r) == 1 || strcmp(family, MP_COOP_FAMILY) != 0);

    return strcmp(family, MP_COOP_FAMILY) == 0;
}

/* Answers a client frame on the test server. */
static void s_frame(int link, int packet, openrac_net_reader r) {
    struct openrac_transport* t = &server.links[link];
    char text[64];

    if (packet == PACKET_HELLO) {
        assert(openrac_net_read_field(&r, text, sizeof text) && !strcmp(text, MP_VERSION));
        assert(openrac_net_read_field(&r, t->name, sizeof t->name));
        t->session = ++server.next_session;
        r.p += r.n - 4, r.n = 4;
        server.extensions = openrac_net_read_i32(&r);
        s_begin(PACKET_HELLO), s_i32(t->session);

        if (server.extensions & EXT_ADMIN) {
            s_u8(1), s_bytes("\0\2\0\3", 4);
        }

        s_send(link);
        s_offer(link);
    } else if (packet == PACKET_ACCOUNT) {
        const int op = openrac_net_read_u8(&r);

        s_begin(PACKET_ACCOUNT);

        if (op == ACCOUNT_BEGIN) {
            s_u8(ACCOUNT_CHALLENGE), s_text("prove");
        } else {
            assert(op == ACCOUNT_PROOF);

            /* One account has only lower-case letters on the server. */
            const char* name = !strcmp(t->name, "Keros") ? "keros" : t->name;

            s_u8(ACCOUNT_LOGGED_IN), s_i32(0), s_i32(100 + t->session), s_text(name);
            s_text(""), s_u8(0);
        }

        s_send(link);

        if (op != ACCOUNT_BEGIN) {
            s_state(link);
        }
    } else if (packet == PACKET_TIME && r.n == 8) {
        s_begin(PACKET_TIME), s_bytes(r.p, 8);
        s_i32((int32_t)((now_ms + 50000) >> 32)), s_i32((int32_t)(now_ms + 50000));

        /* The server's own question, and the pings of others, which are for somebody else. */
        if (server.samples) {
            s_bytes("QUESTION", 8), s_bytes("pings", 5);
            server.asked++;
        }

        s_send(link);
    } else if (packet == PACKET_TIME) {
        static const uint8_t mark[8] = {255, 255, 255, 255, 255, 255, 255, 255};

        assert(server.samples && r.n == 16);
        assert(!memcmp(r.p, mark, 8) && !memcmp(r.p + 8, "QUESTION", 8));
        server.answered++;
    } else if (packet == PACKET_RELAY_STATE) {
        s_sample(link, r.p, r.n);
    } else if (packet == PACKET_RELAY) {
        const int32_t target = openrac_net_read_i32(&r);

        server.relayed++;
        server.counted[t->session]++;

        /* The server thins movement: every third sample is lost. */
        if (!server.samples && r.p[0] == RELAY_TYPED && !(r.p[1] & MP_RELIABLE)
            && ++server.thinned % 3 == 0) {
            return;
        }

        for (int i = 0; i < server.members; i++) {
            if (server.member[i].session != t->session
                && (!target || server.member[i].session == target)) {
                s_begin(PACKET_RELAY), s_i32(t->session), s_bytes(r.p, r.n);
                s_keep(server.member[i].session);
                s_send(server.member[i].link);
            }
        }
    } else if (packet == PACKET_WHISPER) {
        s_begin(PACKET_WHISPER), s_bytes(r.p, r.n), s_send(link);
    } else if (packet == PACKET_PARTY) {
        switch (openrac_net_read_u8(&r)) {
            case PARTY_CREATE2:
                if (r.n == 5 && !memcmp(r.p, "rows4", 5)) {
                    server.capacity = 4;
                } else {
                    static const uint8_t everybody[] = {0, 31, 63, 0, 0, 255, 255};

                    server.campaign = s_policy(&r);
                    server.capacity = openrac_net_read_u8(&r);
                    assert(openrac_net_read_field(&r, text, sizeof text) && text[0]);
                    assert(r.n == sizeof everybody && !memcmp(r.p, everybody, r.n));
                    server.in_room = 1;
                }

                server.host = t->session;
                server.epoch = 1;
                s_enter(link), s_info(link), s_slots();
                break;
            case PARTY_JOIN2:
                if (r.n != 6 || memcmp(r.p, "secret", 6)) {
                    s_policy(&r);
                    assert(openrac_net_read_u8(&r) == 0);
                    assert(openrac_net_read_field(&r, text, sizeof text) && !strcmp(text, "ABCD"));
                    assert(openrac_net_read_i32(&r) == 0 && r.n == 2);
                }

                /* A seat is kept, to be taken by a word. */
                s_begin(PACKET_PARTY), s_u8(PARTY_RESERVED), s_bytes("SEATSEAT", 8), s_send(link);
                break;
            case PARTY_RESERVED:
                assert(r.n == 9 && r.p[0] == 1 && !memcmp(r.p + 1, "SEATSEAT", 8));
                s_join(link);
                break;
            case PARTY_LIST2:
                s_begin(PACKET_PARTY), s_u8(PARTY_LIST2), s_bytes(r.p, r.n), s_send(link);
                break;
            case PARTY_ROLES:
                s_begin(PACKET_PARTY), s_u8(PARTY_ROLES), s_bytes(r.p, r.n), s_send(link);
                break;
            case PARTY_CREATE:
                assert(!server.samples);
                openrac_net_read_field(&r, text, sizeof text);
                assert(openrac_net_read_field(&r, text, sizeof text) && !strcmp(text, MP_FAMILY));
                openrac_net_read_u8(&r);
                server.capacity = openrac_net_read_u8(&r);
                server.host = t->session;
                server.epoch = 1;
                server.in_room = 1;
                s_enter(link), s_info(link), s_slots();
                break;
            case PARTY_ADVERT:
                memcpy(server.advert, r.p, r.n);
                server.advert_size = r.n;
                break;
            case PARTY_LIST:
                s_begin(PACKET_PARTY), s_u8(PARTY_LIST), s_u8(1);
                s_text("ABCD"), s_text("Host"), s_u8(server.members), s_u8(server.capacity);
                s_text("");
                s_u8((int)(server.advert_size >> 8)), s_u8((int)server.advert_size);
                s_bytes(server.advert, server.advert_size);
                s_send(link);
                break;
            case PARTY_JOIN:
                openrac_net_read_field(&r, text, sizeof text);

                if (strcmp(text, "ABCD") || server.members >= server.capacity) {
                    s_begin(PACKET_ERROR), s_u8(ERROR_PARTY_NOT_FOUND), s_send(link);
                    break;
                }

                if (server.changing && server.changing--) {
                    s_begin(PACKET_ERROR), s_u8(ERROR_POLICY_CHANGED), s_send(link);
                    break;
                }

                s_join(link);
                break;
            case PARTY_LEAVE:
                s_drop(t->session);
                break;
            case PARTY_RESUME: {
                openrac_net_read_field(&r, text, sizeof text);
                const int32_t held = openrac_net_read_i32(&r);

                assert(r.n == (server.samples ? 12u : 8u) && !memcmp(r.p, "TOKEN123", 8));
                r.p += 8, r.n -= 8;
                const uint32_t had = (uint32_t)openrac_net_read_i32(&r);

                t->resumed = 1;
                server.resumes++;
                t->session = held;

                for (int i = 0; i < server.members; i++) {
                    if (server.member[i].session == held) {
                        server.member[i].link = link;
                    }
                }

                s_begin(PACKET_HELLO), s_i32(held), s_send(link);
                s_offer(link), s_state(link), s_info(link), s_slots();

                for (int i = 0; server.samples && i < server.keeps; i++) {
                    if (server.kept[i].to == held && server.kept[i].number > had) {
                        memcpy(frame, server.kept[i].bytes, server.kept[i].size);
                        frame_len = server.kept[i].size;
                        s_send(link);
                    }
                }

                /* Every change of who is there begins a new generation. */
                if (server.generation) {
                    s_generation(server.generation + 1);
                }

                break;
            }
            default:
                break;
        }
    }
}

static void s_run(void) {
    for (int i = 0; i < server.count; i++) {
        struct openrac_transport* t = &server.links[i];
        size_t n;

        while (!t->broken && (n = pipe_take(&t->up, t->in + t->in_len, 1024))) {
            t->in_len += n;

            while (t->in_len >= 4) {
                openrac_net_reader r = {t->in, 4};
                const size_t size = (size_t)openrac_net_read_i32(&r);

                if (t->in_len < size + 4) {
                    break;
                }

                s_frame(i, t->in[4], (openrac_net_reader){t->in + 5, size - 1});
                memmove(t->in, t->in + size + 4, t->in_len - size - 4);
                t->in_len -= size + 4;
            }
        }
    }
}

/* ---- The consoles ---- */

struct console {
    struct mp_client client;
    struct mp_objects objects;
    int packets, packet;
    size_t packet_size;
    uint8_t packet_bytes[64];
    uint8_t memory[MP_OBJECTS][GAME_SETTINGS_BYTES];
    uint8_t wide[MP_SETTINGS_WIDE];
    int ready, closed, refused, listed, entered, left, kicked, departed, host_now;
    int created, destroyed, messages, moves, last_channel;
    int coop, coop_from, coop_channel;
    size_t coop_size;
    struct coop_room room;
    int in_rooms; /* `room` takes the campaign's messages */
    unsigned last_move;
    int loading;
    int fields; /* the updates told of single fields, a bit each */
};

/* A map with every hero, a few gubers and room for events. */
static struct mp_world world =
    {.heroes = 0x3FF,
     .mobys = 500,
     .gubers = {10, 64, 40, 0, 16, 8, 4, 0},
     .events_free = 256,
     .kills_free = 30};

static struct console console[CONSOLES];

static void on_ready(void* u) {
    ((struct console*)u)->ready++;
}

static void on_closed(void* u, int reason) {
    ((struct console*)u)->closed = reason;
}

static void on_refused(void* u, int reason) {
    ((struct console*)u)->refused = reason + 1;
}

static void on_listed(void* u) {
    ((struct console*)u)->listed++;
}

static void on_entered(void* u) {
    ((struct console*)u)->entered++;
}

static void on_left_room(void* u, int kicked) {
    struct console* c = u;
    c->left++;
    c->kicked = kicked;
    mp_objects_reset(&c->objects);
}

static void on_departed(void* u, int32_t session, int client) {
    struct console* c = u;
    (void)session;
    c->departed++;
    mp_objects_departed(&c->objects, client);
}

static void on_host_changed(void* u, int before, int now) {
    struct console* c = u;
    (void)before;
    c->host_now = now;
    mp_objects_host(&c->objects, now);
}

static void on_message(void* u, int client, int channel, const uint8_t* body, size_t size) {
    struct console* c = u;
    (void)client;
    assert(size);
    c->messages++;
    c->last_channel = channel;

    if (channel == CHANNEL_PLAYER_STATE_STREAM) {
        /* Never backwards, whatever was lost. */
        const unsigned move = body[0] | (unsigned)body[1] << 8;

        assert(move > c->last_move);
        c->last_move = move;
        c->moves++;
    }
}

static void on_coop_message(void* u, int client, int channel, const uint8_t* body, size_t size) {
    struct console* c = u;

    if (c->in_rooms) {
        coop_room_message(&c->room, client, channel, body, size, now_ms);
        return;
    }

    assert(body[0] == 0x40 && body[size - 1] == 0x41);
    c->coop++;
    c->coop_from = client;
    c->coop_channel = channel;
    c->coop_size = size;
}

static void on_object(void* u, int32_t session, int kind, openrac_net_reader body) {
    mp_objects_receive(&((struct console*)u)->objects, session, kind, body);
}

static uint8_t* memory_of(void* u, int row, int type) {
    (void)type;
    return ((struct console*)u)->memory[row];
}

static void on_created(void* u, int row, const struct mp_object* o) {
    (void)row, (void)o;
    ((struct console*)u)->created++;
}

static void on_updated(void* u, int row, const struct mp_object* o, int field) {
    (void)row, (void)o;
    ((struct console*)u)->fields |= field >= 0 ? 1 << field : 0;
}

static void on_destroyed(void* u, int row, const struct mp_object* o) {
    (void)row, (void)o;
    ((struct console*)u)->destroyed++;
}

static int link_of(const struct console* c) {
    return (int)(c->client.stream - server.links);
}

static int send_test_datagram(void* u, const uint8_t* body, size_t size) {
    if (server.udp_down) {
        return 0;
    }

    if (roll() % 100 < server.loss) {
        server.lost++;
        return 1; /* nobody tells the sender */
    }

    return s_datagram(link_of(u), body, size);
}

static size_t take_datagram(void* u, uint8_t* body, size_t capacity) {
    struct pipe* p = &server.udp[link_of(u)].down;
    struct piece* piece = p->first;

    if (!piece || piece->due > now_ms) {
        return 0;
    }

    const size_t size = piece->size;

    assert(size <= capacity);
    memcpy(body, piece->bytes, size);
    p->first = piece->next;
    p->last = p->first ? p->last : NULL;
    free(piece);

    return size;
}

static uint8_t* wide_of(void* u) {
    return ((struct console*)u)->wide;
}

static int accept_rules(void* u, const char* peer, const char* policy) {
    (void)u;
    return !strcmp(peer, key) && !strcmp(policy, rules);
}

static const struct mp_world* world_of(void* u) {
    (void)u;
    return &world;
}

static int on_packet(void* u, int packet, openrac_net_reader body) {
    struct console* c = u;

    c->packets++;
    c->packet = packet;
    c->packet_size = body.n < sizeof c->packet_bytes ? body.n : sizeof c->packet_bytes;
    memcpy(c->packet_bytes, body.p, c->packet_size);

    return 1;
}

static enum mp_takes on_takes(void* u, int client, int channel) {
    (void)client;
    return channel < CHANNEL_ROOM_JOIN_REQUEST && ((struct console*)u)->loading ? MP_TAKES_LATER
                                                                                : MP_TAKES_NOW;
}

static void console_init(struct console* c) {
    for (int i = 0; i < MP_ROOM_MAX; i++) {
        free(c->client.state.notes[i]);
    }

    memset(c, 0, sizeof *c);
    c->host_now = -1;
    const struct mp_events events =
        {.user = c,
         .ready = on_ready,
         .closed = on_closed,
         .refused = on_refused,
         .listed = on_listed,
         .entered = on_entered,
         .left = on_left_room,
         .departed = on_departed,
         .host = on_host_changed,
         .message = on_message,
         .object = on_object,
         .coop = on_coop_message,
         .world = world_of,
         .takes = on_takes,
         .rules = accept_rules,
         .packet = on_packet,
         .datagrams = {.send = send_test_datagram, .receive = take_datagram}};
    const struct mp_object_host host =
        {c, memory_of, wide_of, on_created, on_updated, on_destroyed};

    mp_client_init(&c->client, &events);
    mp_objects_init(&c->objects, &c->client, &host);
}

/* `ms` pass in frames of 16. */
static void run(int ms) {
    for (int64_t until = now_ms + ms; now_ms < until; now_ms += 16) {
        s_run();

        for (int i = 0; i < CONSOLES; i++) {
            if (console[i].client.events.user) {
                mp_client_pump(&console[i].client);
                mp_client_deliver(&console[i].client);
                mp_objects_send(&console[i].objects);
            }
            if (console[i].in_rooms) {
                coop_room_use(&console[i].room, &console[i].client);
                coop_room_tick(&console[i].room, now_ms);
            }
        }
    }
}

static void run_loading(int ms) {
    for (int64_t until = now_ms + ms; now_ms < until; now_ms += 16) {
        s_run();
    }
}

static int row_of(const struct console* c, int type, int client) {
    for (int i = 0; i < MP_OBJECTS; i++) {
        const struct mp_object* o = &c->objects.row[i];

        if (o->id && o->type == type && (client < 0 || o->owner == client)) {
            return i;
        }
    }

    return -1;
}

static int row_player(const struct console* c, int client) {
    return row_of(c, OBJECT_PLAYER_DATA, client);
}

static void put_le32(uint8_t* p, uint32_t v) {
    for (int i = 0; i < 4; i++) {
        p[i] = (uint8_t)(v >> 8 * i);
    }
}

static void settings_fill(uint8_t* d, int players) {
    for (int i = 0; i < MP_DISC_SLOTS; i++) {
        d[SETTINGS_CLIENTS + i] = (uint8_t)(i < players ? i : 0xFF);
        d[SETTINGS_TEAMS + i] = (uint8_t)(i < players ? i & 1 : 0xFF);
    }

    d[SETTINGS_PLAYERS] = (uint8_t)players;
    d[SETTINGS_MODE] = MODE_DEATHMATCH;
    d[SETTINGS_LEVEL] = 44;
}

static void player_make(struct console* c, int slot) {
    const int row = mp_objects_create(&c->objects, OBJECT_PLAYER_DATA);

    assert(row >= 0);
    put_le32(c->memory[row] + PLAYER_SLOT, (uint32_t)slot);
    c->memory[row][0x10] = (uint8_t)(0x40 + slot);
}

/* ---- The tests ---- */

static size_t pad_body(
    uint8_t body[64], unsigned sequence, unsigned mask, const uint8_t* bits, size_t n
) {
    memset(body, 0, 64);
    body[0] = (uint8_t)sequence;
    put_le32(body + 0x14, mask << 28);
    memcpy(body + 0x20, bits, n);
    return 0x20 + n;
}

/* The least a message needs besides zeros. */
static void body_fill(uint8_t* b, int channel) {
    memset(b, 0, 0x600);

    if (channel == CHANNEL_DAMAGE_EVENT) {
        b[MINE_KIND] = 6;
    } else if (channel == CHANNEL_PLAYER_KILLED) {
        put_le32(b + 0x10, 0xFFFFFFFF);
    }
}

/* Every id a message indexes the map with, at its last good value and one past it. */
static void test_ranges(void) {
    const struct mp_sender me = {.client = 1, .capacity = 10, .slots = 1u << 1};
    struct mp_world map = world;
    static uint8_t b[0x600];

#define TAKES(channel, size) mp_message_valid(channel, b, size, &me, &map)

    body_fill(b, CHANNEL_DAMAGE_EVENT);
    b[MINE_KIND] = 5;
    assert(!TAKES(CHANNEL_DAMAGE_EVENT, 0x1C));
    b[MINE_KIND] = 0x86;
    assert(TAKES(CHANNEL_DAMAGE_EVENT, 0x1C));
    put_le32(b + 0x10, 0x0100003F); /* category 1 has 64 */
    assert(TAKES(CHANNEL_DAMAGE_EVENT, 0x1C));
    put_le32(b + 0x10, 0x01000040);
    assert(!TAKES(CHANNEL_DAMAGE_EVENT, 0x1C));
    put_le32(b + 0x10, 0x03000000); /* an empty pool */
    assert(!TAKES(CHANNEL_DAMAGE_EVENT, 0x1C));
    put_le32(b + 0x10, 0x0F000000); /* no category */
    assert(!TAKES(CHANNEL_DAMAGE_EVENT, 0x1C));
    put_le32(b + 0x10, 0xFFFFFFFF);
    assert(TAKES(CHANNEL_DAMAGE_EVENT, 0x1C));
    b[MINE_KIND] = KIND_MINE;
    put_le32(b + 0x0C, 0x0F000000); /* a mine's flags are no id */
    put_le32(b + MINE_NUMBER, 9 << 16 | 0xFFFF);
    assert(TAKES(CHANNEL_DAMAGE_EVENT, 0x1C));
    put_le32(b + MINE_NUMBER, 10 << 16);
    assert(!TAKES(CHANNEL_DAMAGE_EVENT, 0x1C));

    body_fill(b, CHANNEL_PLAYER_KILLED);
    assert(!TAKES(CHANNEL_PLAYER_KILLED, 0x18)); /* the victim is another's */
    b[2] = 1;
    assert(TAKES(CHANNEL_PLAYER_KILLED, 0x18));
    b[0] = 10;
    assert(!TAKES(CHANNEL_PLAYER_KILLED, 0x18));
    b[0] = 0xFF;
    b[4] = 26;
    assert(!TAKES(CHANNEL_PLAYER_KILLED, 0x18));
    b[4] = 25;
    put_le32(b + 0x10, 0x058E2C49);
    assert(TAKES(CHANNEL_PLAYER_KILLED, 0x18));
    put_le32(b + 0x10, 0x058E2C59);
    assert(!TAKES(CHANNEL_PLAYER_KILLED, 0x18));
    put_le32(b + 0x10, 0x05A02C49);
    assert(!TAKES(CHANNEL_PLAYER_KILLED, 0x18));
    put_le32(b + 0x10, 0xFFFFFFFF);
    map.kills_free = 0;
    assert(!TAKES(CHANNEL_PLAYER_KILLED, 0x18));
    map.kills_free = 1;
    map.heroes = 1; /* the victim is no hero here */
    assert(!TAKES(CHANNEL_PLAYER_KILLED, 0x18));

    memset(b, 0, 16);
    b[0x0D] = 2; /* nobody there to push */
    assert(!TAKES(CHANNEL_KNOCKBACK, 0x10));
    map.heroes = 7;
    assert(TAKES(CHANNEL_KNOCKBACK, 0x10));

    memset(b, 0, 16);
    put_le32(b, 499);
    assert(TAKES(CHANNEL_OBJECT_LINK, 8));
    put_le32(b, 500);
    assert(!TAKES(CHANNEL_OBJECT_LINK, 8));
    put_le32(b, 0xFFFFFFFF);
    assert(!TAKES(CHANNEL_OBJECT_LINK, 8));

    memset(b, 0, 16);
    map.events_free = 1;
    assert(!TAKES(CHANNEL_GUBER_EVENT, 12));
    map.events_free = 2;
    assert(TAKES(CHANNEL_GUBER_EVENT, 12));
    put_le32(b + 8, 0x01000040);
    assert(!TAKES(CHANNEL_GUBER_EVENT, 12));

    body_fill(b, CHANNEL_DAMAGE_EVENT);
    put_le32(b + 0x0C, 0x90000001);
    put_le32(b + 0x10, 0xFFFFFFFF);
    assert(TAKES(CHANNEL_DAMAGE_EVENT, 0x1C));
    put_le32(b + 0x0C, 0xA0000001); /* player 10 of a room for ten */
    assert(!TAKES(CHANNEL_DAMAGE_EVENT, 0x1C));
#undef TAKES
}

/* The form of an id in rooms up to 16 and past it. */
static void test_ids(void) {
    uint8_t b[0x28] = {0};

    for (int capacity = 2; capacity <= MP_ROOM_MAX; capacity++) {
        for (int who = 0; who < capacity; who++) {
            const uint32_t uid = mp_uid_make(0x017FFFFF, who, capacity);

            assert(mp_uid_creator(uid, capacity) == who && (uid >> 24 & 15) == 1);
            assert((uid & 0x7FFFFF) == 0x7FFFFF);
            assert(who >= 16 || uid == ((uint32_t)who << 28 | 0x017FFFFF));

            for (int kick = -1; kick < 15; kick++) {
                b[15] = 0xCD;
                mp_push_write(b, who, kick, capacity);
                assert(mp_push_slot(b, capacity) == who && b[13] >> 4 == kick + 1);
                assert(mp_ids_valid(CHANNEL_KNOCKBACK, b, capacity));
            }
        }

        if (capacity != MP_NARROW) {
            assert(
                mp_uid_creator(mp_uid_make(0x06001002, MP_NOBODY, capacity), capacity) == MP_NOBODY
            );
        }
    }

    assert(mp_uid_make(0x01000001, 1, 24) != mp_uid_make(0x01000001, 17, 24));
    assert(mp_uid_creator(0xFFFFFFFF, 24) == MP_NOBODY);

    /* Player 24 of 24, and two names for one player. */
    memset(b, 0, sizeof b);
    b[2] = 24;
    assert(!mp_ids_valid(CHANNEL_WEAPON_FIRE, b, 24));
    b[2] = 23 | 0x80;
    assert(mp_ids_valid(CHANNEL_WEAPON_FIRE, b, 24) && mp_shot_slot(b, 24) == 23);
    b[13] = 1;
    b[15] = 18;
    assert(!mp_ids_valid(CHANNEL_KNOCKBACK, b, 24) && mp_ids_valid(CHANNEL_KNOCKBACK, b, 10));
    b[11] = 0x80;
    b[10] = 0x80;
    assert(!mp_ids_valid(CHANNEL_GUBER_EVENT, b, 24));
}

static void test_checks(void) {
    const struct mp_sender me = {.client = 1, .capacity = 10, .slots = 1u << 1},
                           host = {.client = 0, .host = 1, .capacity = 10, .slots = 1};
    const struct mp_sender nobody = {.client = -1};
    static uint8_t b[0x600];

    /* One size each, and every other size refused, for a zeroed body of the sender's own slot. */
    static const struct {
        int channel;
        size_t size;
    } sizes[] = {
        {CHANNEL_DAMAGE_EVENT, 0x1C},
        {CHANNEL_PROXIMITY_TRIGGER, 3},
        {CHANNEL_PLAYER_KILLED, 0x18},
        {CHANNEL_MATCH_STATE, 0x4E8},
        {CHANNEL_OBJECT_LINK, 8},
        {CHANNEL_GUBER_EVENT, 12},
        {CHANNEL_KNOCKBACK, 0x10},
        {CHANNEL_JUGGERNAUT, 1},
        {CHANNEL_PLAY_ON_ALONE, 1},
        {CHANNEL_TALKING_FLAG, 4},
        {CHANNEL_MATCH_RULES, 0x58},
        {CHANNEL_SLOT_UPDATE, 0x20},
        {CHANNEL_PLAYER_STATE_CHANGE, 0x1C},
        {CHANNEL_PLAYER_SPAWN, 0x20},
        {CHANNEL_WEAPON_FIRE, 0x28},
    };

    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        body_fill(b, sizes[i].channel);

        for (size_t n = 0; n < sizeof b; n++) {
            assert(mp_message_valid(sizes[i].channel, b, n, &host, &world) == (n == sizes[i].size));
        }

        assert(!mp_message_valid(sizes[i].channel, b, sizes[i].size, &nobody, &world));
        /* Without a map only the lobby's messages count. */
        assert(
            mp_message_valid(sizes[i].channel, b, sizes[i].size, &host, NULL)
            == (sizes[i].channel >= CHANNEL_ROOM_JOIN_REQUEST)
        );
    }

    test_ranges();
    memset(b, 0, sizeof b);

    /* Only the host speaks for the match; a player only for their own slot. */
    assert(!mp_message_valid(CHANNEL_MATCH_STATE, b, 0x4E8, &me, &world));
    assert(!mp_message_valid(CHANNEL_MATCH_RULES, b, 0x58, &me, &world));
    assert(!mp_message_valid(CHANNEL_PLAY_ON_ALONE, b, 1, &me, &world));
    assert(!mp_message_valid(CHANNEL_PLAYER_SPAWN, b, 0x20, &me, &world));
    b[0] = 1;
    assert(mp_message_valid(CHANNEL_PLAYER_SPAWN, b, 0x20, &me, &world));
    b[0] = 200;
    assert(!mp_message_valid(CHANNEL_PLAYER_SPAWN, b, 0x20, &host, &world));
    b[0] = 4; /* the short vehicle state */
    b[7] = 2;
    assert(mp_message_valid(CHANNEL_VEHICLE_UPDATE, b, 0x12, &me, &world));
    assert(!mp_message_valid(CHANNEL_VEHICLE_UPDATE, b, 0x18, &me, &world));
    memset(b, 0, 16);
    put_le32(b, 5 << 4);
    assert(mp_message_valid(CHANNEL_GUBER_EVENT, b, 17, &me, &world));
    assert(!mp_message_valid(CHANNEL_GUBER_EVENT, b, 16, &me, &world));
    memset(b, 0, 16);
    put_le32(b + 4, 0x7FC00000);
    assert(!mp_message_valid(CHANNEL_KNOCKBACK, b, 16, &me, &world));
    memset(b, 0, 16);
    b[0x0D] = 0x0A;
    assert(!mp_message_valid(CHANNEL_KNOCKBACK, b, 16, &me, &world));
    b[0x0D] = 0;

    /* Names without an end, and slots past the table. */
    memset(b, 0, 0x20);
    b[0] = 1;
    assert(mp_message_valid(CHANNEL_SLOT_UPDATE, b, 0x20, &me, &world));
    memset(b + 7, 'A', 16);
    assert(!mp_message_valid(CHANNEL_SLOT_UPDATE, b, 0x20, &me, &world));
    memset(b, 0, 0x20);
    put_le32(b, 10);
    assert(!mp_message_valid(CHANNEL_SLOT_UPDATE, b, 0x20, &host, &world));
    put_le32(b, 0xFFFFFFFF);
    assert(!mp_message_valid(CHANNEL_SLOT_UPDATE, b, 0x20, &host, &world));
    memset(b, 0, sizeof b);
    put_le32(b, 1);
    assert(mp_message_valid(CHANNEL_ROOM_JOIN_REQUEST, b, 0x58, &me, &world));
    put_le32(b + 0x0C, 0x7FFFFFFF); /* kept places past the table */
    assert(!mp_message_valid(CHANNEL_ROOM_JOIN_REQUEST, b, 0x58, &me, &world));
    put_le32(b + 0x0C, 0);
    put_le32(b, 3);
    assert(!mp_message_valid(CHANNEL_ROOM_JOIN_REQUEST, b, 0x58, &me, &world));
    put_le32(b, 1);
    assert(mp_message_valid(CHANNEL_ROOM_JOIN_ANSWER, b, 0xF8, &host, &world));
    memset(b + 5, 'A', 16);
    assert(!mp_message_valid(CHANNEL_ROOM_JOIN_ANSWER, b, 0xF8, &host, &world));

    /* The pad: no change, one flip, three flips, a whole word, cut short, with the 17 bytes. */
    static const uint8_t flips[] = {0x08, 0x00, 0x00}; /* 0000 1 */
    static const uint8_t open_flips[] = {0x00, 0x00, 0x00, 0x00};
    uint8_t pad[64];
    size_t n = pad_body(pad, 1, 0, flips, 0);

    assert(mp_message_valid(CHANNEL_PLAYER_STATE_STREAM, pad, n, &me, &world));
    assert(!mp_message_valid(CHANNEL_PLAYER_STATE_STREAM, pad, n + 1, &me, &world));
    n = pad_body(pad, 1, 1, flips, 1);
    assert(mp_message_valid(CHANNEL_PLAYER_STATE_STREAM, pad, n, &me, &world));
    assert(!mp_message_valid(CHANNEL_PLAYER_STATE_STREAM, pad, n - 1, &me, &world));
    n = pad_body(pad, 1, 1, open_flips, 3); /* 19 bits */
    assert(mp_message_valid(CHANNEL_PLAYER_STATE_STREAM, pad, n, &me, &world));
    assert(!mp_message_valid(CHANNEL_PLAYER_STATE_STREAM, pad, n - 1, &me, &world));
    pad[0x17] |= 1;
    assert(mp_message_valid(CHANNEL_PLAYER_STATE_STREAM, pad, n + 17, &me, &world));
    assert(!mp_message_valid(CHANNEL_PLAYER_STATE_STREAM, pad, n, &me, &world));

    /* Random bytes at every channel: no read outside (the sanitizer's word) and no odd channel. */
    seed_dice(4);

    for (int round = 0; round < 200000; round++) {
        const size_t size = (size_t)roll() % 0x60;
        uint8_t* exact = malloc(size + !size);

        for (size_t i = 0; i < size; i++) {
            exact[i] = (uint8_t)roll();
        }

        const int channel = roll() % 40 - 4;
        const int valid = mp_message_valid(channel, exact, size, &host, &world);

        assert(!valid || (channel >= 0 && channel < MP_CHANNELS));
        mp_object_valid(roll() % 4, exact, size, &host);
        struct mp_advert a;
        mp_advert_read(&a, exact, size);
        free(exact);
    }

    /* The settings. */
    static uint8_t s[GAME_SETTINGS_BYTES];

    settings_fill(s, 2);
    assert(mp_object_valid(OBJECT_GAME_SETTINGS, s, sizeof s, &host));
    assert(!mp_object_valid(OBJECT_GAME_SETTINGS, s, sizeof s, &me));
    assert(!mp_object_valid(OBJECT_GAME_SETTINGS, s, sizeof s - 1, &host));
    s[SETTINGS_CLIENTS] = 10;
    assert(!mp_object_valid(OBJECT_GAME_SETTINGS, s, sizeof s, &host));
    s[SETTINGS_CLIENTS] = 0;
    memset(s, 'A', 16);
    assert(!mp_object_valid(OBJECT_GAME_SETTINGS, s, sizeof s, &host));

    /* The maps, split screen and what is no online map. */
    assert(rac4_mp_level(41, 1) == 41 && rac4_mp_level(54, 2) == 74);
    assert(!rac4_mp_level(43, 1) && !rac4_mp_level(41, 3) && !rac4_mp_map(MP_MAPS));
}

/* What a hostile server or player sends straight into the client. */
static void test_broken_frames(void) {
    struct console* c = &console[0];

    seed_dice(9);

    for (int round = 0; round < 30000; round++) {
        console_init(c);
        c->client.stream = &server.links[15];
        c->client.phase = round % 5 ? MP_READY : (enum mp_phase)(round / 5 % 7);
        c->client.session = 1;
        c->client.entering = roll() & 1;

        for (int i = 0; i < 6; i++) {
            const size_t size = (size_t)roll() % 80;
            uint8_t* body = malloc(size + 1);

            for (size_t k = 0; k < size; k++) {
                body[k] = (uint8_t)(roll() & 3 ? roll() % 12 : roll());
            }

            if (c->client.stream) {
                on_frame(&c->client, roll() % 34, (openrac_net_reader){body, size});
            }

            mp_client_deliver(&c->client);
            assert(c->client.room.count <= MP_ROOM_MAX && c->client.game_count <= MP_GAMES);
            free(body);
        }

        mp_client_close(&c->client);
    }

    console_init(c);
    c->client.events.user = NULL;
}

/* Exercises login, hosting and joining over the in-memory links. */
static void test_play(void) {
    struct console *a = &console[0], *b = &console[1], *d = &console[2];
    struct mp_advert game =
        {.mode = MODE_DEATHMATCH, .level = 44, .players = 1, .capacity = 3, .name = "Swamp night"};

    memset(&server, 0, sizeof server);
    console_init(a), console_init(b), console_init(d);
    d->client.events.user = NULL;
    assert(!mp_client_open(&a->client, "play.example:99999", "Al", 1));
    assert(mp_client_open(&a->client, "play.example:7200", "Keros", 1));
    assert(mp_client_open(&b->client, "play.example:7200", "Bea", 1));
    run(2000);
    assert(a->ready == 1 && b->ready == 1 && a->client.account > 0);
    assert(!strcmp(a->client.name, "Keros"));
    assert(a->client.pulse.running); /* before any load */
    assert(a->client.clock.known);
    assert(llabs(mp_client_time(&a->client) - (now_ms + 50000)) < LATENCY);

    /* A game nobody could list is not made. */
    game.level = 43;
    assert(!mp_client_create(&a->client, &game));
    game.level = 44;
    assert(mp_client_create(&a->client, &game));
    assert(!mp_client_create(&a->client, &game));
    run(500);
    assert(a->entered == 1 && mp_client_index(&a->client) == 0 && mp_client_host(&a->client) == 0);

    const int settings = mp_objects_create(&a->objects, OBJECT_GAME_SETTINGS);

    settings_fill(a->memory[settings], 1);
    player_make(a, 0);

    assert(mp_client_list(&b->client));
    run(500);
    assert(b->client.game_count == 1 && !strcmp(b->client.games[0].advert.name, "Swamp night"));
    assert(mp_client_join(&b->client, "ZZZZ"));
    run(500);
    assert(b->refused == ERROR_PARTY_NOT_FOUND + 1 && !b->client.room.in);
    assert(mp_client_join(&b->client, b->client.games[0].code));
    run(500);
    assert(b->entered == 1 && mp_client_index(&b->client) == 1 && a->client.room.count == 2);
    assert(mp_objects_create(&b->objects, OBJECT_GAME_SETTINGS) < 0); /* the host's alone */

    /* The newcomer has the host's objects once the host sends them all. */
    mp_objects_send_all(&a->objects, b->client.session);
    settings_fill(a->memory[settings], 2);
    player_make(b, 1);
    run(1000);
    assert(b->created == 2 && a->created == 1);
    assert(b->memory[row_of(b, OBJECT_GAME_SETTINGS, -1)][SETTINGS_PLAYERS] == 2);

    /* The match is over: a console that leaves the game takes its own objects with it, everywhere, and the
     * next settings are new ones. */
    const int32_t old = a->objects.row[settings].id;
    const int guests = row_player(b, 1);

    mp_objects_leave(&a->objects);
    run(500);
    assert(row_of(b, OBJECT_GAME_SETTINGS, -1) < 0 && row_player(b, 0) < 0 && row_player(b, 1) == guests);

    const int next = mp_objects_create(&a->objects, OBJECT_GAME_SETTINGS);

    assert(next == settings && a->objects.row[next].id != old);
    settings_fill(a->memory[next], 2);
    player_make(a, 0);
    mp_objects_send_all(&b->objects, a->client.session);
    run(1000);
    assert(row_of(b, OBJECT_GAME_SETTINGS, -1) >= 0 && row_player(b, 0) >= 0 && row_player(a, 1) >= 0);
    a->created = b->created = 0;
    assert(a->memory[row_of(a, OBJECT_PLAYER_DATA, 1)][0x10] == 0x41);

    /* The match: 200 samples, a third lost by the server, and reliable shots that all arrive. */
    assert(!mp_client_started(&b->client, 1) && mp_client_started(&a->client, 1));
    const int before = a->messages;
    uint8_t body[64], fire[0x28] = {0};

    fire[2] = 1;

    for (int i = 1; i <= 200; i++) {
        const size_t n = pad_body(body, (unsigned)i, 0, body, 0);

        assert(mp_client_send(&b->client, 0, -1, CHANNEL_PLAYER_STATE_STREAM, body, n));

        if (i % 10 == 0) {
            assert(mp_client_send(&b->client, 0x40, 0, CHANNEL_WEAPON_FIRE, fire, sizeof fire));
        }

        run(64);
    }

    run(1000);
    assert(a->messages - before - a->moves == 20);
    assert(a->moves >= 120 && a->moves < 140 && a->last_move == 200);

    /* Of the samples that pile up in a load the last half second is kept. */
    const int moves = a->moves;

    for (int i = 201; i <= 280; i++) {
        /* The last 40 frames only wait for what is on its way. */
        if (i <= 240) {
            const size_t n = pad_body(body, (unsigned)i, 0, body, 0);

            mp_client_send(&b->client, 0, -1, CHANNEL_PLAYER_STATE_STREAM, body, n);
        }

        mp_client_pump(&b->client);
        s_run();
        mp_client_pump(&a->client);
        now_ms += 16;
    }

    run(1000);
    assert(a->moves - moves > 10 && a->moves - moves <= MOVEMENT_BACKLOG && a->last_move >= 239);

    /* A shot of somebody else's slot never reaches the game. */
    const unsigned dropped = a->client.dropped;

    fire[2] = 0;
    mp_client_send(&b->client, 0x40, 0, CHANNEL_WEAPON_FIRE, fire, sizeof fire);
    run(500);
    assert(a->client.dropped == dropped + 1);

    /* A load longer than the silence that ends a link: the worker keeps it, and the game reads on. */
    mp_client_loading(&a->client, 120);
    run_loading(30000);
    mp_client_loading(&a->client, 0);
    run(500);
    assert(a->client.phase == MP_READY && a->client.room.in && !a->closed);

    /* The guest's link breaks and the server is away for a while: its seat comes back. */
    const int32_t session = b->client.session;

    /* A dial taking longer than the retry interval must not start a second one. */
    const int links = server.count;

    server.connecting = 1;
    b->client.stream->broken = 1;
    run(RESUME_RETRY_MS * 2 + 500);
    assert(server.count == links + 1 && b->client.stream && b->client.stream->connecting);
    assert(b->client.room.in && b->client.out_len && !b->client.stream->up.first);
    b->client.stream->connecting = 0;
    b->client.stream->broken = 1;
    server.connecting = 0;
    run(RESUME_RETRY_MS);
    assert(server.count == links + 1 && !b->client.stream);
    assert(b->client.resume.until && !b->left);
    assert(!mp_client_send(&b->client, 0x40, 0, CHANNEL_WEAPON_FIRE, fire, sizeof fire));
    run(5000);
    assert(server.resumes == 1 && !b->client.resume.until && b->client.session == session);
    assert(b->client.room.in && mp_client_index(&b->client) == 1 && !b->left);
    assert(!strcmp(expected, key));
    fire[2] = 1;
    const int again = a->messages;

    assert(mp_client_send(&b->client, 0x40, 0, CHANNEL_WEAPON_FIRE, fire, sizeof fire));
    run(500);
    assert(a->messages == again + 1);

    /* The host leaves: the guest has the room, its settings and nothing of the host's player. */
    assert(mp_client_leave(&a->client));
    run(1000);
    assert(b->host_now == 1 && b->departed == 1 && b->client.room.count == 1);
    assert(b->objects.row[row_of(b, OBJECT_GAME_SETTINGS, -1)].owner == 1);
    assert(row_of(b, OBJECT_PLAYER_DATA, 0) < 0);

    /* The new host lists the room as the first one did. */
    server.advert_size = 0;
    assert(mp_client_started(&b->client, 1));
    run(500);

    struct mp_advert listed;

    assert(mp_advert_read(&listed, server.advert, server.advert_size));
    assert(listed.started && listed.level == 44 && !strcmp(listed.name, "Swamp night"));

    /* A third console joins the room its first host left, whose settings that host made. */
    console_init(d);
    settings_fill(b->memory[row_of(b, OBJECT_GAME_SETTINGS, -1)], 2);
    assert(mp_client_open(&d->client, "play.example:7200", "Dee", 1));
    run(2000);
    assert(mp_client_join(&d->client, "ABCD"));
    run(500);
    mp_objects_send_all(&b->objects, d->client.session);
    run(500);
    assert(d->entered == 1 && row_of(d, OBJECT_GAME_SETTINGS, 1) >= 0);

    /* The seat is never given back: after two minutes the room is over. */
    server.connecting = 1;
    b->client.stream->broken = 1;
    run(RESUME_MS + 1000);
    assert(b->left == 1 && b->closed == -1 && !b->client.room.in);
    assert(!server.links[server.count - 1].open);

    for (int i = 0; i < CONSOLES; i++) {
        mp_client_close(&console[i].client);
    }
}

/* The same room on a server with secure datagrams: movement at 60 packets a second in parts and whole
 * over a line that loses a third, copies of shots, a dead UDP path, a load, and a broken link whose
 * lasting messages come again. */
static void test_samples(int compact) {
    struct console *a = &console[0], *b = &console[1];
    struct mp_advert game =
        {.mode = MODE_CONQUEST, .level = 41, .players = 1, .capacity = 8, .name = "Tower"};
    uint8_t body[64], fire[0x28] = {0};

    memset(&server, 0, sizeof server);
    server.samples = 1;
    server.compact = compact;
    server.loss = 33;
    seed_dice(24);
    console_init(a), console_init(b), console_init(&console[2]);
    console[2].client.events.user = NULL;
    assert(mp_client_open(&a->client, "play.example:7200", "Al", 1));
    assert(mp_client_open(&b->client, "play.example:7200", "Bea", 1));
    run(2000);
    assert(a->client.state.repeats && b->client.state.repeats);
    assert(mp_client_create(&a->client, &game));
    run(500);
    settings_fill(a->memory[mp_objects_create(&a->objects, OBJECT_GAME_SETTINGS)], 2);
    player_make(a, 0);
    assert(mp_client_join(&b->client, "ABCD"));
    run(500);
    mp_objects_send_all(&a->objects, b->client.session);
    player_make(b, 1);
    run(1000);
    assert(b->client.room.in && row_player(a, 1) >= 0);

    /* Nothing of a match before the server says it began. */
    size_t n = pad_body(body, 1, 0, body, 0);

    body[0x17] = 0x48;
    assert(!mp_client_send_part(&b->client, body, n, 0));
    s_generation(7);
    run(500);
    assert(b->client.state.match.generation == 7);

    /* Every packet arrives, in order, though each datagram has one chance in three to be lost on
     * either way. The clean room's TCP would have needed a round trip for each. A packet comes again
     * only beside the ones after it, so half a second of them follows the last that counts: a hero
     * sends all the time, and nobody promises the end of a stream that stops. */
    fire[2] = 1;

    int shots = 0;

    for (int i = 1; i <= 300; i++) {
        n = pad_body(body, 0, 0, body, 0);
        put_le32(body, (uint32_t)i);
        body[0x16] = (uint8_t)i;
        assert(mp_client_send(&b->client, MP_REPLACED, -1, CHANNEL_PLAYER_STATE_STREAM, body, n));

        if (i % 10 == 0) {
            put_le32(fire + 4, (uint32_t)i);
            assert(mp_client_send(&b->client, 0x40, 0, CHANNEL_WEAPON_FIRE, fire, sizeof fire));
            shots++;
        }

        run(16);
    }

    run(1500);
    assert(server.lost > 100 && server.bundles > 100);
    assert(a->client.clock.known && server.asked > 4 && server.answered + 2 >= server.asked);
    assert(!!b->client.state.compact == compact);
    printf("300 packets: %zu bytes up, %zu down\n", server.up_bytes, server.down_bytes);
    assert(a->last_move >= 270 && a->moves == (int)a->last_move);
    /* Each shot once, whichever way it came first. Of the last three, too, the copy may be lost. */
    assert(a->messages - a->moves == shots && a->client.state.twins >= (unsigned)shots - 3);

    /* A generation in the middle of a match (somebody joined) loses nothing. */
    server.loss = 0;

    for (int i = 301; i <= 340; i++) {
        if (i == 320) {
            s_generation(8);
        }

        put_le32(body, (uint32_t)i);
        body[0x16] = (uint8_t)i;
        mp_client_send(&b->client, MP_REPLACED, -1, CHANNEL_PLAYER_STATE_STREAM, body, n);
        run(16);
    }

    run(500);
    assert(a->last_move == 340 && a->moves >= 330);

    /* Part of a packet, then the whole of it: the server has the newest of the two alone when the
     * first was lost. */
    int moves = a->moves;

    put_le32(body, 341);
    body[0x16] = 85;
    body[0x17] = 0x48; /* one tick */
    assert(mp_client_send_part(&b->client, body, n, 0));
    run(200);
    put_le32(body, 342);
    body[0x17] = 0;
    mp_client_send(&b->client, MP_REPLACED, -1, CHANNEL_PLAYER_STATE_STREAM, body, n);
    run(500);
    assert(a->moves == moves + 2);

    /* No datagram passes: movement goes over TCP, each sample once. */
    server.udp_down = 1;
    moves = a->moves;

    for (int i = 343; i <= 400; i++) {
        put_le32(body, (uint32_t)i);
        body[0x16] = (uint8_t)i;
        mp_client_send(&b->client, MP_REPLACED, -1, CHANNEL_PLAYER_STATE_STREAM, body, n);
        run(16);
    }

    server.udp_down = 0;
    run(500);
    assert(a->last_move == 400 && a->moves - moves == 58);

    /* While the map loads its messages wait, and the room goes on. */
    const int messages = a->messages, row = row_player(b, 1);

    a->loading = 1;
    a->fields = 0;
    mp_client_send(&b->client, 0x40, 0, CHANNEL_WEAPON_FIRE, fire, sizeof fire);
    b->memory[row][0x40] = 77;
    b->memory[row][0x7C] = 5; /* no field of the game's */
    run(500);
    assert(a->messages == messages && a->client.first);
    assert(a->fields == 1 << 6 && a->memory[row_player(a, 1)][0x40] == 77);
    assert(a->memory[row_player(a, 1)][0x7C] == 0);
    a->loading = 0;
    run(100);
    assert(a->messages == messages + 1 && !a->client.first);

    /* B's link breaks. What each side meant for the other meanwhile comes once B is back: a kill
     * each and B's record, but no shot. */
    uint8_t kill[0x18] = {0};

    put_le32(kill + 0x10, 0xFFFFFFFF);
    server.down = 1;
    b->client.stream->broken = 1;
    run(100);

    const int before_a = a->messages, before_b = b->messages;

    kill[2] = 0;
    assert(mp_client_send(&a->client, 0x40, -1, CHANNEL_PLAYER_KILLED, kill, sizeof kill));
    kill[2] = 1;
    assert(mp_client_send(&b->client, 0x40, -1, CHANNEL_PLAYER_KILLED, kill, sizeof kill));
    mp_client_send(&b->client, 0x40, -1, CHANNEL_WEAPON_FIRE, fire, sizeof fire);
    b->memory[row][0x44] = 88;
    run(3000);
    server.down = 0;
    run(5000);
    assert(server.resumes == 1 && b->client.room.in && !b->left);
    assert(a->messages == before_a + 1 && a->last_channel == CHANNEL_PLAYER_KILLED);
    assert(b->messages == before_b + 1 && b->last_channel == CHANNEL_PLAYER_KILLED);
    assert(a->memory[row_player(a, 1)][0x44] == 88);
    assert(b->client.state.repeats && b->client.state.match.generation == 9);

    /* And the match goes on. */
    put_le32(body, 500);
    mp_client_send(&b->client, MP_REPLACED, -1, CHANNEL_PLAYER_STATE_STREAM, body, n);
    run(500);
    assert(a->last_move == 500);

    /* A bundle with one bad length is dropped whole; random ones never reach past their end. */
    for (int round = 0; round < 100000; round++) {
        const size_t size = 1 + (size_t)roll() % 120;
        uint8_t* bytes = malloc(size);

        for (size_t i = 0; i < size; i++) {
            bytes[i] = (uint8_t)(roll() & 3 ? roll() % 16 : roll());
        }

        if (round & 1 && size > 5) {
            memset(bytes, 0, 4);
            bytes[4] = (uint8_t)(roll() % 3);
        }

        struct openrac_net_repeat acks = {0};
        size_t at = openrac_net_bundle_open(&acks, bytes, size, now_ms);

        for (const uint8_t* sample; at;) {
            const size_t length = openrac_net_bundle_next(bytes, size, &at, &sample);

            if (!length) {
                assert(at == size);
                break;
            }

            on_sample(&a->client, sample, length);
        }

        on_sample(&a->client, bytes, size);
        free(bytes);
    }

    for (int i = 0; i < CONSOLES; i++) {
        mp_client_close(&console[i].client);
    }
}

/* The short form by itself: numbers that wrap, acks twice, a leaver's packets, and broken bytes. */
static void test_compact(void) {
    static struct openrac_net_repeat repeat;
    struct openrac_net_seat seat[24] = {0};
    struct openrac_net_stream stream =
        {.from = 77, .generation = 0x1FF, .seen = 1, .high = 0x1FFFE};
    uint8_t full[40], out[OPENRAC_NET_STATE_BODY], sample[OPENRAC_NET_SAMPLE];
    const uint8_t down[] = {0, 0, 0, 0, 0x82, 0xFF, 1, 0, 3, 0, 8, 5, 0, 0, 2, 0x80, 9, 'a', 'b'};
    size_t n = 0;

    openrac_net_repeat_reset(&repeat);
    openrac_net_seat_set(&seat[5], 77, &stream);
    openrac_net_put_i32(full, &n, 0x1FF), openrac_net_put_i32(full, &n, 0x10003);
    openrac_net_put_i32(full, &n, 77);
    memcpy(full + n, "\x0A\x80\x02\x03xy", 6);
    openrac_net_repeat_add(&repeat, full, 18, 1000);
    full[11] = 99; /* nobody is session 99 */
    openrac_net_repeat_add(&repeat, full, 18, 1000);

    for (int i = 0; i < 3; i++) {
        n = openrac_net_compact_pack(&repeat, seat, 24, 0x1FF, 0x21, out, sizeof out, 1001);
        assert(
            n == (i < 2 ? 16u : 14u) + 2 + 8 && out[4] == 0x81 && out[5] == 0xFF && out[9] == 0x21
        );
        assert(out[13] == (i < 2 ? 0x20 : 0));
        assert(!memcmp(out + n - 8, "\x05\xFF\x00\x03\x80\x03xy", 8));
    }

    stream.high++;
    openrac_net_seat_set(&seat[5], 77, &stream);
    assert(!seat[5].acks);

    /* Generation 0x200 is told by its low byte alone, one past the known. */
    assert(openrac_net_compact(down, sizeof down));
    size_t at = openrac_net_compact_open(&repeat, 0x1FF, down, sizeof down, 1002);
    assert(at == 9 && repeat.count == 0); /* 0x10003 is confirmed */
    n = openrac_net_compact_next(seat, 24, 0x1FF, down, sizeof down, &at, sample);
    assert(
        n == 18 && s_word(sample) == 0x200 && s_word(sample + 4) == 2 && s_word(sample + 8) == 77
    );
    assert(!memcmp(
        sample + 12,
        "\x0A\x80\x02\x09"
        "ab",
        6
    ));
    assert(!openrac_net_compact_next(seat, 24, 0x1FF, down, sizeof down, &at, sample));

    for (size_t cut = 0; cut < sizeof down; cut++) {
        uint8_t* exact = malloc(cut + 1);

        memcpy(exact, down, cut);
        assert(!openrac_net_compact_open(&repeat, 0x1FF, exact, cut, 1003) || cut == 9);
        free(exact);
    }

    for (int round = 0; round < 200000; round++) {
        const size_t size = (size_t)roll() % 64;
        uint8_t* bytes = calloc(1, size + 1);

        for (size_t i = 4; i < size; i++) {
            bytes[i] = (uint8_t)(roll() & 1 ? roll() % 12 : roll());
        }

        if (size > 6) {
            bytes[4] = 0x82, bytes[6] &= 1;
        }

        at = openrac_net_compact_open(&repeat, (uint32_t)roll(), bytes, size, 1004);

        while (at && (n = openrac_net_compact_next(seat, 24, 7, bytes, size, &at, sample))) {
            assert(n <= sizeof sample && at <= size);
        }

        free(bytes);
    }
}

/* The clock behind a line whose way up is often late, then a console that slept. */
static void test_clock(void) {
    struct openrac_net_clock clock = {0};
    int64_t now = 1000, ahead = 50000, worst = 0;

    seed_dice(12);

    for (int i = 0; i < 400; i++, now += 2000) {
        const int up = 20 + (roll() % 4 ? roll() % 6 : roll() % 400), down = 20 + roll() % 6;
        uint8_t answer[16];
        size_t n = 0;

        if (i == 200) {
            ahead += 30000;
        }

        clock.probe = now;
        openrac_net_put_i32(answer, &n, 0), openrac_net_put_i32(answer, &n, (int32_t)now);
        openrac_net_put_i32(answer, &n, 0);
        openrac_net_put_i32(answer, &n, (int32_t)(now + up + ahead));
        assert(openrac_net_clock_reply(&clock, (openrac_net_reader){answer, n}, now + up + down));
        assert(!openrac_net_clock_reply(&clock, (openrac_net_reader){answer, n}, now + up + down));

        if (i > 10 && (i < 200 || i > 230)) {
            const int64_t off = llabs(clock.offset - ahead);

            worst = off > worst ? off : worst;
        }

        assert(i < 200 || llabs(clock.offset - ahead) < 250);
    }

    printf("clock: %d ms off at worst\n", (int)worst);
    assert(worst <= 10);
}

static void test_wanted(void) {
    struct openrac_net_wanted w = {0};
    struct openrac_net_interest of[24] = {0};

    for (int i = 0; i < 24; i++) {
        of[i] = (struct openrac_net_interest){.there = i != 3, .distance = 10.0f * (float)i};
    }

    assert(openrac_net_wanted_update(&w, of, 24, 8, 0) == UINT32_MAX);
    memset(&w, 0, sizeof w);
    assert(openrac_net_wanted_update(&w, of, 24, 24, 0) == 0xFFFFF7); /* all have just come */
    assert(openrac_net_wanted_update(&w, of, 24, 24, 3000) == 0x1F7); /* the eight nearest */
    of[20].urgent = 1;
    of[9].distance = 79; /* hardly nearer than the eighth */
    of[23].distance = NAN;
    assert(openrac_net_wanted_update(&w, of, 24, 24, 3016) == (1u << 20 | 0xF7));
    of[20].urgent = 0;
    assert(openrac_net_wanted_update(&w, of, 24, 24, 4000) >> 20 & 1);
    assert(!(openrac_net_wanted_update(&w, of, 24, 24, 6000) >> 20 & 1));
    of[22].seen = 1, of[22].distance = 100;
    assert(openrac_net_wanted_update(&w, of, 24, 24, 7000) >> 22 & 1);
}

static int last_packet(const struct console* c, int packet, const char* bytes, size_t size) {
    return c->packet == packet && c->packet_size == size && !memcmp(c->packet_bytes, bytes, size);
}

/* The menus' and the chat's own packets, and rooms with filters and a password. */
static void test_parts(void) {
    struct console *a = &console[0], *b = &console[1];
    struct mp_advert game =
        {.mode = MODE_CONQUEST, .level = 41, .players = 1, .capacity = 4, .name = "Locked"};
    const uint8_t roles[] = {PARTY_ROLES, 7, 8};
    static uint8_t large[MP_FRAME_SEND];

    memset(&server, 0, sizeof server);
    console_init(a), console_init(b), console_init(&console[2]);
    console[2].client.events.user = NULL;
    a->client.extensions = EXT_ADMIN | EXT_INVITES;
    assert(!mp_client_packet(&a->client, PACKET_WHISPER, roles, 3)); /* no link yet */
    assert(mp_client_open(&a->client, "play.example:7200", "Al", 1));
    run(2000);
    assert(server.extensions == (EXTENSIONS | EXT_ADMIN | EXT_INVITES));
    assert(mp_client_open(&b->client, "play.example:7200", "Bea", 1));
    run(2000);
    assert(server.extensions == EXTENSIONS && a->packets == 0);
    assert(a->client.admin && a->client.protocol_min == 2 && a->client.protocol_max == 3);
    assert(!b->client.admin && !b->client.protocol_max);

    assert(mp_client_packet(&a->client, PACKET_WHISPER, (const uint8_t*)"hello", 5));
    run(500);
    assert(a->packets == 1 && last_packet(a, PACKET_WHISPER, "hello", 5) && b->packets == 0);
    /* What the client counts or keeps state of is its own. */
    assert(!mp_client_packet(&a->client, PACKET_RELAY, roles, 3));
    assert(!mp_client_packet(&a->client, PACKET_HELLO, roles, 3));
    assert(!mp_client_packet(&a->client, PACKET_PARTY, (const uint8_t*)"", 1));
    assert(!mp_client_packet(&a->client, PACKET_PARTY, NULL, 0));
    assert(
        !mp_client_packet(&a->client, -1, roles, 3) && !mp_client_packet(&a->client, 256, roles, 3)
    );
    assert(!mp_client_packet(&a->client, PACKET_WHISPER, large, sizeof large));
    assert(!mp_client_create2(&a->client, &game, large, sizeof large) && !a->client.entering);

    assert(mp_client_create2(&a->client, &game, (const uint8_t*)"rows4", 5));
    assert(!mp_client_create2(&a->client, &game, (const uint8_t*)"rows4", 5));
    /* The server has the password request but the host has not received its seats yet. */
    run(LATENCY / 2 + 16);
    assert(!a->client.room.in && !server.advert_size);
    run(500);
    assert(a->entered == 1 && a->client.room.in && mp_client_host(&a->client) == 0);
    assert(server.advert_size == MP_ADVERT_BYTES);
    assert(mp_client_list2(&b->client, (const uint8_t*)"list", 4));
    assert(!mp_client_list2(&b->client, (const uint8_t*)"list", 4)); /* too soon */
    run(500);
    assert(last_packet(b, PACKET_PARTY, "\x13list", 5));
    assert(mp_client_join2(&b->client, (const uint8_t*)"secret", 6));
    run(500);
    assert(b->client.room.in && mp_client_index(&b->client) == 1);

    /* A packet of the room waits its turn behind the room's messages. */
    assert(mp_client_packet(&b->client, PACKET_PARTY, roles, sizeof roles));
    run(500);
    assert(last_packet(b, PACKET_PARTY, (const char*)roles, sizeof roles));

    for (int i = 0; i < CONSOLES; i++) {
        mp_client_close(&console[i].client);
    }
}

/* A line that fills up: less for a minute, longer each time it comes again, up to ten. */
static void test_crowded(void) {
    static struct openrac_net_repeat t;
    uint8_t sample[48] = {0};
    int64_t now = 1000;
    uint32_t sequence = 0;
    const int64_t spared[] = {60, 240, 600, 600};

    openrac_net_repeat_reset(&t);

    for (size_t k = 0; k < sizeof spared / sizeof spared[0]; k++) {
        /* Ten good answers, then late ones. */
        for (int i = 0; i < 24; i++, now += 100) {
            size_t n = 0;

            openrac_net_put_i32(sample, &n, 7);
            openrac_net_put_i32(sample, &n, (int32_t)++sequence);
            openrac_net_repeat_add(&t, sample, sizeof sample, now - (i < 10 ? 20 : 200));
            openrac_net_repeat_confirm(&t, 7, sequence, now);

            if (openrac_net_repeat_crowded(&t, now)) {
                break;
            }
        }

        assert(openrac_net_repeat_crowded(&t, now + spared[k] * 1000 - 1));
        assert(!openrac_net_repeat_crowded(&t, now + spared[k] * 1000));
        now += spared[k] * 1000;
    }
}

/* What CREATE2 and JOIN2 carry for a room of the campaign. */
static size_t campaign_head(uint8_t out[64]) {
    size_t at = 0;

    openrac_net_put_u8(out, &at, 1);
    openrac_net_put_text(out, &at, MP_COOP_FAMILY);
    openrac_net_put_u8(out, &at, 1);

    return at;
}

/* A room that plays the campaign: its own messages alone, whatever led into it. */
static void test_campaign(void) {
    static const uint8_t everybody[] = {0, 31, 63, 0, 0, 255, 255};
    struct console *a = &console[0], *b = &console[1];
    const struct mp_coop_advert advert = {.level = 26, .difficulty = 2, .mission = 0x103};
    struct mp_coop_advert read;
    uint8_t rest[64], join[64], bytes[MP_COOP_STATE_MOST + 1];
    size_t size = campaign_head(rest), joins = campaign_head(join);

    /* The advert, and broken ones. */
    mp_coop_advert_write(&advert, bytes);
    assert(!memcmp(bytes, "\1\32\2\1\3", MP_COOP_ADVERT_BYTES));
    assert(mp_coop_advert_read(&read, bytes, MP_COOP_ADVERT_BYTES));
    assert(read.level == 26 && read.difficulty == 2 && read.mission == 0x103);
    assert(!mp_coop_advert_read(&read, bytes, MP_COOP_ADVERT_BYTES - 1));

    for (int k = 0; k < 4; k++) {
        static const uint8_t bad[] = {2, 20, 36, 5};

        mp_coop_advert_write(&advert, bytes);
        bytes[k < 2 ? k : k - 1] = bad[k];
        assert(!mp_coop_advert_read(&read, bytes, MP_COOP_ADVERT_BYTES));
    }

    openrac_net_put_u8(rest, &size, 4);
    openrac_net_put_text(rest, &size, "Shaar");
    openrac_net_put_bytes(rest, &size, everybody, 5);
    openrac_net_put_text(rest, &size, "");
    openrac_net_put_u8(join, &joins, 0);
    openrac_net_put_text(join, &joins, "ABCD");
    openrac_net_put_i32(join, &joins, 0);
    openrac_net_put_text(join, &joins, "");

    memset(&server, 0, sizeof server);
    server.samples = 1;
    console_init(a), console_init(b), console_init(&console[2]);
    console[2].client.events.user = NULL;
    assert(mp_client_open(&a->client, "play.example:7200", "Al", 1));
    run(2000);

    /* A server without such rooms would end the link: it is not asked. */
    assert(a->client.phase == MP_READY && !a->client.campaigns);
    assert(!mp_client_create_coop(&a->client, &advert, rest, size));
    assert(!mp_client_join2(&a->client, join, joins));
    assert(!mp_client_list2(&a->client, join, campaign_head(join)));
    assert(server.extensions & EXT_CAMPAIGN);
    mp_client_close(&a->client);

    memset(&server, 0, sizeof server);
    server.samples = server.campaigns = 1;
    console_init(a);
    assert(mp_client_open(&a->client, "play.example:7200", "Al", 1));
    assert(mp_client_open(&b->client, "play.example:7200", "Bea", 1));
    run(2000);
    assert(a->client.campaigns && b->client.campaigns);
    assert(!mp_client_create_coop(&a->client, &(struct mp_coop_advert){.level = 41}, rest, size));
    assert(mp_client_create_coop(&a->client, &advert, rest, size));
    run(500);
    assert(a->client.room.in && a->client.room.campaign && a->client.room.capacity == 4);
    mp_coop_advert_write(&advert, bytes);
    assert(server.advert_size == 5 && !memcmp(server.advert, bytes, 5));

    /* An invitation says nothing about the room; the server's seats do. */
    assert(mp_client_invited(&b->client));
    s_join(link_of(b));
    run(500);
    assert(b->client.room.in && b->client.room.campaign && !b->client.asked);

    /* Each channel with its sizes, to one or to everybody. */
    static const struct {
        int channel, to, least, most;
    } CHANNELS[] =
        {{MP_COOP_INPUT, -1, 16, 420},
         {MP_COOP_CONTROL, -1, 4, 1024},
         {MP_COOP_CONTROL, 1, 4, 1024},
         {MP_COOP_STATE, 1, 4, 4096}};

    memset(bytes, 0x41, sizeof bytes);
    bytes[0] = 0x40;

    for (int k = 0; k < 4; k++) {
        const int channel = CHANNELS[k].channel, to = CHANNELS[k].to;

        for (int i = 0; i < 2; i++) {
            const size_t n = (size_t)(i ? CHANNELS[k].most : CHANNELS[k].least);
            const int before = b->coop;

            assert(!mp_client_coop_send(&a->client, to, channel, bytes, i ? n + 1 : n - 1));
            assert(mp_client_coop_send(&a->client, to, channel, bytes, n));
            run(500);
            assert(b->coop == before + 1 && b->coop_from == 0);
            assert(b->coop_channel == channel && b->coop_size == n);
        }
    }

    assert(!mp_client_coop_send(&a->client, 1, MP_COOP_INPUT, bytes, 20));
    assert(!mp_client_coop_send(&a->client, -1, MP_COOP_STATE, bytes, 20));
    assert(!mp_client_coop_send(&a->client, 0, MP_COOP_CONTROL, bytes, 20)); /* himself */
    assert(!mp_client_coop_send(&a->client, 3, MP_COOP_CONTROL, bytes, 20)); /* nobody */
    assert(!mp_client_coop_send(&a->client, -1, CHANNEL_ROOM_JOIN_REQUEST, bytes, 0x58));

    /* A match's messages have no place here, neither out nor in. */
    assert(!mp_client_send(&a->client, MP_RELIABLE, -1, CHANNEL_WEAPON_FIRE, bytes, 0x28));
    assert(!mp_client_relay(&a->client, 0, RELAY_OBJECT, NULL, 0, bytes, 32));

    static const struct {
        uint8_t head[4];
        size_t head_size, size;
    } BROKEN[] =
        {{{RELAY_ROOM_PACKET, 2, CHANNEL_WEAPON_FIRE}, 3, 0x28},
         {{RELAY_ROOM_PACKET, 2, MP_COOP_CONTROL}, 3, 3},
         {{RELAY_ROOM_PACKET, 2, MP_COOP_CONTROL}, 3, 1025},
         {{RELAY_ROOM_PACKET, 2, MP_COOP_INPUT}, 3, 15},
         {{RELAY_ROOM_PACKET, 2, 43}, 3, 32},
         {{RELAY_ROOM_PACKET, 0, MP_COOP_CONTROL}, 3, 32},
         {{RELAY_TYPED, MP_RELIABLE, 2, MP_COOP_CONTROL}, 4, 32},
         {{RELAY_OBJECT}, 1, 64},
         {{RELAY_KINDS}, 1, 0},
         {{RELAY_ROOM_PACKET}, 1, 0}};

    for (size_t k = 0; k < sizeof BROKEN / sizeof BROKEN[0]; k++) {
        const int before = b->coop;
        const unsigned dropped = b->client.dropped;

        s_begin(PACKET_RELAY), s_i32(a->client.session);
        s_bytes(BROKEN[k].head, BROKEN[k].head_size), s_bytes(bytes, BROKEN[k].size);
        s_send(link_of(b));
        run(300);
        assert(b->coop == before && b->client.dropped == dropped + 1 && b->client.room.in);
    }

    /* One who is not in the room. */
    s_begin(PACKET_RELAY), s_i32(999), s_u8(RELAY_ROOM_PACKET), s_u8(2), s_u8(MP_COOP_CONTROL);
    s_bytes(bytes, 32), s_send(link_of(b));
    run(300);
    assert(b->coop == 8 && !b->messages && !b->created);

    /* The host plays something else, then starts. A guest may do neither. */
    const struct mp_coop_advert next = {.level = 27, .difficulty = 4, .mission = 1};

    assert(!mp_client_coop_advert(&b->client, &next) && !mp_client_started(&b->client, 1));
    assert(mp_client_coop_advert(&a->client, &next) && mp_client_started(&a->client, 1));
    run(300);
    assert(server.advert_size == 5 && server.advert[1] == 27 && a->client.room.started);

    /* A dropped link comes back into the same kind of room. */
    b->client.stream->broken = 1;
    run(200);
    assert(!mp_client_coop_send(&b->client, -1, MP_COOP_INPUT, bytes, 32));
    run(8000);
    assert(server.resumes == 1 && b->client.room.in && b->client.room.campaign);
    assert(mp_client_coop_send(&b->client, -1, MP_COOP_CONTROL, bytes, 32));
    run(500);
    assert(a->coop == 1 && a->coop_from == 1);
    assert(mp_client_leave(&b->client));
    run(500);
    assert(!b->client.room.in && !b->client.room.campaign);

    /* A room too large for a campaign is left at once by everybody, and said to be none. */
    server.capacity = 5;
    b->refused = 0;
    assert(mp_client_invited(&b->client));
    s_join(link_of(b));
    run(1500);
    assert(!b->client.room.in && !b->client.entering && b->refused == ERROR_PARTY_NOT_FOUND + 1);
    assert(!server.members);
    mp_client_close(&a->client);
    mp_client_close(&b->client);
}

/* A console with the campaign's room, logged in. */
static void room_open(int n, const char* name) {
    struct console* c = &console[n];

    console_init(c);
    coop_room_init(&c->room);
    c->in_rooms = 1;
    assert(mp_client_open(&c->client, "play.example:7200", name, 1));
}

/* The next start of a console, checked against what the others were told. */
static struct rac4_coop_plan started(int n) {
    struct rac4_coop_plan plan;

    assert(coop_room_take_start(&console[n].room, &plan) && console[n].room.playing);
    assert(!coop_room_take_start(&console[n].room, &plan));
    assert(plan.own == n);

    return plan;
}

/* What the host chooses reaches everybody, READY counts for that alone, and all start together. */
static void test_campaign_room(void) {
    static const uint8_t everybody[] = {0, 31, 63, 0, 0, 255, 255};
    struct coop_room *a = &console[0].room, *b = &console[1].room, *c = &console[2].room;
    struct mp_client* const host = &console[0].client;
    struct coop_room_plan plan =
        {.level = 26, .mission = 3, .difficulty = 2, .slot = 1, .access = COOP_ROOM_CODE};
    const struct mp_coop_advert advert = {.level = 26, .difficulty = 2, .mission = 3};
    uint8_t rest[64], bytes[MP_COOP_STATE_MOST];
    size_t size = campaign_head(rest);
    int from, channel;

    openrac_net_put_u8(rest, &size, 4);
    openrac_net_put_text(rest, &size, "Shaar");
    openrac_net_put_bytes(rest, &size, everybody, 5);
    openrac_net_put_text(rest, &size, "");
    memset(&server, 0, sizeof server);
    server.samples = server.campaigns = 1;
    room_open(0, "Al"), room_open(1, "Bea"), room_open(2, "Cy");
    run(2000);
    coop_room_plan_new(a, &plan);
    assert(mp_client_create_coop(host, &advert, rest, size));
    run(500);
    assert(a->in && a->own == 0 && a->host == 0 && a->known && coop_room_can_start(a));

    /* A newcomer learns the plan, and the start waits for him. */
    coop_room_skin(b, 8);
    assert(mp_client_invited(&console[1].client));
    s_join(link_of(&console[1]));
    run(600);
    assert(b->own == 1 && b->known && !memcmp(&b->plan, &plan, sizeof plan));
    assert(a->seat[1].skin == 8 && !coop_room_can_start(a) && !coop_room_start(a, now_ms));
    coop_room_ready(b, 1);
    run(500);
    assert(coop_room_is_ready(a, 1) && coop_room_can_start(a) && !coop_room_can_start(b));

    /* Another choice takes READY back everywhere. A guest has none, nor is a broken one taken. */
    assert(!coop_room_change(b, &plan));
    plan.level = 36;
    assert(!coop_room_change(a, &plan));
    plan.level = 27, plan.mission = -1;
    assert(coop_room_change(a, &plan) && !coop_room_can_start(a));
    run(500);
    assert(b->plan.level == 27 && b->plan.mission == -1 && !coop_room_is_ready(b, 1));
    assert(server.advert[1] == 27 && server.advert[3] == 0xFF && server.advert[4] == 0xFF);

    /* Everybody counts, and begins with the same plan. */
    coop_room_ready(b, 1);
    run(500);
    assert(coop_room_start(a, now_ms));
    run(500);
    assert(coop_room_countdown(a, now_ms) > 2000 && coop_room_countdown(b, now_ms) > 2000);
    assert(!coop_room_change(a, &plan));
    run(3200);

    const struct rac4_coop_plan one = started(0), two = started(1);

    assert(one.level == 27 && one.mission == -1 && one.slot == 1 && one.seats == 3 && !one.host);
    /* The campaign counts its looks in another way, and has not all of them. */
    assert(one.look[0] == 0 && one.look[1] == 14 && two.look[1] == 14);
    assert(coop_room_look(0) == 0 && coop_room_look(1) == -1 && coop_room_look(19) == -1);
    assert(coop_room_look(-1) == -1 && coop_room_look(200) == -1 && coop_room_look(18) == 12);
    assert(two.level == 27 && two.mission == -1 && two.slot == 1 && two.seats == 3 && !two.host);
    assert(two.difficulty == 2 && coop_room_here(a) == 3 && host->room.started);

    /* The game's messages wait for it in their order, and the room's stay out of them. */
    memset(bytes, 5, sizeof bytes);
    assert(mp_client_coop_send(host, -1, MP_COOP_INPUT, bytes, 20));
    assert(mp_client_coop_send(host, 1, MP_COOP_STATE, bytes, 4000));
    assert(mp_client_coop_send(host, 1, MP_COOP_CONTROL, bytes, 4));
    run(500);
    assert(coop_room_receive(b, &from, &channel, bytes) == 20 && !from && channel == 40);
    assert(coop_room_receive(b, &from, &channel, bytes) == 4000 && !from && channel == 42);
    assert(coop_room_receive(b, &from, &channel, bytes) == 4 && !from && channel == 41);
    assert(!coop_room_receive(b, &from, &channel, bytes) && !b->kept && !b->last);

    /* A late one comes straight into the running game. */
    assert(mp_client_invited(&console[2].client));
    s_join(link_of(&console[2]));
    run(800);
    assert(c->own == 2 && started(2).seats == 7 && a->players == 7 && a->seat[2].playing);

    /* Whose game ended by itself asks to come back with READY. */
    coop_room_ended(b);
    run(400);
    assert(b->in && !b->playing && !a->seat[1].playing);
    coop_room_ready(b, 1);
    run(600);
    assert(started(1).level == 27 && !b->seat[1].ready);

    /* A lost link: the seat is not here until it is back. */
    console[1].client.stream->broken = 1;
    run(300);
    assert(!(coop_room_here(b) & 2u));
    run(8000);
    assert(server.resumes == 1 && b->playing && coop_room_here(b) == 7);

    /* The host leaves: the campaign goes on under the next, and the room stays open for more. */
    assert(mp_client_leave(host));
    run(600);
    assert(!a->in && !a->playing && b->host == 1 && c->host == 1 && b->playing);
    assert(coop_room_here(b) == 6 && c->plan.level == 27);
    assert(mp_client_invited(host));
    s_join(link_of(&console[0]));
    run(800);
    assert(started(0).seats == 7 && a->host == 1);

    /* After the game the room is there again. Its next host has no saved game of the last. */
    coop_room_ended(a), coop_room_ended(b), coop_room_ended(c);
    run(500);
    assert(!console[1].client.room.started && !coop_room_can_start(b));
    assert(mp_client_leave(&console[1].client));
    run(600);
    assert(!b->in && a->host != 1 && c->host == a->host);
    assert(a->plan.slot == -1 && c->plan.slot == -1 && a->plan.level == 21 && c->plan.level == 21);

    for (int n = 0; n < CONSOLES; n++) {
        mp_client_close(&console[n].client);
        console[n].in_rooms = 0;
    }
}

/* A room of 24: the settings of slots 10 to 23 come beside the object, or it is not taken. */
static void test_wide(void) {
    struct console *a = &console[0], *b = &console[1];
    struct mp_advert game =
        {.mode = MODE_DEATHMATCH, .level = 44, .players = 1, .capacity = 24, .name = "Many"};

    enum {
        ROWS = MP_ROOM_MAX - MP_DISC_SLOTS
    };

    memset(&server, 0, sizeof server);
    console_init(a), console_init(b), console_init(&console[2]);
    console[2].client.events.user = NULL;
    assert(mp_client_open(&a->client, "play.example:7200", "Al", 1));
    assert(mp_client_open(&b->client, "play.example:7200", "Bea", 1));
    run(2000);
    assert(mp_client_create(&a->client, &game));
    run(500);
    assert(a->client.room.in && a->client.room.capacity == 24);

    const int settings = mp_objects_create(&a->objects, OBJECT_GAME_SETTINGS);

    settings_fill(a->memory[settings], 1);
    a->memory[settings][SETTINGS_PLAYERS] = 2;
    memset(a->wide + ROWS * WIDE_CLIENTS_AT, 0xFF, ROWS);
    memset(a->wide + ROWS * WIDE_TEAMS_AT, 0xFF, ROWS);
    memset(a->wide + ROWS * WIDE_SKINS_AT, 0xFF, ROWS);
    a->wide[ROWS * WIDE_CLIENTS_AT + 7] = 1; /* slot 17 */
    a->wide[ROWS * WIDE_TEAMS_AT + 7] = 17;
    memcpy(a->wide + ROWS * WIDE_NAMES_AT + 16 * 7, "Bea", 4);

    /* A room that changes while somebody joins is asked again, not for ever. */
    server.changing = 9;
    assert(mp_client_join(&b->client, "ABCD"));
    run(3000);
    assert(server.changing == 5 && b->refused == ERROR_POLICY_CHANGED + 1 && !b->client.entering);
    b->refused = 0;
    server.changing = 3;
    assert(mp_client_join(&b->client, "ABCD"));
    run(2000);
    assert(!b->refused && b->client.room.in);
    assert(mp_client_leave(&b->client));
    run(500);
    assert(mp_client_join(&b->client, "ABCD"));
    run(500);
    mp_objects_send_all(&a->objects, b->client.session);
    run(1000);
    assert(b->created == 1 && !memcmp(b->wide, a->wide, sizeof a->wide));
    assert(b->client.slot_client[17] == 1 && a->client.slot_client[17] == 1);
    assert(mp_client_sender(&a->client, b->client.session).slots == 1u << 17);

    /* A guest knows from the settings that the match runs. */
    assert(!b->client.room.started);
    a->memory[settings][SETTINGS_STATES] = SLOT_STARTED;
    memset(a->memory[settings] + SETTINGS_MAP_AT, 0xFF, 4);
    run(300);
    assert(!b->client.room.started);
    memset(a->memory[settings] + SETTINGS_MAP_AT, 1, 4);
    run(300);
    assert(b->client.room.started && !a->client.room.started);

    /* A change in a row past ten alone goes out too. */
    a->wide[ROWS * WIDE_STATES_AT + 7] = SLOT_READY;
    run(500);
    assert(b->wide[ROWS * WIDE_STATES_AT + 7] == SLOT_READY);

    /* The player in slot 17 speaks for it and for no other. */
    uint8_t fire[0x28] = {0};
    const int before = a->messages;
    const unsigned dropped = a->client.dropped;

    fire[2] = 17;
    assert(mp_client_send(&b->client, MP_RELIABLE, -1, CHANNEL_WEAPON_FIRE, fire, sizeof fire));
    fire[2] = 1;
    assert(mp_client_send(&b->client, MP_RELIABLE, -1, CHANNEL_WEAPON_FIRE, fire, sizeof fire));
    run(500);
    assert(a->messages == before + 1 && a->client.dropped == dropped + 1);

    /* Broken rows, and an object whose rows are missing or another's. */
    const int32_t id = a->objects.row[settings].id;
    const int32_t head[4] = {id, OBJECT_GAME_SETTINGS, 0, 0};
    uint8_t rows[MP_SETTINGS_WIDE];

    for (int k = 0; k < 6; k++) {
        const int at[] =
            {ROWS * WIDE_CLIENTS_AT,
             ROWS * WIDE_TEAMS_AT,
             ROWS * WIDE_STATES_AT,
             ROWS * WIDE_SKINS_AT,
             ROWS * WIDE_RANKS_AT + 3};

        memcpy(rows, a->wide, sizeof rows);

        if (k < 5) {
            rows[at[k]] = k == 4 ? 0x7F : 24;
            rows[ROWS * WIDE_RANKS_AT + 2] = k == 4 ? 0x80 : 0;
        } else {
            memset(rows, 'x', 16);
        }

        const unsigned refused = b->client.dropped;

        assert(mp_client_relay(&a->client, 0, RELAY_WIDE_SETTINGS, &id, 1, rows, sizeof rows));
        assert(mp_client_relay(
            &a->client, 0, RELAY_OBJECT, head, 4, a->memory[settings], GAME_SETTINGS_BYTES
        ));
        run(200);
        assert(b->client.dropped == refused + 2);
    }

    for (size_t n = 0; n < 2; n++) {
        const int32_t other = id + (n ? 1 : 0);
        const unsigned refused = b->client.dropped;

        assert(mp_client_relay(
            &a->client, 0, RELAY_WIDE_SETTINGS, &other, 1, a->wide, sizeof a->wide - 1 + n
        ));
        assert(mp_client_relay(
            &a->client, 0, RELAY_OBJECT, head, 4, a->memory[settings], GAME_SETTINGS_BYTES
        ));
        run(200);
        assert(b->client.dropped == refused + 2 - n);
    }

    /* A guest has no settings to send. */
    const unsigned refused = a->client.dropped;

    assert(mp_client_relay(&b->client, 0, RELAY_WIDE_SETTINGS, &id, 1, a->wide, sizeof a->wide));
    run(200);
    assert(a->client.dropped == refused + 1);

    for (int i = 0; i < CONSOLES; i++) {
        mp_client_close(&console[i].client);
    }
}

int main(void) {
    test_ids();
    test_checks();
    test_broken_frames();
    test_play();
    test_samples(0);
    test_samples(1);
    test_compact();
    test_wanted();
    test_clock();
    test_parts();
    test_wide();
    test_campaign();
    test_campaign_room();
    test_crowded();
    puts("rac4_mp: ok");
    return 0;
}
