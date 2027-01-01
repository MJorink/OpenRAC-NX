/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See coop_link_party.h. The server's packets are in its docs/protocol.md: a frame is its length in
 * 4 bytes, the packet's number, and its fields, big-endian. DATA from a member goes to the host,
 * and from the host to the member it names; its first byte here is the channel.
 *
 * The pads travel over TCP with the rest. A lost segment holds up what follows it, which the delay
 * of the step takes in; the server's datagrams would avoid that, and are not used yet.
 *
 * Finding the server and entering the party take a second or more: a thread does it, and nobody
 * else touches the link until it says that the party is open. */
#include "openrac/coop_link_party.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <time.h>
#endif

#include "openrac/coop_step.h"
#include "openrac/host_env.h"
#include "openrac/match_servers.h"
#include "openrac/net_frame.h"

/* The packets and the party's requests that are used here, by the server's numbers. */
enum {
    PACKET_HELLO = 0,
    PACKET_PARTY = 1,
    PACKET_DATA = 3,
    PACKET_ERROR = 4,
    PACKET_TIME = 5
};

enum {
    PARTY_CREATE = 0,
    PARTY_JOIN = 1,
    PARTY_INFO = 3,
    PARTY_JOINED = 4,
    PARTY_LEFT = 5,
    PARTY_END = 6,
    PARTY_HOST_CHANGED = 9,
    PARTY_KICKED = 12,
    PARTY_LOADING = 16
};

/* The server's port when the player names none. */
#define SERVER_PORT "7770"
#define CONNECT_MS 5000
/* What the server may take to open the party or to enter it. */
#define ENTER_MS 8000
/* The longest a load may keep this computer silent, in seconds: the server's own limit. */
#define LOAD_SECONDS 120
/* This client answers the server's silence rules with its clock request, so often. */
#define ALIVE_MS 2000
#define PLAYERS 2

/* The most a frame of the server holds, and what may wait to be sent. */
#define FRAME_MOST 65536u
#define OUT_MOST (4u << 20)
/* Pads are said again, so they do not queue behind more than this. */
#define OUT_BUSY 65536u

struct message {
    struct message* next;
    int channel;
    size_t size;
    uint8_t bytes[];
};

static struct {
    openrac_transport* stream;
    openrac_ticket* ticket;
    struct coop_party asked; /* its texts are those below */
    char server[272], wanted[COOP_PARTY_CODE], family[33], name[33], build[33];
    char code[COOP_PARTY_CODE];
    char trouble[128];
    enum openrac_match_room_reason reason; /* what `trouble` is about */
    int seat;
    int32_t session, peer; /* 0: not known, not there */
    int64_t alive;
    uint8_t *out, *in;
    size_t out_size, in_size;
    struct message *first, *last;
} l;

/* The thread that opens the party: what it is at (enum coop_party_state), and whether it is to
 * give up. Everything else of the link is the thread's while it is COOP_PARTY_OPENING. */
static atomic_int opening = COOP_PARTY_OFF;
static atomic_int give_up;

/* --- The end --- */

static void end_link(enum openrac_match_room_reason reason, const char* why) {
    /* The first reason is the one. */
    if (l.trouble[0] == 0) {
        l.reason = reason;
        snprintf(l.trouble, sizeof l.trouble, "%s", why);
        fprintf(stderr, "[info] party: %s\n", why);
    }

    /* Nothing goes out any more. */
    if (l.stream != NULL) {
        openrac_transport_close(l.stream);
        l.stream = NULL;
    }

    l.peer = 0;
}

/* --- What goes out --- */

/* Room for a frame of `most` bytes after its length; NULL when too much waits already. */
static uint8_t* begin_frame(size_t most, size_t* length) {
    /* A line this far behind will not catch up. */
    if (l.stream == NULL || l.out_size + 4 + most > OUT_MOST) {
        return NULL;
    }

    *length = l.out_size + 4;

    return l.out;
}

static void end_frame(size_t length) {
    openrac_net_put_length(l.out, l.out_size, length);
    l.out_size = length;
}

static void say_hello(void) {
    const struct openrac_match_asker who = {l.family, l.name, l.build};
    size_t n;
    uint8_t* out = begin_frame(256, &n);

    /* The first frame of a connection always fits. */
    if (out == NULL) {
        return;
    }

    l.out_size = openrac_match_hello(out, &who);
}

