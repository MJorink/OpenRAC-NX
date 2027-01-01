/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * SERVERS: those the hub lists (openrac/mp_hub.h), those the player added by address and those whose
 * rules were accepted (common/lib/mp_known.c). Each is asked for its status over a connection of its
 * own (mp_status.c), one after another. Up Your Arsenal's mp_servers.c does the same. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../common/lib/mp_known.h"
#include "../../common/lib/mp_status.h"
#include "mp_front_live.h"
#include "openrac/mp_hub.h"
#include "openrac/net_frame.h"
#include "openrac/net_wire.h"
#include "openrac/social.h"

/* A bare host may run a standalone server or a directory. */
#define DEFAULT_PORT 7770
#define HUB_PORT 7177
#define HOST_CHARACTERS "0123456789abcdefghijklmnopqrstuvwxyz.:-_"
#define ASK_MS 5000
/* How old the numbers of the server the player is on get, while a page shows them. */
#define HERE_MS 15000
#define SERVERS 64
/* The flags of an answer. */
#define STATUS_VOICE 1
#define STATUS_RANKED 2
#define STATUS_LOCKED 4

struct server {
    char host[254];
    int port, own, hub;
    int asked; /* 1 while a question is due, 2 after it */
    int live;  /* 1 once it answered */
    int players, capacity, games, admins, flags, ping;
    char name[64], region[32], about[200];
};

static struct {
    struct server row[SERVERS];
    int count;
    openrac_front_server shown[SERVERS];
    mp_status_job* job;
    int64_t asked;
} servers;

/* Keeps an omitted port distinct from an explicit game port. */
static int split(const char* text, char host[254], char port[16]) {
    char line[262];
    size_t length = 0;

    /* Names in the saved list use lower case and no spaces. */
    for (const char* at = text; *at != 0; at++) {
        /* A truncated host could name a different machine. */
        if (length + 1 >= sizeof line) {
            return 0;
        }

        /* Ignore spaces the player put around the host or the port. */
        if (*at != ' ') {
            line[length++] = (char)(*at >= 'A' && *at <= 'Z' ? *at - 'A' + 'a' : *at);
        }
    }

    line[length] = 0;
    port[0] = 0;

    return openrac_net_split_address(line, host, 254, port, 16)
           && strspn(host, HOST_CHARACTERS) == strlen(host);
}

int rac4_front_split(const char* text, char host[254]) {
    char port[16];

    /* Only valid game addresses can be saved or used to ask for rules. */
    if (!split(text, host, port)) {
        return 0;
    }

    /* A game address without a port uses the standalone server's port. */
    return port[0] ? atoi(port) : DEFAULT_PORT;
}

/* Brackets keep the port separate from an IPv6 host. */
static void format_address(char out[262], const char* host, int port) {
    snprintf(out, 262, strchr(host, ':') ? "[%s]:%d" : "%s:%d", host, port);
}

int rac4_front_address(const char* text, char out[262], char fallback[262]) {
    char host[254], port[16];

    /* An invalid address leaves the current connection alone. */
    if (!split(text, host, port)) {
        return 0;
    }

    /* Only a player who omitted the port asked to try both services. */
    if (fallback != NULL) {
        fallback[0] = 0;

        /* An explicit port always takes precedence. */
        if (!port[0]) {
            format_address(fallback, host, DEFAULT_PORT);
        }
    }

    /* The launcher and the title menu also start at the hub port. */
    format_address(out, host, port[0] ? atoi(port) : HUB_PORT);

    return 1;
}

/* Writes a row's address as the game client takes it. */
static void write_address(char out[262], const struct server* s) {
    format_address(out, s->host, s->port);
}

static uint64_t key_of(const struct server* s) {
    uint64_t hash = 0xCBF29CE484222325u;

    for (const char* at = s->host; *at != 0; at++) {
        hash = (hash ^ (uint8_t)*at) * 0x100000001B3u;
    }

    hash = (hash ^ (uint64_t)s->port) * 0x100000001B3u;

    return hash != 0 ? hash : 1;
}

static struct server* find(const char* host, int port) {
    for (int n = 0; n < servers.count; n++) {
        if (servers.row[n].port == port && strcmp(servers.row[n].host, host) == 0) {
            return &servers.row[n];
        }
    }

    return NULL;
}

static struct server* put(const char* host, int port, int own, const char* name) {
    struct server* s = find(host, port);

    if (s == NULL && servers.count < SERVERS) {
        s = &servers.row[servers.count++];
        *s = (struct server){
            .port = port, .asked = 1, .games = -1, .admins = -1, .ping = -1 /* asked at once */
        };
        snprintf(s->host, sizeof s->host, "%s", host);
        snprintf(s->name, sizeof s->name, "%s", name[0] != 0 ? name : host);
    }
    if (s != NULL) {
        s->own |= own;
    }

    return s;
}

