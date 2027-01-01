/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See mp_client.h. A frame that does not hold what its packet says changes nothing: a room's roster
 * is read whole into `pending` before the room takes it. */
#include "mp_client.h"

#include <stdlib.h>
#include <string.h>

#include "../../common/lib/mp_text.h"
#include "openrac/game_host.h"
#include "openrac/host_env.h"
#include "openrac/player_login.h"
#include "rac4_version.h"

typedef openrac_net_reader reader;

#define CONNECT_WAIT_MS 3000
#define LOGIN_GIVE_UP_MS 15000
/* The server hears from a client at least every KEEP_ALIVE_MS; it is lost after this silence, while
 * the game keeps reading. */
#define SERVER_SILENT_MS 20000
#define JOIN_TRIES 4
#define JOIN_AGAIN_MS 250
#define ENTER_CREATE 2 /* A join sets entering to 1. Only the creator has an advert to send. */
#define PUMP_GAP_MS 1000
#define LIST_MIN_MS 2000
/* A lost link's seat is held by the server for two minutes. */
#define RESUME_MS 120000
#define RESUME_RETRY_MS 2000
#define CLOCK_FIRST_MS 500 /* The server takes two TIMEs a second and closes a link that floods. */
/* Each movement packet carries input no other one has, so a burst keeps this many of a player
 * instead of only the newest. More is over half a second old. */
#define MOVEMENT_BACKLOG 32
/* With more players a packet for each tick is too many, unless each says whose he wants. */
#define SPARE_PLAYERS 8
#define SECURE_OFFER_BYTES 81 /* PACKET_SECURE_UDP: version, extensions, session, keys */
#define MP_PACKET_SEND (MP_FRAME_SEND - 64)
/* PARTY_CREATE2, JOIN2 and RESERVED: the version of the rules, and masks that let everybody in. */
#define MP_POLICY_VERSION 1
#define MP_EVERY_PLATFORM 31
#define MP_EVERY_INPUT 63
#define ROOM_VOICE 4         /* a flag of a room: its players may talk */
#define TIME_ANSWER_BYTES 16 /* the time asked with, and the server's */
#define MP_RELAY_WORDS 4     /* The most words before a relay's bytes. */
#define ACK_MS 1000          /* A source this long silent has nothing left to confirm. */
/* What HELLO asks for: secure datagrams with movement and its repeats, private rooms and filters.
 * A resume compares it, so it never changes. */
#define EXTENSIONS                                                                                 \
    (EXT_SECURE_UDP | EXT_RELAY_STATE | EXT_FILTERS | EXT_ROOMS | EXT_STATE_REPEAT                 \
     | EXT_STATE_COMPACT | EXT_CAMPAIGN)
/* The channels whose messages are of no use after a broken link: movement and what goes with a
 * moment of it. */
#define MOMENTARY                                                                                  \
    (1u << CHANNEL_PLAYER_STATE_CHANGE | 1u << CHANNEL_VEHICLE_UPDATE                              \
     | 1u << CHANNEL_PLAYER_STATE_STREAM | 1u << CHANNEL_HIT_CLAIM | 1u << CHANNEL_WEAPON_FIRE     \
     | 1u << CHANNEL_KNOCKBACK | 1u << CHANNEL_TALKING_FLAG)