/* Opens the party, or enters it. */
static void ask_party(void) {
    size_t n;
    uint8_t* out = begin_frame(256, &n);

    /* The line is too far behind. */
    if (out == NULL) {
        return;
    }

    openrac_net_put_u8(out, &n, PACKET_PARTY);

    /* The first player's has room for one more. */
    if (l.asked.code == NULL) {
        openrac_net_put_u8(out, &n, PARTY_CREATE);
        openrac_net_put_text(out, &n, "");
        openrac_net_put_text(out, &n, l.asked.family);
        openrac_net_put_u8(out, &n, 1); /* one player at this computer */
        openrac_net_put_u8(out, &n, PLAYERS);
    } else {
        openrac_net_put_u8(out, &n, PARTY_JOIN);
        openrac_net_put_text(out, &n, l.asked.code);
        openrac_net_put_text(out, &n, l.asked.family);
        openrac_net_put_u8(out, &n, 1);
    }

    end_frame(n);
}

/* The clock request keeps the connection: its answer is not needed. */
static void stay_alive(void) {
    const int64_t now = openrac_net_ms();
    size_t n;

    /* Not due yet, or before the server knows this player. */
    if (l.session == 0 || now - l.alive < ALIVE_MS) {
        return;
    }

    uint8_t* out = begin_frame(16, &n);

    /* The line is too far behind. */
    if (out == NULL) {
        return;
    }

    openrac_net_put_u8(out, &n, PACKET_TIME);
    openrac_net_put_i32(out, &n, (int32_t)(now >> 32));
    openrac_net_put_i32(out, &n, (int32_t)now);
    end_frame(n);
    l.alive = now;
}

/* Hands the stream what it takes. */
static void flush(void) {
    /* Until it takes no more. */
    while (l.stream != NULL && l.out_size > 0) {
        const int sent = openrac_transport_write(l.stream, l.out, l.out_size);

        /* Later. */
        if (sent < 0) {
            return;
        }

        /* The connection is gone. */
        if (sent == 0) {
            const char* why = openrac_transport_error(l.stream);

            end_link(
                OPENRAC_MATCH_ROOM_BROKEN, why != NULL ? why : "the connection to the server broke"
            );
            return;
        }

        l.out_size -= (size_t)sent;
        memmove(l.out, l.out + sent, l.out_size);
    }
}

/* --- What comes in --- */

/* Keeps a message of the other player for the game. */
static void keep(int channel, const uint8_t* bytes, size_t size) {
    struct message* m = malloc(sizeof *m + size);

    /* As if it had been lost. */
    if (m == NULL) {
        return;
    }

    m->next = NULL;
    m->channel = channel;
    m->size = size;
    memcpy(m->bytes, bytes, size);

    /* The last in the line. */
    if (l.last != NULL) {
        l.last->next = m;
    } else {
        l.first = m;
    }

    l.last = m;
}

/* The party as it is now: its code and who is in it. */
static void take_info(openrac_net_reader r) {
    openrac_net_read_text(&r, l.code, sizeof l.code);
    const int32_t host = openrac_net_read_i32(&r);
    const int members = openrac_net_read_u8(&r);

    l.peer = 0;

    /* Each member with his name. */
    for (int i = 0; i < members; i++) {
        char name[64];
        const int32_t id = openrac_net_read_i32(&r);

        openrac_net_read_text(&r, name, sizeof name);

        /* The one who is not here. */
        if (id != l.session && id != 0) {
            l.peer = id;
        }
    }

    /* The first player must be the host: the server sends a member's messages to him alone. */
    if ((host == l.session) != (l.seat == 0)) {
        end_link(OPENRAC_MATCH_ROOM_REFUSED, "the room has another host");
        return;
    }

    /* Said once. */
    if (l.seat == 0 && l.peer == 0) {
        fprintf(stderr, "[info] party: the code is %s\n", l.code);
    }
}

static void take_party(openrac_net_reader r) {
    /* What the server says of the party. */
    switch (openrac_net_read_u8(&r)) {
        case PARTY_INFO:
            take_info(r);
            break;
        case PARTY_JOINED:
            l.peer = openrac_net_read_i32(&r);
            break;
        case PARTY_LEFT:
            end_link(OPENRAC_MATCH_ROOM_LEFT, "the other player left");
            break;
        case PARTY_END:
            end_link(OPENRAC_MATCH_ROOM_LEFT, "the first player closed the room");
            break;
        case PARTY_KICKED:
            end_link(OPENRAC_MATCH_ROOM_LEFT, "the first player closed the room to this one");
            break;
        case PARTY_HOST_CHANGED:
            end_link(OPENRAC_MATCH_ROOM_LEFT, "the first player is gone");
            break;
        default:
            break; /* nothing that this link asked for */
    }
}