/* The hub keeps counting its servers; how far one is, only the server itself can say. */
static void put_listed(const openrac_hub_server* from) {
    struct server* s = put(from->host, from->port, 0, from->name);

    if (s == NULL) {
        return;
    }

    s->hub = s->live = 1;
    s->players = from->players;
    s->games = from->games;
    s->capacity = from->capacity;
    s->flags = from->flags;
    s->admins = from->capacity > 0 ? from->admins : -1;
    snprintf(s->region, sizeof s->region, "%s", from->region);
    snprintf(s->about, sizeof s->about, "%s", from->about);
}

/* Lists the servers. What is known of one that stays is kept. */
static void list(void) {
    static struct server old[SERVERS];
    const int before = servers.count;
    const char* named = rac4_front_hub_direct();
    char host[254];
    int count;

    memcpy(old, servers.row, sizeof old);
    servers.count = 0;

    if (named[0] != 0) {
        const int port = rac4_front_split(named, host);

        if (port != 0) {
            put(host, port, 0, "");
        }
    }

    const openrac_hub_server* listed = openrac_hub_servers(&count);

    for (int n = 0; n < count; n++) {
        put_listed(&listed[n]);
    }

    const mp_known_server* known = mp_known(&count);

    for (int n = 0; n < count; n++) {
        if (known[n].added || known[n].key[0] != 0) {
            put(known[n].host, known[n].port, known[n].added, known[n].name);
        }
    }

    for (int n = 0; n < before; n++) {
        struct server* s = find(old[n].host, old[n].port);

        if (s != NULL) {
            const struct server now = *s;

            *s = old[n];
            s->own = now.own;
            s->hub = now.hub;

            /* What the hub says is newer than the last answer; an older hub says less. */
            if (now.hub) {
                s->live = 1;
                s->players = now.players;
                s->games = now.capacity > 0 ? now.games : s->games;
                s->capacity = now.capacity > 0 ? now.capacity : s->capacity;
                s->flags = now.capacity > 0 ? now.flags : s->flags;
                s->admins = now.capacity > 0 ? now.admins : s->admins;
            }
        }
    }
}

/* Reads a server's answer (OpenRAC/Server README, "Server status"). */
static int read_answer(struct server* s, const mp_status_job* job) {
    openrac_net_reader r = {job->reply, (size_t)job->size};
    struct server answer = *s;

    if (r.n < 2 || openrac_net_read_u8(&r) != PACKET_STATUS
        || openrac_net_read_u8(&r) != STATUS_BROWSER
        || !openrac_net_read_field(&r, answer.name, sizeof answer.name)
        || !openrac_net_read_field(&r, answer.region, sizeof answer.region) || r.n < 20) {
        return 0;
    }

    answer.players = openrac_net_read_i32(&r);
    answer.games = openrac_net_read_i32(&r);

    if (!openrac_net_read_field(&r, answer.about, sizeof answer.about) || r.n != 10) {
        return 0;
    }

    answer.capacity = openrac_net_read_i32(&r);
    openrac_net_read_u8(&r); /* Up Your Arsenal's modes */
    answer.flags = openrac_net_read_u8(&r);
    answer.admins = openrac_net_read_i32(&r);

    if (answer.players < 0 || answer.games < 0 || answer.capacity <= 0 || answer.admins < 0) {
        return 0;
    }

    if (answer.name[0] == 0) {
        snprintf(answer.name, sizeof answer.name, "%.*s", (int)sizeof answer.name - 1, s->host);
    }

    answer.ping = job->ping;
    *s = answer;

    return 1;
}

static void ask_next(void) {
    if (servers.job != NULL) {
        if (!mp_status_done(servers.job)) {
            return;
        }

        /* The list may have changed since the question. */
        struct server* s = find(servers.job->host, servers.job->port);

        if (s != NULL) {
            s->live = read_answer(s, servers.job) || s->hub;
            s->asked = 2;
        }

        mp_status_drop(servers.job);
        servers.job = NULL;
    }

    for (int n = 0; n < servers.count && servers.job == NULL; n++) {
        if (servers.row[n].asked == 1) {
            servers.job = mp_status_ask(servers.row[n].host, servers.row[n].port, "", STATUS_BROWSER);
            servers.row[n].asked = servers.job != NULL ? 1 : 2;
        }
    }
}

void rac4_front_ask_servers(void) {
    const int64_t now = openrac_net_ms();

    if (servers.asked != 0 && now - servers.asked < ASK_MS) {
        return;
    }

    servers.asked = now;
    list();

    for (int n = 0; n < servers.count; n++) {
        servers.row[n].asked = 1;
    }
}

void rac4_front_ask_here(const char* here, int at_once) {
    const int64_t now = openrac_net_ms();

    if (!at_once && now - servers.asked < HERE_MS) {
        return;
    }

    for (int n = 0; n < servers.count; n++) {
        char address[262];

        write_address(address, &servers.row[n]);

        if (strcmp(address, here) == 0) {
            servers.row[n].asked = 1;
            servers.asked = now;
        }
    }
}