#define TELL(c, event, ...)                                                                        \
    do {                                                                                           \
        if ((c)->events.event) {                                                                   \
            (c)->events.event((c)->events.user, ##__VA_ARGS__);                                    \
        }                                                                                          \
    } while (0)

static void link_lost(struct mp_client* c);
/* The two kinds of game publish separate adverts after the host gets its seats. */
static void send_advert(struct mp_client* c);
static int send_coop_advert(struct mp_client* c);

/* ---- Writing ---- */

/* Begins a frame. A client whose server stopped reading ends here, not in a lost message. */
static int begin(struct mp_client* c, int packet, int opcode) {
    if (c->stream == NULL || c->out_len > MP_OUT_BYTES - MP_FRAME_SEND) {
        return 0;
    }

    c->frame = c->out_len;
    c->out_len += 4;
    openrac_net_put_u8(c->out, &c->out_len, packet);

    if (opcode >= 0) {
        openrac_net_put_u8(c->out, &c->out_len, opcode);
    }

    return 1;
}

static void put_u8(struct mp_client* c, int v) {
    openrac_net_put_u8(c->out, &c->out_len, v);
}

static void put_i32(struct mp_client* c, int32_t v) {
    openrac_net_put_i32(c->out, &c->out_len, v);
}

static void put_bytes(struct mp_client* c, const void* p, size_t n) {
    openrac_net_put_bytes(c->out, &c->out_len, p, n);
}

static void put_text(struct mp_client* c, const char* s) {
    openrac_net_put_text(c->out, &c->out_len, s);
}

static int end(struct mp_client* c) {
    openrac_net_put_length(c->out, c->frame, c->out_len);

    if (c->out[c->frame + 4] == PACKET_RELAY) {
        openrac_net_replay_sent(&c->replay, c->out + c->frame + 4, c->out_len - c->frame - 4, 0);
    }

    return 1;
}

static void flush(struct mp_client* c) {
    size_t sent = 0;

    while (c->stream && sent < c->out_len) {
        const int n =
            openrac_net_pulse_write(&c->pulse, c->stream, c->out + sent, c->out_len - sent);

        if (n == 0) {
            link_lost(c);
            return;
        }

        if (n < 0) {
            break;
        }

        sent += (size_t)n;
        c->traffic.stream_out += (uint64_t)n;
    }

    memmove(c->out, c->out + sent, c->out_len - sent);
    c->out_len -= sent;
}

/* ---- The link ---- */

static void queue_clear(struct mp_client* c) {
    c->edits++;

    while (c->first) {
        struct mp_queued* next = c->first->next;

        free(c->first);
        c->first = next;
    }

    c->last = NULL;
    c->queued = 0;
}

static void unlink_queued(struct mp_client* c, struct mp_queued* before) {
    struct mp_queued* q = before ? before->next : c->first;

    *(before ? &before->next : &c->first) = q->next;

    if (c->last == q) {
        c->last = before;
    }

    c->queued -= q->size;
}

static int momentary(const struct mp_queued* q) {
    return q->channel >= 0 && (MOMENTARY >> q->channel & 1);
}

/* The link is gone. What only it could follow up goes: moments of a match, and changes of the room,
 * which the resume brings whole. The rest stays, as the server does not send it again. */
static void queue_keep_lasting(struct mp_client* c) {
    struct mp_queued* before = NULL;

    c->edits++;

    for (struct mp_queued *q = c->first, *next; q; q = next) {
        next = q->next;

        if (q->packet == PACKET_PARTY || momentary(q)) {
            unlink_queued(c, before);
            free(q);
        } else {
            before = q;
        }
    }
}

/* Samples of another match, or of another link, tell nothing. */
static void state_clear(struct mp_client* c) {
    memset(c->state.from, 0, sizeof c->state.from);
    openrac_net_repeat_reset(&c->state.repeat);
}

static void state_close(struct mp_client* c) {
    c->state.granted = c->state.repeats = c->state.compact = c->state.one_way = 0;
    c->state.match = (struct openrac_net_match){0};
    state_clear(c);
}

/* Closes the stream alone. The worker ends first. */
static void hang_up(struct mp_client* c) {
    openrac_net_pulse_stop(&c->pulse);

    if (c->stream) {
        openrac_transport_close(c->stream);
    }

    c->stream = NULL;
    c->phase = MP_CLOSED;
    c->in_len = c->out_len = 0;
    c->clock.probe = 0;
    state_close(c);
}

static void room_clear(struct mp_client* c) {
    memset(&c->room, 0, sizeof c->room);
    memset(&c->pending, 0, sizeof c->pending);
    memset(c->slot_client, 0xFF, sizeof c->slot_client);
    c->entering = 0;
    queue_clear(c);
    openrac_net_replay_forget(&c->replay);
}

/* Ends the link for good and says why. */
static void give_up(struct mp_client* c, int reason) {
    const int was_in = c->room.in;

    hang_up(c);
    memset(&c->resume, 0, sizeof c->resume);
    memset(&c->clock, 0, sizeof c->clock);
    room_clear(c);
    c->session = 0;

    if (was_in) {
        TELL(c, left, 0);
    }

    TELL(c, closed, reason);
}

/* A link that broke: a room's seat is asked back for a while, anything else is over. */
static void link_lost(struct mp_client* c) {
    if (!c->resume.until) {
        if (!c->resume.armed || c->phase != MP_READY || !c->room.in) {
            give_up(c, -1);
            return;
        }

        c->resume.until = openrac_net_ms() + RESUME_MS;
    }

    hang_up(c);
    queue_keep_lasting(c);
    c->resume.sent = 0;
    c->resume.retry = openrac_net_ms() + RESUME_RETRY_MS;
}

/* Queue the greeting. The pump advances the dial and handshake before it can go out. */
static int start_connect(struct mp_client* c) {
    memset(&c->traffic, 0, sizeof c->traffic);
    c->stream = openrac_transport_start(
        c->host,
        c->port,
        CONNECT_WAIT_MS,
        c->resume.until ? NULL : openrac_env_string("OPENRAC_PLAIN_SERVER"),
        &c->ticket
    );

    if (!c->stream) {
        return 0;
    }

    /* A replacement server never sees the token. */
    if (c->resume.until) {
        openrac_transport_expect_key(c->stream, c->resume.key);
    }

    c->in_len = c->out_len = 0;
    c->opened = c->heard = c->pumped = openrac_net_ms();
    c->alive = 0;
    c->phase = MP_GREETING;
    begin(c, PACKET_HELLO, -1);
    put_text(c, MP_VERSION);
    put_text(c, c->name);
    put_u8(
        c,
        CLIENT_RESUMES | CLIENT_SLOTS | CLIENT_KEEPS_ALIVE | CLIENT_KEYS | CLIENT_POLICY
            | CLIENT_CHAT | CLIENT_EXTENDED | (c->integrity ? CLIENT_INTEGRITY : 0)
    );
    put_u8(c, RELAY_PROTOCOL >> 8);
    put_u8(c, RELAY_PROTOCOL);
    put_text(c, openrac_build_commit());
    put_u8(c, RAC4_DISC);
    put_u8(c, MP_ROOM_LIMIT);
    put_text(c, "none"); /* mp_client_open refused a game with mods */
    put_i32(c, EXTENSIONS | c->extensions);
    end(c);

    return 1;
}

void mp_client_init(struct mp_client* c, const struct mp_events* events) {
    memset(c, 0, sizeof *c);
    c->pulse = (openrac_net_pulse)OPENRAC_NET_PULSE_INIT;
    c->events = *events;
    c->replay.momentary = MOMENTARY;
    memset(c->slot_client, 0xFF, sizeof c->slot_client);
    c->state.wanted = UINT32_MAX;
}

/* Start a login. The pump reports a failed connection through the closed event. */
int mp_client_open(struct mp_client* c, const char* address, const char* name, int locals) {
    if (c->phase != MP_CLOSED || c->resume.until || locals < 1 || locals > MP_LOCAL_MAX
        || openrac_game_online_mod(0).id) {
        return 0;
    }

    memcpy(c->port, "7177", 5);

    if (!openrac_net_split_address(address, c->host, sizeof c->host, c->port, sizeof c->port)) {
        return 0;
    }

    size_t n = strlen(name);

    n = n < sizeof c->name ? n : sizeof c->name - 1;
    memcpy(c->name, name, n);
    c->name[n] = 0;
    c->locals = locals;

    return start_connect(c);
}

void mp_client_close(struct mp_client* c) {
    if (c->room.in && begin(c, PACKET_PARTY, PARTY_LEAVE)) {
        end(c);
    }

    /* A flush may lose the link, which would ask the seat back. */
    memset(&c->resume, 0, sizeof c->resume);
    room_clear(c);

    if (c->stream && c->out_len) {
        openrac_net_pulse_write(&c->pulse, c->stream, c->out, c->out_len);
    }

    hang_up(c);
    openrac_transport_forget(&c->ticket);
    memset(&c->clock, 0, sizeof c->clock);
    openrac_net_replay_reset(&c->replay);
    c->session = c->account = 0;

    for (int i = 0; i < MP_ROOM_MAX; i++) {
        free(c->state.notes[i]);
        c->state.notes[i] = NULL;
    }
}

/* ---- The login ---- */

static void login_ready(struct mp_client* c, int32_t account) {
    c->account = account;
    c->phase = MP_READY;

    /* The client says it resumes, so 5 s of silence loses its seat: the worker runs from here on,
     * before any load. */
    openrac_net_pulse_start(&c->pulse, c->stream, c->out_len != 0);
    TELL(c, ready);
}

static int same_peer(const struct mp_client* c) {
    const char* key = openrac_transport_peer_key(c->stream);

    return key && openrac_transport_secure(c->stream) && !strcmp(key, c->resume.key);
}

/* PACKET_UDP: a token and a port this client has no use for, the features, then what was asked for:
 * the resume token, the digest of the server's rules, on a resume how many of our relays the server
 * had, and the offer byte. */
static void on_offer(struct mp_client* c, reader r) {
    char policy[65] = "";
    int offer = 0;

    if (c->phase != MP_OFFER || r.n < 13) {
        give_up(c, ERROR_SESSION_INVALID);
        return;
    }

    r.p += 12;
    r.n -= 12;
    c->features = openrac_net_read_u8(&r);

    if (c->resume.until && c->resume.repeats
        && r.n == OFFER_RESUME_BYTES + OFFER_POLICY_BYTES + 4 + 1) {
        reader count = {r.p + r.n - 5, 4};

        c->resume.delivered = (uint32_t)openrac_net_read_i32(&count);
        offer = r.p[r.n - 1];
        r.n -= 5;
    } else if (
        r.n == OFFER_RESUME_BYTES + 1 || r.n == OFFER_RESUME_BYTES + OFFER_POLICY_BYTES + 1
    ) {
        offer = r.p[--r.n];
    }

    const uint8_t* token = r.n >= OFFER_RESUME_BYTES ? r.p : NULL;

    if (r.n > OFFER_RESUME_BYTES) {
        reader rest = {r.p + OFFER_RESUME_BYTES, r.n - OFFER_RESUME_BYTES};

        if (!openrac_net_read_field(&rest, policy, sizeof policy) || rest.n) {
            give_up(c, ERROR_SESSION_INVALID);
            return;
        }
    }

    c->offer = offer;

    const char* key = openrac_transport_peer_key(c->stream);
    const int secure = key && strlen(key) == 64 && openrac_transport_secure(c->stream);

    if (policy[0] && key && !(c->events.rules && c->events.rules(c->events.user, key, policy))) {
        give_up(c, ERROR_POLICY_CHANGED);
        return;
    }

    if (c->resume.until) {
        if (!token || !(offer & OFFER_RECONNECT) || !same_peer(c)) {
            give_up(c, ERROR_RESUME_REFUSED);
            return;
        }

        if (!c->resume.sent) {
            c->resume.sent = 1;
            c->phase = MP_RESUMING;
            begin(c, PACKET_PARTY, PARTY_RESUME);
            put_text(c, c->room.code);
            put_i32(c, c->resume.session);
            put_bytes(c, c->resume.token, sizeof c->resume.token);

            if (c->resume.repeats) {
                put_i32(c, (int32_t)c->replay.received);
            }

            end(c);
            return;
        }

        /* The second offer is the held session's own, with its token. */
        if (c->session != c->resume.session || memcmp(token, c->resume.token, OFFER_RESUME_BYTES)) {
            give_up(c, ERROR_RESUME_REFUSED);
            return;
        }

        c->phase = MP_READY;
        openrac_net_pulse_start(&c->pulse, c->stream, c->out_len != 0);
        return;
    }

    if (token && secure && (offer & OFFER_RECONNECT)) {
        memcpy(c->resume.token, token, sizeof c->resume.token);
        memcpy(c->resume.key, key, sizeof c->resume.key);
        c->resume.session = c->session;
        c->resume.armed = 1;
        c->resume.repeats = 0;
        openrac_net_replay_reset(&c->replay);
    }

    if ((c->features & FEATURE_KEYS) && openrac_transport_secure(c->stream)) {
        c->phase = MP_CHALLENGE;
        begin(c, PACKET_ACCOUNT, ACCOUNT_BEGIN);
        end(c);
    } else if (openrac_player_signed()) {
        /* The launcher's proof never goes to a server that takes none. */
        give_up(c, ERROR_SESSION_INVALID);
    } else {
        login_ready(c, 0);
    }
}

/* TIME: this client's own question and the server's clock. A server that measures its players adds
 * 8 bytes, which go back after a -1, and may add the pings of the room after them. */
static void on_time(struct mp_client* c, reader r) {
    const reader whole = r;

    if (r.n >= TIME_ANSWER_BYTES + 8 && begin(c, PACKET_TIME, -1)) {
        put_i32(c, -1);
        put_i32(c, -1);
        put_bytes(c, r.p + TIME_ANSWER_BYTES, 8);
        end(c);
        r.n = TIME_ANSWER_BYTES;
    }

    openrac_net_clock_reply(&c->clock, r, openrac_net_ms());

    if (whole.n > TIME_ANSWER_BYTES + 8 && c->phase == MP_READY) {
        const size_t at = TIME_ANSWER_BYTES + 8;

        TELL(c, packet, PACKET_TIME, (reader){whole.p + at, whole.n - at});
    }
}

/* One challenge, whole, goes to the launcher; its answer goes back on the same link. */
static int on_challenge(struct mp_client* c, reader r) {
    char answer[4096];
    const size_t size = (size_t)openrac_net_read_u16(&r);

    if (c->phase != MP_CHALLENGE || !size || size != r.n) {
        return 0;
    }

    const enum openrac_login_result result =
        openrac_player_answer(0, (const char*)r.p, size, answer, sizeof answer);

    if (result == OPENRAC_LOGIN_FAILED) {
        return 0;
    }

    c->phase = MP_PROOF;
    begin(c, PACKET_ACCOUNT, result == OPENRAC_LOGIN_GUEST ? ACCOUNT_GUEST : ACCOUNT_PROOF);

    if (result == OPENRAC_LOGIN_GUEST) {
        put_text(c, c->name);
    }

    put_text(c, answer);
    return end(c);
}

/* LOGGED_IN: a zero, the account (0 for a guest) and the name the server gives this player. */
static int on_logged_in(struct mp_client* c, reader r) {
    char name[sizeof c->name];

    if (c->phase != MP_PROOF || r.n < 14 || openrac_net_read_i32(&r) != 0) {
        return 0;
    }

    const int32_t account = openrac_net_read_i32(&r);

    if (account < 0 || !openrac_net_read_field(&r, name, sizeof name) || !name[0]) {
        return 0;
    }

    for (const char* p = name; *p; p++) {
        if (*p < 0x20 || *p > 0x7E) {
            return 0;
        }
    }

    /* Only a named account can keep the spelling from its local profile. */
    if (account == 0 || !mp_text_same(name, c->name)) {
        memcpy(c->name, name, sizeof name);
    }

    login_ready(c, account);

    return 1;
}

/* ---- The room ---- */

static struct mp_member* find(struct mp_room* room, int32_t session) {
    for (int i = 0; i < room->count; i++) {
        if (room->member[i].session == session) {
            return &room->member[i];
        }
    }

    return NULL;
}

const struct mp_member* mp_client_member(const struct mp_client* c, int32_t session) {
    return find((struct mp_room*)&c->room, session);
}

const struct mp_member* mp_client_member_at(const struct mp_client* c, int client) {
    for (int i = 0; client >= 0 && i < c->room.count; i++) {
        if (c->room.member[i].client == client) {
            return &c->room.member[i];
        }
    }

    return NULL;
}

int mp_client_index(const struct mp_client* c) {
    const struct mp_member* m = mp_client_member(c, c->session);

    return m ? m->client : -1;
}

int mp_client_host(const struct mp_client* c) {
    const struct mp_member* m = mp_client_member(c, c->room.host);

    return m ? m->client : -1;
}

struct mp_sender mp_client_sender(const struct mp_client* c, int32_t session) {
    const struct mp_member* m = mp_client_member(c, session);
    struct mp_sender from = {
        .client = m ? m->client : -1,
        .host = m && session == c->room.host,
        .capacity = c->room.capacity,
    };

    for (int i = 0; from.client >= 0 && i < MP_ROOM_MAX; i++) {
        from.slots |= (unsigned)(c->slot_client[i] == from.client) << i;
    }

    return from;
}

void mp_client_slots(struct mp_client* c, const uint8_t* clients, int count) {
    memset(c->slot_client, 0xFF, sizeof c->slot_client);
    memcpy(c->slot_client, clients, (size_t)(count < MP_ROOM_MAX ? count : MP_ROOM_MAX));
}

static int add_member(struct mp_room* room, int32_t session, const char* name, int client) {
    if (session <= 0 || !name[0] || room->count >= MP_ROOM_LIMIT || find(room, session)) {
        return 0;
    }

    struct mp_member* m = &room->member[room->count++];

    *m = (struct mp_member){.session = session, .client = client};
    memcpy(m->name, name, strlen(name) + 1);

    return 1;
}

static void send_again(void* user, const uint8_t* frame, size_t size) {
    struct mp_client* c = user;

    if (begin(c, frame[0], -1)) {
        put_bytes(c, frame + 1, size - 1);
        end(c);
    }
}

static void announce_kinds(struct mp_client* c, int32_t session) {
    /* A campaign's messages have no send flags. */
    if (c->room.campaign) {
        return;
    }

    mp_client_relay(c, session, RELAY_KINDS, NULL, 0, NULL, 0);
}

/* PARTY_INFO: code, host, count, a session and name each, a description, then on servers that hold
 * seats the host's epoch and who is away. */
static void on_info(struct mp_client* c, reader r) {
    struct mp_room info = {.capacity = MP_ROOM_LIMIT};
    char name[MP_NAME], description[513];

    if (!openrac_net_read_field(&r, info.code, sizeof info.code) || !info.code[0] || r.n < 5) {
        return;
    }

    info.host = openrac_net_read_i32(&r);
    const int count = openrac_net_read_u8(&r);

    if (c->room.in ? strcmp(info.code, c->room.code) != 0 : !c->entering) {
        return;
    }

    for (int i = 0; i < count; i++) {
        const int32_t session = openrac_net_read_i32(&r);

        if (!openrac_net_read_field(&r, name, sizeof name)
            || !add_member(&info, session, name, -1)) {
            return;
        }
    }

    if (!openrac_net_read_field(&r, description, sizeof description)) {
        return;
    }

    if (r.n) {
        if (r.n < 5) {
            return;
        }

        info.epoch = openrac_net_read_i32(&r);
        const int away = openrac_net_read_u8(&r);

        if (r.n != (size_t)away * 4) {
            return;
        }

        for (int i = 0; i < away; i++) {
            struct mp_member* m = find(&info, openrac_net_read_i32(&r));

            if (m) {
                m->away = 1;
            }
        }
    }

    if (find(&info, info.host) && find(&info, c->session)) {
        c->pending = info;
    }
}

/* A guest keeps what the list said of the room: he may become its host. */
static void keep_advert(struct mp_client* c) {
    memset(&c->advert, 0, sizeof c->advert);

    for (int n = 0; n < c->game_count; n++) {
        if (strcmp(c->games[n].code, c->room.code) == 0) {
            c->advert = c->games[n].advert;
        }
    }
}

/* PARTY_SLOTS: the seat of every member, which is its DME client on every console. It makes an INFO
 * whole, or gives a newcomer its seat. */
static void on_slots(struct mp_client* c, reader r) {
    struct mp_room next = c->pending.count ? c->pending : c->room;
    const int count = openrac_net_read_u8(&r);
    unsigned taken = 0;

    if (!next.count || count != next.count || r.n < (size_t)count * 5
        || r.n > (size_t)count * 5 + 2) {
        return;
    }

    for (int i = 0; i < next.count; i++) {
        next.member[i].client = -1;
    }

    for (int i = 0; i < count; i++) {
        struct mp_member* m = find(&next, openrac_net_read_i32(&r));
        const int seat = openrac_net_read_u8(&r);

        if (!m || seat >= MP_ROOM_LIMIT || (taken >> seat & 1) || m->client >= 0) {
            return;
        }

        /* A live member keeps its seat: the game's heroes hang on it. */
        const struct mp_member* before = c->room.in ? find(&c->room, m->session) : NULL;

        if (before && before->client >= 0 && before->client != seat) {
            return;
        }

        taken |= 1u << seat;
        m->client = seat;
        m->typed = before ? before->typed : 0;
    }

    if (r.n) {
        const int capacity = openrac_net_read_u8(&r);

        if (capacity < count || capacity > MP_ROOM_LIMIT) {
            return;
        }

        next.capacity = capacity;
    }

    const int entered = !c->room.in;
    const int created = entered && c->entering == ENTER_CREATE && next.host == c->session;

    /* What a room plays never changes. An invitation can lead into either kind, so the server says. */
    next.campaign = !entered ? c->room.campaign : r.n ? openrac_net_read_u8(&r) == 1 : c->asked;

    /* No room this client can play in. The server took it for a member by now. */
    if (next.campaign && (!c->campaigns || next.capacity > MP_COOP_MOST)) {
        if (begin(c, PACKET_PARTY, PARTY_LEAVE)) {
            end(c);
        }

        room_clear(c);
        TELL(c, refused, ERROR_PARTY_NOT_FOUND);
        return;
    }

    const int before = mp_client_host(c);

    /* Their LEFT is among what a broken link lost. */
    for (int i = 0; !entered && i < c->room.count; i++) {
        const struct mp_member gone = c->room.member[i];

        if (!find(&next, gone.session) && gone.session != c->session) {
            TELL(c, departed, gone.session, gone.client);
        }
    }

    next.in = 1;
    next.started = c->room.started;
    c->room = next;
    memset(&c->pending, 0, sizeof c->pending);

    if (entered && !created) {
        keep_advert(c);
    }

    c->entering = 0;

    /* The room is the answer a resumed link waited for. */
    if (c->resume.until) {
        c->resume.until = 0;
        c->resume.sent = 0;

        if (c->resume.repeats) {
            openrac_net_replay_resend(&c->replay, c->resume.delivered, send_again, c);
        }
    }

    /* A password can still be checked while CREATE2 is pending. Only the seats confirm the room. */
    if (created) {
        /* Campaigns use a different list and advert. */
        if (next.campaign) {
            send_coop_advert(c);
        } else {
            send_advert(c);
        }
    }

    announce_kinds(c, 0);

    if (entered) {
        TELL(c, entered);
    } else {
        if (before != mp_client_host(c)) {
            TELL(c, host, before, mp_client_host(c));
        }

        TELL(c, changed);
    }
}

static void on_joined(struct mp_client* c, reader r) {
    char name[MP_NAME];
    const int32_t session = openrac_net_read_i32(&r);

    if (!c->room.in || !openrac_net_read_field(&r, name, sizeof name) || r.n > 1) {
        return;
    }

    if (r.n) {
        const int seat = openrac_net_read_u8(&r);

        if (seat >= c->room.capacity || mp_client_member_at(c, seat)
            || !add_member(&c->room, session, name, seat)) {
            return;
        }

        announce_kinds(c, session);
        TELL(c, changed);
    } else {
        /* The seat follows in PARTY_SLOTS. */
        struct mp_room next = c->room;

        if (add_member(&next, session, name, -1)) {
            c->pending = next;
        }
    }
}

static void remove_member(struct mp_room* room, int32_t session) {
    struct mp_member* m = find(room, session);

    if (m) {
        const int i = (int)(m - room->member);

        room->count--;
        memmove(m, m + 1, (size_t)(room->count - i) * sizeof *m);
    }
}

static void on_left(struct mp_client* c, int32_t session) {
    const struct mp_member* m = mp_client_member(c, session);

    remove_member(&c->pending, session);

    if (!m || session == c->session) {
        return;
    }

    const int client = m->client;

    remove_member(&c->room, session);
    TELL(c, departed, session, client);
    TELL(c, changed);
}

static void on_host(struct mp_client* c, reader r) {
    const int32_t session = openrac_net_read_i32(&r);
    const int32_t epoch = r.n >= 4 ? openrac_net_read_i32(&r) : c->room.epoch + 1;
    const struct mp_member* m = mp_client_member(c, session);

    /* A late election never undoes a newer one. */
    if (!m || m->away || epoch <= c->room.epoch || session == c->room.host) {
        return;
    }

    const int before = mp_client_host(c);

    c->room.host = session;
    c->room.epoch = epoch;
    TELL(c, host, before, m->client);
}

static void room_over(struct mp_client* c, int kicked) {
    if (!c->room.in && !c->entering) {
        return;
    }

    room_clear(c);
    TELL(c, left, kicked);
}

static void on_list(struct mp_client* c, reader r) {
    const int count = openrac_net_read_u8(&r);
    int found = 0;

    c->game_count = 0;

    for (int i = 0; i < count && found < MP_GAMES; i++) {
        struct mp_game* g = &c->games[found];
        char description[64];

        if (!openrac_net_read_field(&r, g->code, sizeof g->code)
            || !openrac_net_read_field(&r, g->host, sizeof g->host) || r.n < 2) {
            break;
        }

        g->players = openrac_net_read_u8(&r);
        g->capacity = openrac_net_read_u8(&r);
        openrac_net_read_text(&r, description, sizeof description);
        const size_t size = (size_t)openrac_net_read_u16(&r);

        if (size > r.n) {
            break;
        }

        /* A room whose host has not described its game yet is not shown. */
        found += mp_advert_read(&g->advert, r.p, size) && g->code[0] && g->players >= 1
                 && g->capacity <= MP_ROOM_LIMIT && g->players <= g->capacity;
        r.p += size;
        r.n -= size;
    }

    c->game_count = found;
    TELL(c, listed);
}

static void on_party(struct mp_client* c, reader r) {
    const reader whole = r;

    switch (openrac_net_read_u8(&r)) {
        case PARTY_INFO:
            on_info(c, r);
            break;
        case PARTY_SLOTS:
            on_slots(c, r);
            break;
        case PARTY_JOINED:
            on_joined(c, r);
            break;
        case PARTY_LEFT:
            on_left(c, openrac_net_read_i32(&r));
            break;
        case PARTY_HOST_CHANGED:
            on_host(c, r);
            break;
        case PARTY_END:
            room_over(c, 0);
            break;
        case PARTY_KICKED:
            room_over(c, 1);
            break;
        case PARTY_RESUME: {
            struct mp_member* m = find(&c->room, openrac_net_read_i32(&r));

            if (m && m->session != c->session && r.n == 1) {
                m->away = !openrac_net_read_u8(&r);
                m->typed = 0;

                if (!m->away) {
                    announce_kinds(c, m->session);
                }

                TELL(c, changed);
            }

            break;
        }
        case PARTY_LIST:
            on_list(c, r);
            break;
        case PARTY_RESERVED:
            /* The seat this client asked for is free. It is taken by saying so. */
            if (r.n == 8 && c->entering && begin(c, PACKET_PARTY, PARTY_RESERVED)) {
                put_u8(c, MP_POLICY_VERSION);
                put_bytes(c, r.p, r.n);
                end(c);
            }

            break;
        default:
            TELL(c, packet, PACKET_PARTY, whole);
            break;
    }
}

/* ---- The room's messages ---- */

/* Keeps the newest movement packets of a player, never past a reliable message of that sender. */
static void drop_older(struct mp_client* c, int32_t from, int stream) {
    struct mp_queued *before = NULL, *oldest_before = NULL;
    const struct mp_queued* oldest = NULL;
    int waiting = 0;

    for (struct mp_queued* q = c->first; q; before = q, q = q->next) {
        if (q->packet == PACKET_PARTY || (q->from == from && !q->stream && !q->generation)) {
            oldest = NULL;
            waiting = 0;
        } else if (q->from == from && q->stream == stream) {
            if (!oldest) {
                oldest = q;
                oldest_before = before;
            }

            waiting++;
        }
    }

    if (waiting >= MOVEMENT_BACKLOG) {
        struct mp_queued* q = oldest_before ? oldest_before->next : c->first;

        c->edits++;
        unlink_queued(c, oldest_before);
        free(q);
    }
}

/* Whether copies of this channel's messages travel with the movement. The event itself goes over TCP
 * as ever, so none is lost, but a lost TCP segment no longer holds them up. */
static int is_copied(int channel) {
    return channel == CHANNEL_PLAYER_STATE_CHANGE || channel == CHANNEL_DAMAGE_EVENT
           || channel == CHANNEL_VEHICLE_UPDATE || channel == CHANNEL_WEAPON_FIRE
           || channel == CHANNEL_KNOCKBACK;
}

static uint32_t le32(const uint8_t* p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* Whether this event came the other way already, or a newer one of its kind did. `data` begins with
 * its class and channel. */
static int event_done(
    struct mp_client* c, int32_t from, const uint8_t* data, size_t size, uint32_t generation
) {
    const struct mp_member* m = mp_client_member(c, from);
    struct openrac_net_note event = {.generation = generation};
    const uint8_t* body = data + 2;

    if (!m || m->client < 0) {
        return 0;
    }

    struct openrac_net_notes** notes = &c->state.notes[m->client];

    if (!*notes && !(*notes = calloc(1, sizeof **notes))) {
        return 0;
    }

    if (data[1] == CHANNEL_PLAYER_STATE_CHANGE && size >= 2 + 4) {
        /* The player's movement packet it belongs to, and the tick in it. */
        event.object = 1u + body[0];
        event.order = (uint32_t)body[2] << 8 | body[3];
        event.by_packet = 1;
    } else if (data[1] == CHANNEL_VEHICLE_UPDATE && size >= 2 + 12) {
        /* The driver's place and the gunner's aim do not replace each other. */
        event.object = le32(body + 4) ^ (body[0] & 4 ? 1u << 31 : 0);
        event.order = le32(body + 8);
    }

    const enum openrac_net_twin twin =
        openrac_net_notes_take(*notes, &c->state.match, from, event, data, size, openrac_net_ms());

    c->state.twins += twin == OPENRAC_NET_TWIN;
    c->state.overtaken += twin == OPENRAC_NET_OVERTAKEN;

    return twin != OPENRAC_NET_FIRST;
}

/* Keeps a frame for mp_client_deliver. A full queue ends the link: a reliable message is never lost
 * without a word. Returns 0 then. */
static int enqueue(struct mp_client* c, int packet, int32_t from, uint32_t generation, reader r) {
    int stream = 0, channel = -1;
    const size_t head = r.n && r.p[0] == RELAY_TYPED ? 2 : 1;

    if (packet == PACKET_RELAY && r.n >= head + 2
        && (r.p[0] == RELAY_TYPED || r.p[0] == RELAY_ROOM_PACKET) && r.p[head] == MP_CLASS_GAME) {
        channel = r.p[head + 1] < MP_CHANNELS ? r.p[head + 1] : -1;

        /* The pad's word 0x14 has its player in bit 25. */
        if (channel == CHANNEL_PLAYER_STATE_STREAM && head == 2 && !(r.p[1] & MP_RELIABLE)
            && r.n >= head + 2 + PLAYER_STREAM_HEAD) {
            stream = 1 + (r.p[head + 2 + 0x17] >> 1 & 1);
        }

        if (c->state.repeats && is_copied(channel)
            && event_done(c, from, r.p + head, r.n - head, generation)) {
            return 1;
        }
    }

    /* Hold extra scores with their match message while the host's hero is still loading. */
    if (packet == PACKET_RELAY && r.n && r.p[0] == RELAY_WIDE_MATCH) {
        channel = CHANNEL_MATCH_STATE;
    }

    if (stream) {
        drop_older(c, from, stream);
    }

    struct mp_queued* q = c->queued + r.n > MP_QUEUE_BYTES ? NULL : malloc(sizeof *q + r.n);

    if (!q) {
        link_lost(c);
        return 0;
    }

    *q = (struct mp_queued){
        .packet = packet,
        .from = from,
        .stream = stream,
        .channel = channel,
        .generation = generation,
        .size = r.n
    };
    memcpy(q->bytes, r.p, r.n);
    *(c->last ? &c->last->next : &c->first) = q;
    c->last = q;
    c->queued += r.n;

    return 1;
}

/* One stamped sample, over either path: generation, sequence, source, then a typed relay. Returns 0
 * when the link ended with it. */
static int on_sample(struct mp_client* c, const uint8_t* sample, size_t size) {
    reader r = {sample, size};
    const uint32_t generation = (uint32_t)openrac_net_read_i32(&r);
    const uint32_t sequence = (uint32_t)openrac_net_read_i32(&r);
    const int32_t from = openrac_net_read_i32(&r);
    const struct mp_member* m = mp_client_member(c, from);
    const int64_t now = openrac_net_ms();

    if (!c->state.granted || c->room.campaign || !m || m->client < 0 || m->away
        || from == c->session || size > OPENRAC_NET_SAMPLE || r.n < 5 || r.p[0] != RELAY_TYPED
        || r.p[2] != MP_CLASS_GAME) {
        c->dropped++;
        return 1;
    }

    struct openrac_net_stream* stream = &c->state.from[m->client];
    const int channel = r.p[3];
    int local = OPENRAC_NET_EVENT_SEAT;

    if (channel == CHANNEL_PLAYER_STATE_STREAM && !(r.p[1] & MP_RELIABLE)
        && mp_pad_bytes(r.p + 4, r.n - 4)) {
        local = r.p[4 + 0x17] >> 1 & 1;
    } else if (!c->state.repeats || !is_copied(channel)) {
        c->dropped++;
        return 1;
    }

    if (!openrac_net_stream_counts(stream, &c->state.match, from, generation, now)) {
        c->dropped++;
        return 1;
    }

    if (!openrac_net_stream_take(stream, from, generation, sequence, local, now)) {
        c->state.doubles++;
        return 1;
    }

    return enqueue(c, PACKET_RELAY, from, generation, r);
}

/* Who sits where, and what came of them. */
static void seats_read(struct mp_client* c) {
    for (int i = 0; i < MP_ROOM_MAX; i++) {
        const struct mp_member* m = mp_client_member_at(c, i);

        openrac_net_seat_set(&c->state.seat[i], m ? m->session : 0, &c->state.from[i]);
    }
}

/* A datagram in the short form. Returns 0 when the link ended with it. */
static int on_compact(struct mp_client* c, const uint8_t* body, size_t size) {
    const uint32_t generation = c->state.match.generation;
    size_t at =
        openrac_net_compact_open(&c->state.repeat, generation, body, size, openrac_net_ms());
    uint8_t sample[OPENRAC_NET_SAMPLE];
    size_t n;

    c->dropped += !at;
    seats_read(c);

    while (at
           && (n = openrac_net_compact_next(
                   c->state.seat, MP_ROOM_MAX, generation, body, size, &at, sample
               ))) {
        if (!on_sample(c, sample, n)) {
            return 0;
        }
    }

    return 1;
}

/* What the datagrams brought. Bounded, as a flood must not hold the frame. */
static void read_samples(struct mp_client* c) {
    uint8_t body[OPENRAC_NET_STATE_BODY];

    for (int i = 0; i < 256 && c->events.datagrams.receive; i++) {
        const size_t size = c->events.datagrams.receive(c->events.user, body, sizeof body);

        if (!size || size > sizeof body) {
            return;
        }

        c->traffic.datagrams_in += size;
        c->traffic.received++;

        if (c->state.compact && openrac_net_compact(body, size)) {
            if (!on_compact(c, body, size)) {
                return;
            }

            continue;
        }

        if (!openrac_net_bundle(body, size)) {
            if (!on_sample(c, body, size)) {
                return;
            }

            continue;
        }

        size_t at = openrac_net_bundle_open(&c->state.repeat, body, size, openrac_net_ms());
        const uint8_t* sample;
        size_t n;

        c->dropped += !at;

        while (at && (n = openrac_net_bundle_next(body, size, &at, &sample))) {
            if (!on_sample(c, sample, n)) {
                return;
            }
        }
    }
}

/* Whether a channel of a campaign's room takes a message of `size` bytes, to one member or to all. */
static int coop_takes(int channel, int single, size_t size) {
    switch (channel) {
        case MP_COOP_INPUT:
            return !single && size >= MP_COOP_INPUT_LEAST && size <= MP_COOP_INPUT_MOST;
        case MP_COOP_CONTROL:
            return size >= MP_COOP_CONTROL_LEAST && size <= MP_COOP_CONTROL_MOST;
        case MP_COOP_STATE:
            return single && size >= MP_COOP_STATE_LEAST && size <= MP_COOP_STATE_MOST;
        default:
            return 0;
    }
}

static void on_coop(struct mp_client* c, const struct mp_member* m, int kind, reader r) {
    const int class = kind == RELAY_ROOM_PACKET && r.n >= 3 ? openrac_net_read_u8(&r) : -1;
    const int channel = openrac_net_read_u8(&r);

    if (class != MP_CLASS_GAME || !coop_takes(channel, channel == MP_COOP_STATE, r.n)) {
        c->dropped++;
        return;
    }

    TELL(c, coop, m->client, channel, r.p, r.n);
}

/* The pads that came over UDP, each with its sender in front: late, lost or twice, as the game expects. */
static void read_inputs(struct mp_client* c) {
    uint8_t body[4 + MP_COOP_INPUT_MOST];
    size_t size;

    for (int i = 0;
         i < 256 && c->events.datagrams.receive_input
         && (size = c->events.datagrams.receive_input(c->events.user, body, sizeof body));
         i++) {
        reader r = {body, size};
        const struct mp_member* m = find(&c->room, openrac_net_read_i32(&r));

        c->traffic.datagrams_in += size;
        c->traffic.received++;

        if (!c->room.campaign || !m || m->client < 0 || m->session == c->session
            || !coop_takes(MP_COOP_INPUT, 0, r.n)) {
            c->dropped++;
            continue;
        }

        TELL(c, coop, m->client, MP_COOP_INPUT, r.p, r.n);
    }
}

static void on_relay(struct mp_client* c, int32_t session, reader r) {
    struct mp_member* m = find(&c->room, session);

    if (!m || m->client < 0 || session == c->session || r.n < 1) {
        c->dropped++;
        return;
    }

    const int kind = openrac_net_read_u8(&r);

    if (c->room.campaign) {
        on_coop(c, m, kind, r);
        return;
    }

    switch (kind) {
        case RELAY_KINDS:
            m->typed = 1;
            return;
        case RELAY_TYPED:
            openrac_net_read_u8(&r);
            break;
        case RELAY_ROOM_PACKET:
            break;
        case RELAY_OBJECT:
        case RELAY_OBJECT_RELEASE:
        case RELAY_REPLAY:
        case RELAY_WIDE_SETTINGS:
        case RELAY_WIDE_MATCH:
            TELL(c, object, session, kind, r);
            return;
        default:
            c->dropped++;
            return;
    }

    const int class = r.n >= 3 ? openrac_net_read_u8(&r) : -1;
    const int channel = openrac_net_read_u8(&r);
    const struct mp_sender from = mp_client_sender(c, session);
    const struct mp_world* world = c->events.world ? c->events.world(c->events.user) : NULL;

    /* DME's own messages are the transport's business, never a player's. */
    if (class != MP_CLASS_GAME || !mp_message_valid(channel, r.p, r.n, &from, world)) {
        c->dropped++;
        return;
    }

    TELL(c, message, m->client, channel, r.p, r.n);
}

/* Whether the queued message has to wait. What a loading map cannot take holds back only the game's
 * messages: objects and the roster go on, or nobody would be there when it is loaded. */
static enum mp_takes takes(const struct mp_client* c, const struct mp_queued* q, unsigned waiting) {
    const struct mp_member* m = q->packet == PACKET_RELAY ? mp_client_member(c, q->from) : NULL;

    if (!m || m->client < 0 || q->channel < 0) {
        return MP_TAKES_NOW;
    }

    /* A moment of a match that is over by now. */
    if (q->generation && momentary(q) && openrac_net_match_over(&c->state.match, q->generation)) {
        return MP_TAKES_NEVER;
    }

    /* His movement goes past an event that waits: the game spawns him only with it. */
    if ((waiting >> m->client & 1) && q->channel != CHANNEL_PLAYER_STATE_STREAM) {
        return MP_TAKES_LATER;
    }

    return c->events.takes ? c->events.takes(c->events.user, m->client, q->channel) : MP_TAKES_NOW;
}

void mp_client_deliver(struct mp_client* c) {
    /* What a callback makes arrive waits for the next call. */
    const struct mp_queued* stop = c->last;
    struct mp_queued* before = NULL;
    unsigned waiting = 0;

    for (int done = !stop; !done;) {
        struct mp_queued* q = before ? before->next : c->first;

        /* A callback may have emptied the queue. */
        if (!q) {
            break;
        }

        const enum mp_takes now = takes(c, q, waiting);

        done = q == stop;

        if (now == MP_TAKES_LATER) {
            waiting |= 1u << mp_client_member(c, q->from)->client;
            before = q;
            continue;
        }

        unlink_queued(c, before);

        /* The end of a room or a link can free the rest, and `before` with it. */
        const unsigned edits = c->edits;

        if (now == MP_TAKES_NEVER) {
            c->dropped++;
        } else if (q->packet == PACKET_PARTY) {
            on_party(c, (reader){q->bytes, q->size});
        } else {
            on_relay(c, q->from, (reader){q->bytes, q->size});
        }

        free(q);

        if (c->edits != edits) {
            break;
        }
    }
}

static int relay(
    struct mp_client* c,
    int32_t session,
    int kind,
    const int32_t* head,
    int words,
    const void* data,
    size_t size
) {
    /* While the seat is asked back a message is kept, if it matters later. */
    if (c->resume.until) {
        uint8_t frame[6 + 4 * MP_RELAY_WORDS + MP_PACKET_MAX];
        size_t n = 0;

        if (!c->resume.repeats || words > MP_RELAY_WORDS) {
            return 0;
        }

        openrac_net_put_u8(frame, &n, PACKET_RELAY);
        openrac_net_put_i32(frame, &n, session);
        openrac_net_put_u8(frame, &n, kind);

        for (int i = 0; i < words; i++) {
            openrac_net_put_i32(frame, &n, head[i]);
        }

        openrac_net_put_bytes(frame, &n, data, size);
        openrac_net_replay_sent(&c->replay, frame, n, 1);
        return 1;
    }

    if (c->phase != MP_READY || !begin(c, PACKET_RELAY, -1)) {
        return 0;
    }

    put_i32(c, session);
    put_u8(c, kind);

    for (int i = 0; i < words; i++) {
        put_i32(c, head[i]);
    }

    if (size) {
        put_bytes(c, data, size);
    }

    return end(c);
}

int mp_client_relay(
    struct mp_client* c,
    int32_t session,
    int kind,
    const int32_t* head,
    int words,
    const void* data,
    size_t size
) {
    return c->room.in && !c->room.campaign && size <= MP_PACKET_MAX
           && relay(c, session, kind, head, words, data, size);
}

int mp_client_coop_send(
    struct mp_client* c, int to, int channel, const uint8_t* body, size_t size
) {
    const struct mp_member* m = to >= 0 ? mp_client_member_at(c, to) : NULL;
    uint8_t message[2 + MP_COOP_STATE_MOST];

    if (!c->room.in || !c->room.campaign || !coop_takes(channel, to != -1, size)
        || (to != -1 && (!m || m->session == c->session))
        || (c->resume.until && channel != MP_COOP_CONTROL)) {
        return 0;
    }

    if (channel == MP_COOP_INPUT && c->state.granted && c->events.datagrams.send_input
        && c->events.datagrams.send_input(c->events.user, body, size)) {
        c->traffic.datagrams_out += size;
        c->traffic.sent++;
        return 1;
    }

    message[0] = MP_CLASS_GAME;
    message[1] = (uint8_t)channel;
    memcpy(message + 2, body, size);

    return relay(c, m ? m->session : 0, RELAY_ROOM_PACKET, NULL, 0, message, 2 + size);
}

/* Queues a sample on TCP, with the bytes it has on UDP. */
static int send_state_tcp(struct mp_client* c, const uint8_t* sample, size_t size) {
    if (!begin(c, PACKET_RELAY_STATE, -1)) {
        return 0;
    }

    put_bytes(c, sample, size);
    return end(c);
}

static size_t pack_bundle(struct mp_client* c, uint8_t* out, size_t capacity, int64_t now) {
    struct openrac_net_ack acks[MP_ROOM_MAX];
    int count = 0;

    for (int i = 0; i < MP_ROOM_MAX; i++) {
        const struct openrac_net_stream* from = &c->state.from[i];

        if (from->seen && now - from->heard_ms < ACK_MS) {
            acks[count++] =
                (struct openrac_net_ack){(uint32_t)from->from, from->generation, from->high};
        }
    }

    return openrac_net_repeat_pack(&c->state.repeat, acks, count, out, capacity, now);
}

static size_t pack_compact(struct mp_client* c, uint8_t* out, size_t capacity, int64_t now) {
    seats_read(c);

    return openrac_net_compact_pack(
        &c->state.repeat,
        c->state.seat,
        MP_ROOM_MAX,
        c->state.match.generation,
        c->state.wanted,
        out,
        capacity,
        now
    );
}

static int send_datagram(struct mp_client* c, const uint8_t* body, size_t size) {
    if (!c->events.datagrams.send || !c->events.datagrams.send(c->events.user, body, size)) {
        return 0;
    }

    c->traffic.datagrams_out += size;
    c->traffic.sent++;

    return 1;
}

/* Sends the newest sample with every one the server has not confirmed, and confirms the others'
 * movement. Without UDP, or without an answer, they all go over TCP once. */
static int send_repeats(struct mp_client* c, const uint8_t* sample, size_t size) {
    const int64_t now = openrac_net_ms();
    uint8_t bundle[OPENRAC_NET_STATE_BODY];

    openrac_net_repeat_add(&c->state.repeat, sample, size, now);

    const size_t n = c->state.compact ? pack_compact(c, bundle, sizeof bundle, now)
                                      : pack_bundle(c, bundle, sizeof bundle, now);
    const int udp = send_datagram(c, bundle, n);
    const int answered = udp && !openrac_net_repeat_unanswered(&c->state.repeat, now);

    /* Not while both ways carry everything. */
    c->state.one_way = answered || !udp;

    const uint8_t* waiting;
    size_t length;
    int sent = 1;

    while (!answered && (length = openrac_net_repeat_take(&c->state.repeat, &waiting))) {
        sent &= send_state_tcp(c, waiting, length);
    }

    return udp || sent;
}

/* Sends a class 2 message as a stamped sample. */
static int send_sample(
    struct mp_client* c, int32_t session, int flags, const uint8_t* data, size_t size
) {
    uint8_t sample[OPENRAC_NET_SAMPLE];
    size_t n = 0;

    if (size > sizeof sample - OPENRAC_NET_STAMP) {
        return 0;
    }

    openrac_net_put_i32(sample, &n, (int32_t)c->state.match.generation);
    openrac_net_put_i32(sample, &n, (int32_t)++c->state.sequence);
    openrac_net_put_i32(sample, &n, session);
    openrac_net_put_u8(sample, &n, RELAY_TYPED);
    openrac_net_put_u8(sample, &n, flags);
    openrac_net_put_bytes(sample, &n, data, size);

    if (c->state.repeats) {
        return send_repeats(c, sample, n);
    }

    return send_datagram(c, sample, n) || send_state_tcp(c, sample, n);
}

const struct mp_traffic* mp_client_traffic(const struct mp_client* c) {
    return &c->traffic;
}

void mp_client_wanted(struct mp_client* c, uint32_t clients) {
    c->state.wanted = clients;
}

int mp_client_players(const struct mp_client* c) {
    int players = 0;

    for (int i = 0; i < MP_ROOM_MAX; i++) {
        players += c->slot_client[i] != 0xFF;
    }

    return players > c->room.count ? players : c->room.count;
}

int mp_client_send_part(struct mp_client* c, const uint8_t* packet, size_t size, int spare) {
    uint8_t message[2 + 128] = {MP_CLASS_GAME, CHANNEL_PLAYER_STATE_STREAM};

    /* While TCP is held up it would only wait there with the whole packet. */
    if (c->phase != MP_READY || !c->room.in || c->room.campaign || !c->state.repeats
        || !c->state.match.generation || c->out_len || size > sizeof message - 2
        || !mp_pad_bytes(packet, size)
        || (spare
            && (!c->state.one_way || (!c->state.compact && mp_client_players(c) > SPARE_PLAYERS)
                || openrac_net_repeat_crowded(&c->state.repeat, openrac_net_ms())))) {
        return 0;
    }

    memcpy(message + 2, packet, size);

    return send_sample(c, 0, MP_REPLACED, message, 2 + size);
}

int mp_client_send(
    struct mp_client* c, int flags, int to, int channel, const uint8_t* body, size_t size
) {
    const struct mp_member* m = NULL;
    int typed = 1, others = 0;

    if (c->room.campaign || channel < 0 || channel >= MP_CHANNELS || size < 1
        || size > MP_PACKET_MAX - 3) {
        return 0;
    }

    /* DME calls everybody else -1 or 0xFFFE. */
    if (to != -1 && to != 0xFFFE) {
        m = mp_client_member_at(c, to);

        if (!m) {
            return 0;
        }
    }

    for (int i = 0; i < c->room.count; i++) {
        const struct mp_member* other = &c->room.member[i];

        if (other->session != c->session && (!m || other == m)) {
            typed &= other->typed;
            others++;
        }
    }

    /* An empty room takes the message as sent, as the game's own library does. */
    if (!others) {
        return c->room.in;
    }

    uint8_t packet[MP_PACKET_MAX];
    size_t n = 0;

    if (typed) {
        packet[n++] = (uint8_t)flags;
    }

    packet[n++] = MP_CLASS_GAME;
    packet[n++] = (uint8_t)channel;
    memcpy(packet + n, body, size);
    size += n;

    const int32_t session = m ? m->session : 0;

    /* What every member can read as a sample, and the server lets through as one. */
    if (typed && c->phase == MP_READY && c->state.granted && c->state.match.generation) {
        if (channel == CHANNEL_PLAYER_STATE_STREAM && !(flags & MP_RELIABLE)) {
            return send_sample(c, session, flags, packet + 1, size - 1);
        }

        if (c->state.repeats && is_copied(channel)) {
            send_sample(c, session, flags, packet + 1, size - 1);
        }
    }

    return mp_client_relay(
        c, session, typed ? RELAY_TYPED : RELAY_ROOM_PACKET, NULL, 0, packet, size
    );
}

/* ---- The server's packets ---- */

static void on_frame(struct mp_client* c, int packet, reader r) {
    switch (packet) {
        case PACKET_HELLO: {
            const int32_t session = openrac_net_read_i32(&r);

            /* A resumed link is greeted twice: for itself, then for the held session. */
            if (session <= 0 || (c->phase != MP_GREETING && c->phase != MP_RESUMING)) {
                give_up(c, ERROR_SESSION_INVALID);
                break;
            }

            c->session = session;
            c->phase = MP_OFFER;
            c->admin = 0;
            c->protocol_min = c->protocol_max = 0;

            /* A server that took EXT_ADMIN says so with the protocols it knows. */
            if ((c->extensions & EXT_ADMIN) && r.n == 5 && openrac_net_read_u8(&r) == 1) {
                c->protocol_min = openrac_net_read_u16(&r);
                c->protocol_max = openrac_net_read_u16(&r);
                c->admin = 1;
            }

            break;
        }
        case PACKET_UDP:
            /* A later offer of a ready link only renews what is known. */
            if (c->phase != MP_READY) {
                on_offer(c, r);
            }

            break;
        case PACKET_ACCOUNT: {
            const int op = openrac_net_read_u8(&r);

            if (!(op == ACCOUNT_CHALLENGE   ? on_challenge(c, r)
                  : op == ACCOUNT_LOGGED_IN ? on_logged_in(c, r)
                                            : 0)) {
                give_up(c, ERROR_SESSION_INVALID);
            }

            break;
        }
        case PACKET_ERROR: {
            const int reason = openrac_net_read_u8(&r);

            c->refusal[0] = 0;

            if (r.n >= 2) {
                openrac_net_read_text(&r, c->refusal, sizeof c->refusal);
            }

            if (c->phase != MP_READY) {
                give_up(c, reason);
            } else if (
                reason == ERROR_POLICY_CHANGED && c->entering && c->join.code[0]
                && c->join.tries < JOIN_TRIES
            ) {
                c->join.at = openrac_net_ms() + JOIN_AGAIN_MS;
            } else {
                c->entering = 0;
                TELL(c, refused, reason);
            }

            break;
        }
        case PACKET_TIME:
            on_time(c, r);
            break;
        case PACKET_PARTY:
            if (c->phase != MP_READY) {
                break;
            }

            /* The roster changes in order with the messages around it. The rest is not of the match:
             * the proof of a line of chat has to be known before the line. */
            if (c->first && r.n && r.p[0] != PARTY_LIST && r.p[0] < PARTY_CREATE2) {
                enqueue(c, packet, 0, 0, r);
            } else {
                on_party(c, r);
            }

            break;
        case PACKET_RELAY: {
            const int32_t from = openrac_net_read_i32(&r);

            if (c->phase == MP_READY && c->room.in && r.n && !enqueue(c, packet, from, 0, r)) {
                break;
            }

            /* The server counts each it sent, whatever became of it here. */
            c->replay.received++;
            break;
        }
        case PACKET_RELAY_STATE:
            if (c->phase == MP_READY && c->room.in) {
                on_sample(c, r.p, r.n);
            }

            break;
        case PACKET_STATE_GENERATION:
            if (c->state.granted && r.n == 4) {
                const uint32_t generation = (uint32_t)openrac_net_read_i32(&r);

                /* The numbers begin again with each generation. */
                if (generation != c->state.match.generation) {
                    c->state.sequence = 0;
                }

                if (openrac_net_match_turn(&c->state.match, generation)) {
                    state_clear(c);
                }
            }

            break;
        case PACKET_SECURE_UDP: {
            reader offer = r;
            const int version = openrac_net_read_u8(&offer);
            const int extensions = openrac_net_read_i32(&offer);
            const int32_t session = openrac_net_read_i32(&offer);
            const int needed = EXT_SECURE_UDP | EXT_RELAY_STATE;

            /* Two keys follow. The transport takes the whole offer. */
            if (c->phase != MP_READY || r.n != SECURE_OFFER_BYTES || version != 1
                || session != c->session || (extensions & needed) != needed
                || !openrac_transport_secure(c->stream)) {
                break;
            }

            c->state.granted = 1;
            c->campaigns = (extensions & EXT_CAMPAIGN) != 0;
            c->state.repeats = (extensions & EXT_STATE_REPEAT) != 0;
            c->state.compact = c->state.repeats && (extensions & EXT_STATE_COMPACT);
            c->resume.repeats |= c->state.repeats;
            openrac_net_repeat_reset(&c->state.repeat);

            if (c->events.datagrams.setup) {
                c->events.datagrams.setup(c->events.user, c->stream, r.p, r.n);
            }

            break;
        }
        default:
            if (c->phase == MP_READY || packet == PACKET_SANCTION || packet == PACKET_ADMIN) {
                TELL(c, packet, packet, r);
            }

            break;
    }
}

static void read_link(struct mp_client* c) {
    while (c->stream) {
        const int n = openrac_net_pulse_read(
            &c->pulse, c->stream, c->in + c->in_len, sizeof c->in - c->in_len
        );

        if (n == 0) {
            link_lost(c);
            return;
        }

        if (n < 0) {
            return;
        }

        c->heard = openrac_net_ms();
        c->in_len += (size_t)n;
        c->traffic.stream_in += (uint64_t)n;
        size_t at = 0;

        while (c->stream && c->in_len - at >= 4) {
            reader r = {c->in + at, 4};
            const uint32_t size = (uint32_t)openrac_net_read_i32(&r);

            if (size < 1 || size > MP_FRAME_MAX) {
                give_up(c, ERROR_SESSION_INVALID);
                return;
            }

            if (c->in_len - at - 4 < size) {
                break;
            }

            on_frame(c, c->in[at + 4], (reader){c->in + at + 5, size - 1});
            at += 4 + size;
        }

        /* A frame's handler may have closed the link, and the buffer with it. */
        if (!c->stream) {
            return;
        }

        memmove(c->in, c->in + at, c->in_len - at);
        c->in_len -= at;
    }
}

/* TIME keeps the seat and measures the server's clock: two probes at once after a login, then one
 * with every keep-alive. */
static void keep_alive(struct mp_client* c, int64_t now) {
    const int64_t wait = c->phase == MP_READY && !c->clock.known ? CLOCK_FIRST_MS : KEEP_ALIVE_MS;

    if (c->phase < MP_OFFER || now - c->alive < wait || !begin(c, PACKET_TIME, -1)) {
        return;
    }

    c->alive = now;
    c->clock.probe = now;
    put_i32(c, (int32_t)(now >> 32));
    put_i32(c, (int32_t)now);
    end(c);
}

static int ask_to_join(struct mp_client* c);

/* Advance one connection attempt and its queued traffic without waiting for the server. */
void mp_client_pump(struct mp_client* c) {
    const int64_t now = openrac_net_ms();

    /* The seat can expire during a dial or while waiting for the replacement roster. */
    if (c->resume.until && now >= c->resume.until) {
        give_up(c, -1);
        return;
    }

    /* A failed stream schedules the next attempt in link_lost, after the failure. */
    if (!c->stream) {
        /* Failure to start the worker also needs a delay. */
        if (c->resume.until && now >= c->resume.retry && !start_connect(c)) {
            c->resume.retry = now + RESUME_RETRY_MS;
        }

        return;
    }

    /* Silence counts only while the game reads: a load is not the server's. */
    if (now - c->pumped > PUMP_GAP_MS) {
        c->heard = now;
    }

    c->pumped = now;
    read_link(c);

    if (c->join.at && now >= c->join.at) {
        c->join.at = 0;

        if (c->entering && !c->room.in && !ask_to_join(c)) {
            c->entering = 0;
            TELL(c, refused, ERROR_POLICY_CHANGED);
        }
    }

    if (c->stream && c->state.granted && c->room.in) {
        read_samples(c);
        read_inputs(c);
    }

    if (c->stream
        && (now - c->heard > SERVER_SILENT_MS
            || (c->phase != MP_READY && now - c->opened > LOGIN_GIVE_UP_MS))) {
        link_lost(c);
    }

    if (c->stream) {
        keep_alive(c, now);
        flush(c);
    }
}

int64_t mp_client_time(const struct mp_client* c) {
    return openrac_net_ms() + (c->clock.known ? c->clock.offset : 0);
}

/* ---- Requests ---- */

static int request(struct mp_client* c, int in_room, int opcode) {
    return c->phase == MP_READY && !c->resume.until && c->room.in == in_room
           && begin(c, PACKET_PARTY, opcode);
}

int mp_client_list(struct mp_client* c) {
    const int64_t now = openrac_net_ms();

    if ((c->listed && now - c->listed < LIST_MIN_MS) || !request(c, 0, PARTY_LIST)) {
        return 0;
    }

    c->listed = now;
    put_text(c, MP_FAMILY);
    put_u8(c, LIST_ADVERTS);
    return end(c);
}

static int put_advert(struct mp_client* c, const uint8_t* bytes, size_t size) {
    if (!begin(c, PACKET_PARTY, PARTY_ADVERT)) {
        return 0;
    }

    put_bytes(c, bytes, size);

    return end(c);
}

static void send_advert(struct mp_client* c) {
    uint8_t bytes[MP_ADVERT_BYTES];

    mp_advert_write(&c->advert, bytes);
    put_advert(c, bytes, sizeof bytes);
}

/* Whether what follows a request's opcode names the campaign's rooms. */
static int names_campaign(const uint8_t* rest, size_t size) {
    reader r = {rest, size};
    char family[sizeof MP_COOP_FAMILY];

    return openrac_net_read_u8(&r) == MP_POLICY_VERSION
           && openrac_net_read_field(&r, family, sizeof family)
           && strcmp(family, MP_COOP_FAMILY) == 0;
}

/* A server without them would end the link. */
static int may_ask(const struct mp_client* c, const uint8_t* rest, size_t size) {
    return size <= MP_PACKET_SEND && (c->campaigns || !names_campaign(rest, size));
}

/* Asks for a room of the advert's. What the list would refuse is no game to host. */
static int begin_create(struct mp_client* c, const struct mp_advert* advert, int opcode) {
    uint8_t bytes[MP_ADVERT_BYTES];
    struct mp_advert checked;

    mp_advert_write(advert, bytes);

    if (!mp_advert_read(&checked, bytes, sizeof bytes) || c->entering || !request(c, 0, opcode)) {
        return 0;
    }

    c->advert = checked;
    memset(&c->join, 0, sizeof c->join);
    c->entering = ENTER_CREATE;
    c->asked = 0;

    return 1;
}

/* A server with filters refuses the first form of a request to a client that knows them. */
static int filtered(const struct mp_client* c) {
    return (c->offer & OFFER_FILTERS) != 0;
}

static void put_policy(struct mp_client* c) {
    put_u8(c, MP_POLICY_VERSION);
    put_text(c, MP_FAMILY);
    put_u8(c, c->locals);
}

/* Create a game with the server's default admission rules. */
int mp_client_create(struct mp_client* c, const struct mp_advert* advert) {
    if (!begin_create(c, advert, filtered(c) ? PARTY_CREATE2 : PARTY_CREATE)) {
        return 0;
    }

    if (filtered(c)) {
        /* A room for everybody: they may talk where the server has voice, every platform and input,
         * nobody barred or named. */
        put_policy(c);
        put_u8(c, c->advert.capacity);
        put_text(c, c->advert.name);
        put_u8(c, c->admin ? ROOM_VOICE : 0);
        put_u8(c, MP_EVERY_PLATFORM);
        put_u8(c, MP_EVERY_INPUT);
        put_u8(c, 0);
        put_u8(c, 0);

        /* No ping limit (two bytes), voice, idle players stay. */
        if (c->admin) {
            put_i32(c, 1 << 8);
        }

        put_text(c, "");
    } else {
        put_text(c, c->advert.name);
        put_text(c, MP_FAMILY);
        put_u8(c, c->locals);
        put_u8(c, c->advert.capacity);
    }

    return end(c);
}

/* Create a game with the admission rules selected in Players. */
int mp_client_create2(
    struct mp_client* c, const struct mp_advert* advert, const uint8_t* rest, size_t size
) {
    if (size > MP_PACKET_SEND || names_campaign(rest, size)
        || !begin_create(c, advert, PARTY_CREATE2)) {
        return 0;
    }

    put_bytes(c, rest, size);

    return end(c);
}

static int send_coop_advert(struct mp_client* c) {
    uint8_t bytes[MP_COOP_ADVERT_BYTES];

    mp_coop_advert_write(&c->campaign, bytes);

    return put_advert(c, bytes, sizeof bytes);
}

/* Keeps what a campaign's list may show. Returns 0 for anything else. */
static int take_coop_advert(struct mp_client* c, const struct mp_coop_advert* advert) {
    uint8_t bytes[MP_COOP_ADVERT_BYTES];

    mp_coop_advert_write(advert, bytes);

    return mp_coop_advert_read(&c->campaign, bytes, sizeof bytes);
}

/* Wait for the campaign's seats before listing it. */
int mp_client_create_coop(
    struct mp_client* c, const struct mp_coop_advert* advert, const uint8_t* rest, size_t size
) {
    if (!may_ask(c, rest, size) || !names_campaign(rest, size) || c->entering
        || !take_coop_advert(c, advert) || !request(c, 0, PARTY_CREATE2)) {
        return 0;
    }

    memset(&c->join, 0, sizeof c->join);
    c->entering = ENTER_CREATE;
    c->asked = 1;
    put_bytes(c, rest, size);

    return end(c);
}

int mp_client_coop_advert(struct mp_client* c, const struct mp_coop_advert* advert) {
    return c->phase == MP_READY && !c->resume.until && c->room.in && c->room.campaign
           && c->room.host == c->session && take_coop_advert(c, advert) && send_coop_advert(c);
}

int mp_client_join2(struct mp_client* c, const uint8_t* rest, size_t size) {
    if (!may_ask(c, rest, size) || c->entering || !request(c, 0, PARTY_JOIN2)) {
        return 0;
    }

    c->entering = 1;
    c->asked = names_campaign(rest, size);
    c->join.code[0] = 0;
    put_bytes(c, rest, size);
    return end(c);
}

int mp_client_invited(struct mp_client* c) {
    if (c->phase != MP_READY || c->room.in || c->entering) {
        return 0;
    }

    c->entering = 1;
    c->asked = 0;
    c->join.code[0] = 0;

    return 1;
}

int mp_client_list2(struct mp_client* c, const uint8_t* rest, size_t size) {
    const int64_t now = openrac_net_ms();

    if (!may_ask(c, rest, size) || (c->listed && now - c->listed < LIST_MIN_MS)
        || !request(c, 0, PARTY_LIST2)) {
        return 0;
    }

    c->listed = now;
    put_bytes(c, rest, size);
    return end(c);
}

/* Whether this file sends a packet itself: its counts and the room's state hang on it. */
static int own_packet(int packet, const uint8_t* body, size_t size) {
    switch (packet) {
        case PACKET_HELLO:
        case PACKET_ACCOUNT:
        case PACKET_RELAY:
        case PACKET_RELAY_STATE:
        case PACKET_STATE_GENERATION:
        case PACKET_SECURE_UDP:
        case PACKET_TIME:
        case PACKET_UDP:
            return 1;
        case PACKET_PARTY:
            return size < 1 || body[0] <= PARTY_LIST2 || body[0] == PARTY_RESERVED;
        default:
            return packet < 0 || packet > 255;
    }
}

int mp_client_packet(struct mp_client* c, int packet, const uint8_t* body, size_t size) {
    if (size > MP_PACKET_SEND || c->phase != MP_READY || c->resume.until
        || own_packet(packet, body, size) || !begin(c, packet, -1)) {
        return 0;
    }

    put_bytes(c, body, size);
    return end(c);
}

static int ask_to_join(struct mp_client* c) {
    const char* code = c->join.code;

    c->join.at = 0;

    if (!request(c, 0, filtered(c) ? PARTY_JOIN2 : PARTY_JOIN)) {
        return 0;
    }

    c->join.tries++;

    if (filtered(c)) {
        put_policy(c);
        put_u8(c, 0); /* by its code */
        put_text(c, code);
        put_i32(c, 0); /* any revision of its rules */
        put_text(c, "");
    } else {
        put_text(c, code);
        put_text(c, MP_FAMILY);
        put_u8(c, c->locals);
    }

    return end(c);
}

int mp_client_join(struct mp_client* c, const char* code) {
    if (!code[0] || strlen(code) >= MP_CODE || c->entering) {
        return 0;
    }

    memset(&c->join, 0, sizeof c->join);
    memcpy(c->join.code, code, strlen(code));
    c->asked = 0;
    c->entering = ask_to_join(c);

    return c->entering;
}

int mp_client_leave(struct mp_client* c) {
    if (!c->room.in) {
        return 0;
    }

    if (request(c, 1, PARTY_LEAVE)) {
        end(c);
        room_clear(c);
    } else {
        /* A seat being asked back is given up with its link. */
        room_clear(c);
        give_up(c, -1);
    }

    return 1;
}

int mp_client_kick(struct mp_client* c, int client) {
    const struct mp_member* m = mp_client_member_at(c, client);

    if (!m || m->session == c->session || c->room.host != c->session
        || !(c->features & FEATURE_KICK) || !request(c, 1, PARTY_KICK)) {
        return 0;
    }

    put_i32(c, m->session);
    return end(c);
}

int mp_client_started(struct mp_client* c, int started) {
    if (c->room.host != c->session || !request(c, 1, PARTY_STATE)) {
        return 0;
    }

    put_u8(c, started != 0);
    put_u8(c, 0);
    end(c);
    c->room.started = started != 0;

    if (c->room.campaign) {
        return send_coop_advert(c);
    }

    c->advert.started = c->room.started;

    /* An empty advert would take the room off the list. */
    if (c->advert.name[0] != 0) {
        send_advert(c);
    }

    return 1;
}

void mp_client_loading(struct mp_client* c, int seconds) {
    if (request(c, 1, PARTY_LOADING)) {
        put_u8(c, seconds >> 8);
        put_u8(c, seconds);
        end(c);
        flush(c);
    }
}

/* ---- The advert: version, mode, level, players, capacity, started, name[32], the game's rules ---- */

void mp_advert_write(const struct mp_advert* a, uint8_t bytes[MP_ADVERT_BYTES]) {
    bytes[0] = MP_ADVERT_VERSION;
    bytes[1] = (uint8_t)a->mode;
    bytes[2] = (uint8_t)a->level;
    bytes[3] = (uint8_t)a->players;
    bytes[4] = (uint8_t)a->capacity;
    bytes[5] = (uint8_t)a->started;
    memcpy(bytes + 6, a->name, sizeof a->name);
    memcpy(bytes + 6 + sizeof a->name, a->rules, sizeof a->rules);
}

void mp_coop_advert_write(const struct mp_coop_advert* a, uint8_t bytes[MP_COOP_ADVERT_BYTES]) {
    bytes[0] = MP_COOP_ADVERT_VERSION;
    bytes[1] = (uint8_t)a->level;
    bytes[2] = (uint8_t)a->difficulty;
    bytes[3] = (uint8_t)(a->mission >> 8);
    bytes[4] = (uint8_t)a->mission;
}

int mp_coop_advert_read(struct mp_coop_advert* a, const uint8_t* bytes, size_t size) {
    if (size != MP_COOP_ADVERT_BYTES || bytes[0] != MP_COOP_ADVERT_VERSION
        || bytes[1] < MP_COOP_LEVEL_FIRST || bytes[1] > MP_COOP_LEVEL_LAST
        || bytes[2] >= MP_COOP_DIFFICULTIES) {
        return 0;
    }

    a->level = bytes[1];
    a->difficulty = bytes[2];
    a->mission = bytes[3] << 8 | bytes[4];

    return 1;
}

int mp_advert_read(struct mp_advert* a, const uint8_t* bytes, size_t size) {
    if (size != MP_ADVERT_BYTES || bytes[0] != MP_ADVERT_VERSION || bytes[1] >= MP_MODES
        || !rac4_mp_level(bytes[2], 1) || bytes[4] < 2 || bytes[4] > MP_ROOM_LIMIT
        || bytes[3] > bytes[4] || bytes[5] > 1 || !bytes[6]
        || !memchr(bytes + 6, 0, sizeof a->name)) {
        return 0;
    }

    a->mode = bytes[1];
    a->level = bytes[2];
    a->players = bytes[3];
    a->capacity = bytes[4];
    a->started = bytes[5];
    memcpy(a->name, bytes + 6, sizeof a->name);
    memcpy(a->rules, bytes + 6 + sizeof a->name, sizeof a->rules);

    /* The name is drawn: what is no plain character is no name. */
    for (const char* p = a->name; *p; p++) {
        if (*p < 0x20 || *p > 0x7E) {
            return 0;
        }
    }

    return 1;
}
