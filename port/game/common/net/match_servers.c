/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See openrac/match_servers.h. Both kinds of server answer the hello, and then say in the offer that
 * follows what they take (Server docs/protocol.md, "Feature bits"): the hub alone takes the request
 * for its list. */
#include "openrac/match_servers.h"

#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <time.h>
#endif

#include "openrac/default_hub.h"
#include "openrac/host_env.h"
#include "openrac/net_frame.h"

/* The server's packets that are read or sent here, by its numbers. */
enum {
    PACKET_HELLO = 0,
    PACKET_OFFER = 6,
    PACKET_REGIONS = 8
};

/* The offer's bit of a hub: it takes PACKET_REGIONS. */
#define FEATURE_REGIONS 16
/* A game server's port when the player names none. */
#define SERVER_PORT "7770"
#define CONNECT_MS 5000
#define ANSWER_MS 5000
/* A server this slow to answer is far away or gone. */
#define DISTANCE_MS 1500
#define DISTANCES_MOST 8
/* What the hello says besides: it keeps the link alive, and speaks no relay protocol. */
#define CLIENT_KEEPS_ALIVE 4
#define PLAYERS 2
/* Longer than any frame of a hub that lists its most. */
#define FRAME_MOST 32768u

static void pause_ms(int ms) {
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    nanosleep(&(struct timespec){.tv_nsec = ms * 1000000L}, NULL);
#endif
}

unsigned openrac_match_hello(unsigned char* out, const struct openrac_match_asker* who) {
    size_t n = 4;

    openrac_net_put_u8(out, &n, PACKET_HELLO);
    openrac_net_put_text(out, &n, "OpenRAC");
    openrac_net_put_text(out, &n, who->name);
    openrac_net_put_u8(out, &n, CLIENT_KEEPS_ALIVE);
    openrac_net_put_u8(out, &n, 0); /* no relay protocol, in two bytes */
    openrac_net_put_u8(out, &n, 0);
    openrac_net_put_text(out, &n, who->build);
    openrac_net_put_u8(out, &n, 0); /* the disc's region: not said */
    openrac_net_put_u8(out, &n, PLAYERS);
    openrac_net_put_length(out, 0, n);

    return (unsigned)n;
}

/* Writes HOST:PORT, an IPv6 address in brackets. */
static void put_address(struct openrac_match_server* out, const char* host, const char* port) {
    const int v6 = strchr(host, ':') != NULL;

    snprintf(
        out->address, sizeof out->address, "%s%s%s:%s", v6 ? "[" : "", host, v6 ? "]" : "", port
    );
}

int openrac_match_read_list(
    const unsigned char* bytes,
    unsigned size,
    const char* hub,
    struct openrac_match_server out[OPENRAC_MATCH_SERVERS]
) {
    openrac_net_reader r = {bytes, size};
    const int listed = openrac_net_read_u8(&r);
    int count = 0;

    /* Each with its region, host, port and players; their names come after all of them. */
    for (int i = 0; i < listed && count < OPENRAC_MATCH_SERVERS; i++) {
        char region[64], host[256], port[8];

        /* Cut short, or a text that is none. */
        if (!openrac_net_read_field(&r, region, sizeof region)
            || !openrac_net_read_field(&r, host, sizeof host) || r.n < 8) {
            break;
        }

        const int32_t number = openrac_net_read_i32(&r);

        (void)openrac_net_read_i32(&r); /* its players */

        /* No port: a server that nobody can reach. */
        if (number <= 0 || number > 65535) {
            continue;
        }

        snprintf(port, sizeof port, "%d", (int)number);
        put_address(&out[count++], host[0] != 0 ? host : hub, port);
    }

    return count;
}

/* Hands all of `bytes` to the stream. Returns 0 when it broke or took too long. */
static int send_all(openrac_transport* stream, const uint8_t* bytes, size_t size, int64_t until) {
    /* The stream takes what its buffers hold. */
    while (size > 0) {
        const int sent = openrac_transport_write(stream, bytes, size);

        /* Broken, or too late. */
        if (sent == 0 || openrac_net_ms() > until) {
            return 0;
        }

        /* Later. */
        if (sent < 0) {
            pause_ms(2);
            continue;
        }

        bytes += sent;
        size -= (size_t)sent;
    }

    return 1;
}

/* What was read of the stream, and where its first whole frame is. */
struct inbox {
    uint8_t bytes[FRAME_MOST];
    size_t size;
};

/* Waits for the next frame of `kind` and drops the others. Returns its bytes after the number, or
 * NULL when it does not come. It stays until the next call. */