static int is_listed(const char list[][261], int count, const char* address) {
    for (int n = 0; n < count; n++) {
        if (strcmp(list[n], address) == 0) {
            return 1;
        }
    }

    return 0;
}

void rac4_front_fill_servers(openrac_front_state* state, const char* here) {
    const openrac_social_profile* profile = openrac_social_read();

    list();
    ask_next();

    for (int n = 0; n < servers.count; n++) {
        const struct server* s = &servers.row[n];
        openrac_front_server* out = &servers.shown[n];
        char address[262];

        write_address(address, s);
        *out = (openrac_front_server){.key = key_of(s),
                                      .players = s->players,
                                      .capacity = s->capacity,
                                      .games = s->games,
                                      .ping = s->live ? s->ping : -1,
                                      .admins = s->admins};
        /* The hub lists community servers too. It gives no proof of who runs one. */
        out->flags |= strcmp(address, here) == 0 ? OPENRAC_FRONT_SERVER_HERE : 0;
        out->flags |= s->own ? OPENRAC_FRONT_SERVER_OWN : 0;
        out->flags |= s->asked == 2 && !s->live ? OPENRAC_FRONT_SERVER_AWAY : 0;
        out->flags |= s->flags & STATUS_VOICE ? OPENRAC_FRONT_SERVER_VOICE : 0;
        out->flags |= s->flags & STATUS_RANKED ? OPENRAC_FRONT_SERVER_RANKED : 0;
        out->flags |= s->flags & STATUS_LOCKED ? OPENRAC_FRONT_SERVER_LOCKED : 0;

        if (profile != NULL) {
            out->flags |= is_listed(profile->favourites, profile->favourite_count, address)
                              ? OPENRAC_FRONT_SERVER_FAVOURITE
                              : 0;
            out->flags |= is_listed(profile->recent, profile->recent_count, address)
                              ? OPENRAC_FRONT_SERVER_RECENT
                              : 0;
        }

        for (int k = 0; profile != NULL && k < profile->friend_count; k++) {
            out->friends +=
                profile->friends[k].online
                && strncmp(profile->friends[k].server, address, strlen(address)) == 0;
        }

        out->flags |= out->friends > 0 ? OPENRAC_FRONT_SERVER_FRIENDS : 0;
        snprintf(out->name, sizeof out->name, "%s", s->name);
        snprintf(out->region, sizeof out->region, "%s", s->region);
        snprintf(out->about, sizeof out->about, "%s", s->about);
    }

    state->servers = servers.shown;
    state->server_count = servers.count;
}

int rac4_front_official(const char* host, int port) {
    const struct server* s = find(host, port);

    return s != NULL && (servers.shown[s - servers.row].flags & OPENRAC_FRONT_SERVER_OFFICIAL);
}

int rac4_front_server_address(uint64_t key, char out[262]) {
    out[0] = 0;

    /* A refresh may have moved or removed the selected row. */
    for (int n = 0; n < servers.count; n++) {
        const struct server* s = &servers.row[n];

        /* The hub already identifies its listings as game servers. */
        if (key_of(s) == key) {
            write_address(out, s);
            return s->own && !s->hub;
        }
    }

    return 0;
}

void rac4_front_first_server(char out[262]) {
    out[0] = 0;

    /* Saved servers remain choices on the page while the hub answers. */
    if (openrac_hub_state() == OPENRAC_HUB_DIRECT) {
        snprintf(out, 262, "%s", rac4_front_hub_direct());
        return;
    }

    /* A lost hub keeps its old rows for browsing. */
    if (openrac_hub_state() != OPENRAC_HUB_READY) {
        return;
    }

    int count;
    const openrac_hub_server* listed = openrac_hub_servers(&count);

    /* Leave full and password-protected servers for the player to choose. */
    for (int n = 0; n < count; n++) {
        const openrac_hub_server* s = &listed[n];

        /* Older hubs omit capacity, so zero means unknown. */
        if (!(s->flags & STATUS_LOCKED) && (!s->capacity || s->players < s->capacity)) {
            format_address(out, s->host, s->port);
            return;
        }
    }
}

int rac4_front_add_server(const char* text, char out[262]) {
    char host[254];
    const int port = rac4_front_split(text, host);

    if (port == 0 || !mp_known_add(host, port)) {
        return 0;
    }

    list();
    servers.asked = 0;

    const struct server* s = find(host, port);

    if (s != NULL) {
        write_address(out, s);
    }

    return s != NULL;
}

void rac4_front_remove_server(uint64_t key) {
    for (int n = 0; n < servers.count; n++) {
        if (key_of(&servers.row[n]) == key) {
            mp_known_remove(servers.row[n].host, servers.row[n].port);
            list();
            return;
        }
    }
}