static void take_error(openrac_net_reader r) {
    /* The server's reasons (docs/protocol.md) that a player can do something about. */
    static const struct {
        enum openrac_match_room_reason reason;
        const char* text;
    } REASONS[] = {
        [0] = {OPENRAC_MATCH_ROOM_NOT_FOUND, "no room has that code"},
        [1] = {OPENRAC_MATCH_ROOM_FULL, "the room is full"},
        [6] = {OPENRAC_MATCH_ROOM_NOT_FOUND, "that room is of another game"},
        [14] = {OPENRAC_MATCH_ROOM_FULL, "a match runs in that room already"},
        [15] = {OPENRAC_MATCH_ROOM_UNLIKE, "this program is too old or too new for that room"},
        [17] = {OPENRAC_MATCH_ROOM_REFUSED, "the server takes no mods"},
        [22] = {OPENRAC_MATCH_ROOM_REFUSED, "the server asks for a secure connection"},
        [24] = {OPENRAC_MATCH_ROOM_REFUSED, "too many connections from this address"},
    };

    const int reason = openrac_net_read_u8(&r);
    char text[64];

    /* The others by their number. */
    if (reason < (int)(sizeof REASONS / sizeof REASONS[0]) && REASONS[reason].text != NULL) {
        end_link(REASONS[reason].reason, REASONS[reason].text);
        return;
    }

    snprintf(text, sizeof text, "the server refused: reason %d", reason);
    end_link(OPENRAC_MATCH_ROOM_REFUSED, text);
}

static void take_frame(const uint8_t* bytes, size_t size) {
    openrac_net_reader r = {bytes, size};

    /* By the packet's number. */
    switch (openrac_net_read_u8(&r)) {
        case PACKET_HELLO:
            l.session = openrac_net_read_i32(&r);
            ask_party();
            break;
        case PACKET_PARTY:
            take_party(r);
            break;
        case PACKET_DATA: {
            const int32_t from = openrac_net_read_i32(&r);
            const int channel = openrac_net_read_u8(&r);

            /* Only the other player's, and no longer than the game takes. */
            if (from == l.peer && r.n > 0 && r.n <= COOP_STATE_MOST) {
                keep(channel, r.p, r.n);
            }

            break;
        }
        case PACKET_ERROR:
            take_error(r);
            break;
        default:
            break; /* what the server offers beside a party */
    }
}

/* Takes the whole frames that are here. */
static void take_frames(void) {
    size_t at = 0;

    /* One after the other. */
    while (l.stream != NULL && l.in_size - at >= 4) {
        openrac_net_reader r = {l.in + at, 4};
        const size_t size = (uint32_t)openrac_net_read_i32(&r);

        /* No frame of this server is so long. */
        if (size == 0 || size > FRAME_MOST - 4) {
            end_link(
                OPENRAC_MATCH_ROOM_REFUSED, "the server does not speak this program's language"
            );
            return;
        }

        /* Its rest is still on the way. */
        if (l.in_size - at - 4 < size) {
            break;
        }

        take_frame(l.in + at + 4, size);
        at += 4 + size;
    }

    l.in_size -= at;
    memmove(l.in, l.in + at, l.in_size);
}

static void pump(void) {
    stay_alive();
    flush();

    /* Until the stream has nothing more. */
    while (l.stream != NULL) {
        const int got = openrac_transport_read(l.stream, l.in + l.in_size, FRAME_MOST - l.in_size);

        /* Later. */
        if (got < 0) {
            break;
        }

        /* The connection is gone. */
        if (got == 0) {
            const char* why = openrac_transport_error(l.stream);

            end_link(
                OPENRAC_MATCH_ROOM_BROKEN, why != NULL ? why : "the server closed the connection"
            );
            break;
        }

        l.in_size += (size_t)got;
        take_frames();
    }

    flush();
}

/* --- The link --- */

static int link_send(int to, int channel, const uint8_t* bytes, size_t size) {
    size_t n;

    (void)to; /* there is only one other */

    /* Nobody to send it to, or pads behind a line that is full: newer ones say them again. */
    if (l.peer == 0 || (channel == COOP_INPUT && l.out_size > OUT_BUSY)) {
        return 0;
    }

    uint8_t* out = begin_frame(6 + size, &n);

    /* The line is too far behind. */
    if (out == NULL) {
        return 0;
    }

    openrac_net_put_u8(out, &n, PACKET_DATA);
    openrac_net_put_i32(out, &n, l.peer);
    openrac_net_put_u8(out, &n, channel);
    openrac_net_put_bytes(out, &n, bytes, size);
    end_frame(n);
    flush();

    return 1;
}