static const uint8_t* wait_for(
    openrac_transport* stream,
    struct inbox* in,
    int kind,
    size_t* size,
    int64_t until,
    const atomic_int* stop
) {
    /* Until it is here, the stream breaks or the time is over. */
    while (!*stop && openrac_net_ms() <= until) {
        openrac_net_reader r = {in->bytes, in->size};
        const size_t length = in->size >= 4 ? (uint32_t)openrac_net_read_i32(&r) : 0;

        /* Longer than any of these: not such a server. */
        if (length > sizeof in->bytes - 4) {
            return NULL;
        }

        /* A whole one: the wanted, or one to drop. */
        if (length > 0 && in->size >= 4 + length) {
            static uint8_t taken[FRAME_MOST];

            memcpy(taken, in->bytes + 4, length);
            in->size -= 4 + length;
            memmove(in->bytes, in->bytes + 4 + length, in->size);

            /* The one that was asked for. */
            if (taken[0] == kind) {
                *size = length - 1;
                return taken + 1;
            }

            continue;
        }

        const int got =
            openrac_transport_read(stream, in->bytes + in->size, sizeof in->bytes - in->size);

        /* Broken. */
        if (got == 0) {
            return NULL;
        }

        /* Later. */
        if (got < 0) {
            pause_ms(2);
        } else {
            in->size += (size_t)got;
        }
    }

    return NULL;
}

/* Asks the server at `host` and `port` who it is, and a hub for its list. */
static int ask(
    const char* host,
    const char* port,
    const struct openrac_match_asker* who,
    const atomic_int* stop,
    struct openrac_match_server out[OPENRAC_MATCH_SERVERS]
) {
    static struct inbox in;
    uint8_t hello[256];
    openrac_ticket* ticket = NULL;
    openrac_transport* stream = openrac_transport_connect(
        host, port, CONNECT_MS, openrac_env_string("OPENRAC_PLAIN_SERVER"), &ticket
    );
    int count = -1;

    /* Nobody there. */
    if (stream == NULL) {
        return -1;
    }

    const int64_t until = openrac_net_ms() + ANSWER_MS;
    size_t size = 0;

    in.size = 0;

    const uint8_t* offer = send_all(stream, hello, openrac_match_hello(hello, who), until)
                               ? wait_for(stream, &in, PACKET_OFFER, &size, until, stop)
                               : NULL;

    /* The features stand after the token, 8 bytes, and the port, 4. */
    if (offer != NULL && size > 12 && (offer[12] & FEATURE_REGIONS) != 0) {
        uint8_t request[64];
        size_t n = 4;

        openrac_net_put_u8(request, &n, PACKET_REGIONS);
        openrac_net_put_text(request, &n, who->family);
        openrac_net_put_length(request, 0, n);

        const uint8_t* list = send_all(stream, request, n, until)
                                  ? wait_for(stream, &in, PACKET_REGIONS, &size, until, stop)
                                  : NULL;

        /* A hub that does not answer is as good as none. */
        count = list != NULL ? openrac_match_read_list(list, (unsigned)size, host, out) : -1;
    } else if (offer != NULL) {
        put_address(&out[0], host, port);
        count = 1;
    }

    openrac_transport_close(stream);
    openrac_transport_forget(&ticket);

    return count;
}

int openrac_match_servers(
    const char* address,
    const struct openrac_match_asker* who,
    const atomic_int* stop,
    struct openrac_match_server out[OPENRAC_MATCH_SERVERS]
) {
    char host[256] = "";
    char port[8] = "";

    /* Not an address. */
    if (!openrac_net_split_address(address, host, sizeof host, port, sizeof port) || host[0] == 0) {
        return -1;
    }

    /* The player named the port. */
    if (port[0] != 0) {
        return ask(host, port, who, stop, out);
    }

    const int count = ask(host, SERVER_PORT, who, stop, out);

    return count >= 0 || *stop ? count : ask(host, OPENRAC_DEFAULT_HUB_PORT, who, stop, out);
}

/* The milliseconds until the server takes a connection, INT32_MAX when it takes none. */
static int64_t distance_of(const char* address) {
    char host[256] = "";
    char port[8] = SERVER_PORT;

    /* What a hub sent need not be an address. */
    if (!openrac_net_split_address(address, host, sizeof host, port, sizeof port)) {
        return INT32_MAX;
    }

    const int64_t from = openrac_net_ms();
    openrac_ticket* ticket = NULL;
    openrac_transport* stream = openrac_transport_connect(
        host, port, DISTANCE_MS, openrac_env_string("OPENRAC_PLAIN_SERVER"), &ticket
    );
    const int64_t took = openrac_net_ms() - from;

    /* It is not there. */
    if (stream == NULL) {
        return INT32_MAX;
    }

    openrac_transport_close(stream);

    return took;
}

void openrac_match_servers_by_distance(
    struct openrac_match_server* servers, int count, const atomic_int* stop
) {
    int64_t away[OPENRAC_MATCH_SERVERS];

    /* One alone is the nearest. */
    if (count < 2) {
        return;
    }

    /* The first few are asked: a player waits meanwhile. */
    for (int i = 0; i < count; i++) {
        away[i] = i < DISTANCES_MOST && !*stop ? distance_of(servers[i].address) : INT32_MAX;
    }

    /* Each goes before those that are farther; the list's order stands among equals. */
    for (int i = 1; i < count; i++) {
        const struct openrac_match_server server = servers[i];
        const int64_t own = away[i];
        int at = i;

        /* The farther ones move up by one. */
        for (; at > 0 && away[at - 1] > own; at--) {
            away[at] = away[at - 1];
            servers[at] = servers[at - 1];
        }

        away[at] = own;
        servers[at] = server;
    }
}