static size_t link_receive(int* from, int* channel, uint8_t bytes[COOP_STATE_MOST]) {
    /* What is here comes first. */
    if (l.first == NULL) {
        pump();
    }

    struct message* m = l.first;

    /* Nothing yet. */
    if (m == NULL) {
        return 0;
    }

    const size_t size = m->size;

    *from = 1 - l.seat;
    *channel = m->channel;
    memcpy(bytes, m->bytes, size);
    l.first = m->next;
    l.last = l.first != NULL ? l.last : NULL;
    free(m);

    return size;
}

static void link_wait(int ms) {
    const int64_t until = openrac_net_ms() + ms;

    /* Until something is here, or the time is over. */
    for (;;) {
        pump();

        /* Enough. */
        if (l.first != NULL || openrac_net_ms() >= until) {
            return;
        }

#ifdef _WIN32
        Sleep(1);
#else
        nanosleep(&(struct timespec){.tv_nsec = 1000000}, NULL);
#endif
    }
}

static unsigned link_here(void) {
    /* Without a server nobody is, this player neither. */
    if (l.stream == NULL) {
        return 0;
    }

    return 1u << l.seat | (l.peer != 0 ? 1u << (1 - l.seat) : 0u);
}

static void link_loads(int on) {
    size_t n;
    uint8_t* out = begin_frame(4, &n);

    /* The line is too far behind. */
    if (out == NULL) {
        return;
    }

    const int seconds = on ? LOAD_SECONDS : 0;

    openrac_net_put_u8(out, &n, PACKET_PARTY);
    openrac_net_put_u8(out, &n, PARTY_LOADING);
    openrac_net_put_u8(out, &n, seconds >> 8);
    openrac_net_put_u8(out, &n, seconds);
    end_frame(n);
    flush();
}

const char* coop_link_party_code(void) {
    return opening == COOP_PARTY_OPEN ? l.code : "";
}

const char* coop_link_party_trouble(void) {
    return opening == COOP_PARTY_OPENING ? "" : l.trouble;
}

enum openrac_match_room_reason coop_link_party_reason(void) {
    return opening == COOP_PARTY_OPENING ? OPENRAC_MATCH_ROOM_NO_REASON : l.reason;
}

/* --- The way in, on a thread of its own --- */

static void drop_messages(void) {
    /* Each that nobody took. */
    while (l.first != NULL) {
        struct message* m = l.first;

        l.first = m->next;
        free(m);
    }

    l.last = NULL;
}

/* Begins with nothing of the link before. */
static void forget_link(void) {
    /* Its server hears that this player left. */
    if (l.stream != NULL) {
        openrac_transport_close(l.stream);
        l.stream = NULL;
    }

    openrac_transport_forget(&l.ticket);
    drop_messages();
    l.code[0] = l.trouble[0] = 0;
    l.reason = OPENRAC_MATCH_ROOM_NO_REASON;
    l.session = l.peer = 0;
    l.alive = 0;
    l.out_size = l.in_size = 0;
}

/* Opens the party at the server `address`, or enters it. Returns 1 once this player is in. */
static int enter(const char* address) {
    char host[256] = "";
    char port[8] = SERVER_PORT;

    forget_link();

    /* What a hub sent need not be an address. */
    if (openrac_net_split_address(address, host, sizeof host, port, sizeof port)) {
        l.stream = openrac_transport_connect(
            host, port, CONNECT_MS, openrac_env_string("OPENRAC_PLAIN_SERVER"), &l.ticket
        );
    }

    /* No server answers there. */
    if (l.stream == NULL) {
        l.reason = OPENRAC_MATCH_ROOM_NO_SERVER;
        snprintf(l.trouble, sizeof l.trouble, "cannot reach the server %.80s", address);
        return 0;
    }

    const int64_t until = openrac_net_ms() + ENTER_MS;

    say_hello();

    /* Until the server has named the party, or refused. */
    while (l.code[0] == 0 && l.stream != NULL && !give_up) {
        link_wait(5);

        /* It says nothing. */
        if (openrac_net_ms() > until) {
            end_link(OPENRAC_MATCH_ROOM_NO_SERVER, "the server does not answer");
        }
    }

    return l.code[0] != 0 && l.stream != NULL;
}

/* Finds the servers and opens the party at the nearest, or looks for it at each. */
static int open_party(void) {
    static struct openrac_match_server servers[OPENRAC_MATCH_SERVERS];
    const struct openrac_match_asker who = {l.family, l.name, l.build};
    const int count = openrac_match_servers(l.server, &who, &give_up, servers);

    forget_link();

    /* Nobody there, or nobody to play at. */
    if (count <= 0) {
        l.reason = OPENRAC_MATCH_ROOM_NO_SERVER;
        snprintf(
            l.trouble,
            sizeof l.trouble,
            count < 0 ? "cannot reach the server %.80s" : "%.80s has no game server now",
            l.server
        );
        return 0;
    }

    /* A new room is where the first player's line is the shortest. */
    if (l.asked.code == NULL) {
        openrac_match_servers_by_distance(servers, count, &give_up);
    }

    /* A room of a code is at one of them. */
    for (int i = 0; i < count && !give_up; i++) {
        /* This one has it, or opened it. */
        if (enter(servers[i].address)) {
            return 1;
        }
    }

    return 0;
}

#ifdef _WIN32
static DWORD WINAPI open_on_thread(void* unused) {
#else
static void* open_on_thread(void* unused) {
#endif
    const int open = open_party();

    (void)unused;

    /* Said to the log as the game's thread says the rest. */
    if (!open && !give_up) {
        fprintf(stderr, "[error] party: %s\n", l.trouble);
    }

    /* The player has left meanwhile. */
    if (give_up) {
        forget_link();
        opening = COOP_PARTY_OFF;
    } else {
        opening = open ? COOP_PARTY_OPEN : COOP_PARTY_FAILED;
    }

    return 0;
}

/* Starts it. Returns 0 when there is no thread to have. */
static int start_thread(void) {
#ifdef _WIN32
    HANDLE thread = CreateThread(NULL, 0, open_on_thread, NULL, 0, NULL);

    /* Nobody waits for it. */
    if (thread != NULL) {
        CloseHandle(thread);
    }

    return thread != NULL;
#else
    pthread_t thread;
    const int made = pthread_create(&thread, NULL, open_on_thread, NULL) == 0;

    /* Nobody waits for it. */
    if (made) {
        pthread_detach(thread);
    }

    return made;
#endif
}

/* Keeps the player's texts: the caller's may change while the thread reads them. */
static void keep_asked(const struct coop_party* party) {
    snprintf(l.server, sizeof l.server, "%s", party->server);
    snprintf(l.wanted, sizeof l.wanted, "%s", party->code != NULL ? party->code : "");
    snprintf(l.family, sizeof l.family, "%s", party->family);
    snprintf(l.name, sizeof l.name, "%s", party->name);
    snprintf(l.build, sizeof l.build, "%s", party->build);
    l.asked = (struct coop_party){l.server,
                                  party->code != NULL ? l.wanted : NULL,
                                  l.family,
                                  l.name,
                                  l.build};
    l.seat = party->code == NULL ? 0 : 1;
}

int coop_link_party_begin(const struct coop_party* party) {
    /* The last one is still on its way out. */
    if (opening == COOP_PARTY_OPENING) {
        return 0;
    }

    forget_link();
    keep_asked(party);
    /* Kept from here on: every party needs them. */
    l.out = l.out != NULL ? l.out : malloc(OUT_MOST);
    l.in = l.in != NULL ? l.in : malloc(FRAME_MOST);
    give_up = 0;
    opening = COOP_PARTY_OPENING;

    /* No memory, or no thread. */
    if (l.out == NULL || l.in == NULL || !start_thread()) {
        opening = COOP_PARTY_FAILED;
        l.reason = OPENRAC_MATCH_ROOM_REFUSED;
        snprintf(l.trouble, sizeof l.trouble, "this computer has no room for a connection");
    }

    return 1;
}

int coop_link_party_state(void) {
    return opening == COOP_PARTY_OPENING && give_up ? COOP_PARTY_ENDING : opening;
}

void coop_link_party_close(void) {
    /* The thread closes what it opened. */
    if (opening == COOP_PARTY_OPENING) {
        give_up = 1;
        return;
    }

    forget_link();
    opening = COOP_PARTY_OFF;
}

const struct coop_link* coop_link_party_link(void) {
    static const struct coop_link LINK =
        {link_send, link_receive, link_wait, link_here, link_here, link_loads};

    return opening == COOP_PARTY_OPEN ? &LINK : NULL;
}

const struct coop_link* coop_link_party(const struct coop_party* party) {
    /* Not while another one ends. */
    if (!coop_link_party_begin(party)) {
        return NULL;
    }

    /* Until the thread is done. */
    while (opening == COOP_PARTY_OPENING) {
#ifdef _WIN32
        Sleep(5);
#else
        nanosleep(&(struct timespec){.tv_nsec = 5000000}, NULL);
#endif
    }

    return coop_link_party_link();
}
