/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The link to the hub (openrac/mp_hub.h): the Server's docs/protocol.md and docs/hub.md. */
#include "openrac/mp_hub.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mp_text.h"
#include "openrac/game_host.h"
#include "openrac/host_env.h"
#include "openrac/net_wire.h"
#include "openrac/player_login.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <pthread.h>
#endif

#define CONNECT_MS 3000
#define SIGN_IN_MS 15000
#define GAP_MS 1000   /* no frame was drawn for this long: the hub was not silent, a map loaded */
#define SILENT_MS 90000
#define LIST_WAIT_MS 3000 /* a hub without a server does not say so */
#define RETRY_MS 4000
#define RETRY_MOST_MS 60000
#define SERVERS 64
#define IN_BYTES 0x8000
#define OUT_BYTES 0x4000
#define FRAME_MOST (IN_BYTES - 4)

typedef openrac_net_reader reader;

/* A connection being made. Whoever is through second frees it. */
enum { WORKING, DONE, DROPPED };

typedef struct {
    char host[254], port[16];
    openrac_transport* stream;
    openrac_ticket* ticket;
    atomic_int state;
} connecting;

enum phase {
    GREETING,
    OFFER,
    CHALLENGE,
    PROOF,
    SIGNED_IN
};

static struct {
    enum openrac_hub_state state;
    enum phase phase;
    openrac_hub_game game;
    char host[254], port[16], name[17];

    connecting* job;           /* kept with its link, which saves tickets into it */
    openrac_transport* stream; /* the job's, once connected */
    int64_t opened, pumped, heard, alive, retry, entered;
    int tries;

    uint8_t in[IN_BYTES], out[OUT_BYTES];
    size_t in_size, out_size, frame, head;
    int tokens;
    int64_t tokens_at;

    int32_t account;
    int index, reason;
    char words[128];
    openrac_hub_server server[SERVERS];
    int servers;
} hub;

/* ---- Connecting ---- */

/* Logs each transition, even two in one tick. Only local text and error numbers reach the log. */
static void change_state(enum openrac_hub_state state, const char* reason) {
    static const char* const names[] = {
        [OPENRAC_HUB_OFF] = "off",
        [OPENRAC_HUB_CONNECTING] = "connecting",
        [OPENRAC_HUB_SIGNING_IN] = "signing in",
        [OPENRAC_HUB_READY] = "ready",
        [OPENRAC_HUB_DIRECT] = "direct",
        [OPENRAC_HUB_LOST] = "lost",
        [OPENRAC_HUB_REFUSED] = "refused",
    };
    char line[128];

    /* A second close has nothing new to report. */
    if (state == hub.state) {
        return;
    }

    hub.state = state;
    snprintf(line, sizeof line, "online: hub %s, %s", names[state], reason);
    openrac_game_note(line);
}

static void job_free(connecting* job) {
    if (job->stream != NULL) {
        openrac_transport_close(job->stream);
    }

    openrac_transport_forget(&job->ticket);
    free(job);
}

#ifdef _WIN32
static DWORD WINAPI connect_worker(void* argument) {
#else
static void* connect_worker(void* argument) {
#endif
    connecting* job = argument;

    job->stream = openrac_transport_connect(
        job->host, job->port, CONNECT_MS, openrac_env_string("OPENRAC_PLAIN_SERVER"), &job->ticket
    );

    if (atomic_exchange(&job->state, DONE) == DROPPED) {
        job_free(job);
    }

    return 0;
}

static connecting* job_start(void) {
    connecting* job = calloc(1, sizeof *job);

    if (job == NULL) {
        return NULL;
    }

    memcpy(job->host, hub.host, sizeof job->host);
    memcpy(job->port, hub.port, sizeof job->port);
#ifdef _WIN32
    HANDLE thread = CreateThread(NULL, 0, connect_worker, job, 0, NULL);
    const int started = thread != NULL;

    if (started) {
        CloseHandle(thread);
    }
#else
    pthread_t thread;
    const int started = pthread_create(&thread, NULL, connect_worker, job) == 0;

    if (started) {
        pthread_detach(thread);
    }
#endif

    if (!started) {
        free(job);
        return NULL;
    }

    return job;
}

static void hang_up(void) {
    if (hub.job != NULL && atomic_exchange(&hub.job->state, DROPPED) == DONE) {
        job_free(hub.job);
    }

    hub.job = NULL;
    hub.stream = NULL;
    hub.in_size = hub.out_size = hub.head = 0;
    hub.account = 0;
    hub.index = 0;
}

/* A lost link is tried again, each time a little later. The servers stay listed meanwhile. */
static void lost(const char* reason) {
    const int64_t wait = (int64_t)RETRY_MS << (hub.tries < 4 ? hub.tries : 4);

    hang_up();
    hub.tries++;
    hub.retry = openrac_net_ms() + (wait < RETRY_MOST_MS ? wait : RETRY_MOST_MS);
    change_state(OPENRAC_HUB_LOST, reason);
}

/* Keeps the refusal for the menu without logging text supplied by the peer. */
static void refused(int reason) {
    char why[32];

    hang_up();
    hub.reason = reason;
    snprintf(why, sizeof why, "reason %d", reason);
    change_state(OPENRAC_HUB_REFUSED, why);
}

/* ---- Writing ---- */

static int begin(int packet) {
    if (hub.stream == NULL || hub.out_size > sizeof hub.out / 2) {
        return 0;
    }

    hub.frame = hub.out_size;
    hub.out_size += 4;
    openrac_net_put_u8(hub.out, &hub.out_size, packet);

    return 1;
}

static void u8(int v) {
    openrac_net_put_u8(hub.out, &hub.out_size, v);
}

static void i32(int32_t v) {
    openrac_net_put_i32(hub.out, &hub.out_size, v);
}

static void text(const char* s) {
    openrac_net_put_text(hub.out, &hub.out_size, s);
}

static void end(void) {
    openrac_net_put_length(hub.out, hub.frame, hub.out_size);
}

static int send(int packet, const uint8_t* body, size_t size) {
    if (hub.state != OPENRAC_HUB_READY || size > sizeof hub.out / 2 - 8 || !begin(packet)) {
        return 0;
    }

    openrac_net_put_bytes(hub.out, &hub.out_size, body, size);
    end();

    return 1;
}

/* Sends as many queued frames as the link and its budget allow. */
static void flush(void) {
    if (hub.stream == NULL || hub.out_size == 0) {
        return;
    }

    const size_t due = openrac_net_paced(
        hub.out, hub.out_size, hub.head, &hub.tokens, &hub.tokens_at, openrac_net_ms()
    );
    size_t sent = 0;

    while (sent < due) {
        const int n = openrac_transport_write(hub.stream, hub.out + sent, due - sent);

        /* A closed stream cannot take the rest of the queue. */
        if (n == 0) {
            lost("write failed");
            return;
        }

        if (n < 0) {
            break;
        }

        sent += (size_t)n;
    }

    memmove(hub.out, hub.out + sent, hub.out_size - sent);
    hub.out_size -= sent;
    hub.head = due - sent;
}

static void greet(void) {
    begin(PACKET_HELLO);
    text(hub.game.version);
    text(hub.name);
    u8(CLIENT_SLOTS | CLIENT_KEEPS_ALIVE | CLIENT_KEYS | CLIENT_INTEGRITY | CLIENT_POLICY
       | CLIENT_CHAT | CLIENT_EXTENDED);
    u8(RELAY_PROTOCOL >> 8);
    u8(RELAY_PROTOCOL);
    text(openrac_build_commit());
    u8(hub.game.region);
    u8(hub.game.players);
    text("none"); /* openrac_hub_open refused a game with mods */
    i32(EXT_RESULTS | EXT_FILTERS);
    end();
}

/* ---- Reading ---- */

/* What a watching client is told of a server beside its players. An older hub sends less of it. */
static int read_details(openrac_hub_server* s, reader r) {
    if (r.n < 4) {
        return r.n == 0;
    }

    s->games = openrac_net_read_i32(&r);

    if (s->games < 0 || r.n == 0) {
        return s->games >= 0;
    }

    if (!openrac_net_read_field(&r, s->about, sizeof s->about) || r.n != 10) {
        return 0;
    }

    s->capacity = openrac_net_read_i32(&r);
    s->modes = openrac_net_read_u8(&r);
    s->flags = openrac_net_read_u8(&r);
    s->admins = openrac_net_read_i32(&r);

    return s->capacity > 0 && s->capacity <= 65535 && s->admins >= 0 && s->admins <= 65535;
}

/* Its host, "" for the hub's own address, its port and its players. */
static int read_address(openrac_hub_server* s, reader* r) {
    if (r->n < 10) {
        return 0;
    }

    const size_t length = (size_t)r->p[0] * 256 + r->p[1];

    /* A name that is cut or goes on past a zero would be another server's. */
    if (length != 0xFFFF
        && (length > 253 || length > r->n - 10 || memchr(r->p + 2, 0, length) != NULL)) {
        return 0;
    }

    openrac_net_read_text(r, s->host, sizeof s->host);

    if (s->host[0] == 0) {
        memcpy(s->host, hub.host, sizeof s->host);
    }

    s->port = openrac_net_read_i32(r);
    s->players = openrac_net_read_i32(r);

    return mp_text_prints(s->host) && s->port > 0 && s->port <= 65535 && s->players >= 0;
}

static void on_servers(reader r) {
    const int operation = openrac_net_read_u8(&r);
    const int32_t id = openrac_net_read_i32(&r);
    int at = 0;

    while (at < hub.servers && hub.server[at].id != id) {
        at++;
    }

    if (id <= 0) {
        return;
    }

    if (operation == SERVERS_ADDED) {
        openrac_hub_server row = {.id = id, .games = -1};

        if (!openrac_net_read_field(&r, row.region, sizeof row.region)
            || !openrac_net_read_field(&r, row.name, sizeof row.name) || !read_address(&row, &r)
            || !read_details(&row, r) || at == SERVERS) {
            return;
        }

        hub.server[at] = row;
        hub.servers += at == hub.servers;
    } else if (operation == SERVERS_CHANGED && at < hub.servers && r.n >= 4) {
        openrac_hub_server row = hub.server[at];

        row.players = openrac_net_read_i32(&r);

        if (row.players >= 0 && read_details(&row, r)) {
            hub.server[at] = row;
        }
    } else if (operation == SERVERS_REMOVED && at < hub.servers) {
        hub.servers--;
        memmove(
            &hub.server[at],
            &hub.server[at + 1],
            (size_t)(hub.servers - at) * sizeof hub.server[0]
        );
    }
}

/* The offer: a token, a port, then what the server can do. A hub lists servers. */
static void on_offer(reader r) {
    if (hub.phase != OFFER || r.n < 13) {
        refused(ERROR_SESSION_INVALID);
        return;
    }

    if (!(r.p[12] & FEATURE_SERVERS)) {
        hang_up();
        change_state(OPENRAC_HUB_DIRECT, "game server offer");
        return;
    }

    if (!(r.p[12] & FEATURE_KEYS) || !openrac_transport_secure(hub.stream)) {
        refused(ERROR_SESSION_INVALID);
        return;
    }

    begin(PACKET_ACCOUNT);
    u8(ACCOUNT_BEGIN);
    end();
    hub.phase = CHALLENGE;
}

static int on_challenge(reader r) {
    char answer[4096];
    const size_t size = (size_t)openrac_net_read_u16(&r);

    if (hub.phase != CHALLENGE || size == 0 || size != r.n) {
        return 0;
    }

    const enum openrac_login_result result =
        openrac_player_answer(1, (const char*)r.p, size, answer, sizeof answer);

    if (result == OPENRAC_LOGIN_FAILED) {
        return 0;
    }

    begin(PACKET_ACCOUNT);
    u8(result == OPENRAC_LOGIN_GUEST ? ACCOUNT_GUEST : ACCOUNT_PROOF);

    if (result == OPENRAC_LOGIN_GUEST) {
        text(hub.name);
    }

    text(answer);
    end();
    hub.phase = PROOF;

    return 1;
}

/* Starts watching the game's servers after a valid login. */
static int on_logged_in(reader r) {
    if (hub.phase != PROOF || r.n < 14 || openrac_net_read_i32(&r) != 0) {
        return 0;
    }

    hub.account = openrac_net_read_i32(&r);

    if (hub.account < 0) {
        return 0;
    }

    hub.phase = SIGNED_IN;
    change_state(OPENRAC_HUB_READY, "watching servers");
    hub.tries = 0;
    /* It sends every server again, and says nothing about those that left meanwhile. */
    hub.servers = 0;
    hub.entered = openrac_net_ms();
    begin(PACKET_SERVERS);
    u8(SERVERS_WATCH);
    text(hub.game.family);
    u8(2); /* what each is like, not its players alone */
    end();

    return 1;
}

/* Handles a complete hub packet, including errors that close the link. */
static void on_frame(int packet, reader r) {
    switch (packet) {
        case PACKET_HELLO:
            if (hub.phase != GREETING || openrac_net_read_i32(&r) <= 0) {
                refused(ERROR_SESSION_INVALID);
                return;
            }

            hub.phase = OFFER;
            break;
        case PACKET_UDP:
            on_offer(r);
            break;
        case PACKET_ACCOUNT: {
            const int operation = openrac_net_read_u8(&r);

            if (!(operation == ACCOUNT_CHALLENGE   ? on_challenge(r)
                  : operation == ACCOUNT_LOGGED_IN ? on_logged_in(r)
                                                   : 0)) {
                refused(ERROR_SESSION_INVALID);
            }

            break;
        }
        case PACKET_SERVERS:
            if (hub.phase == SIGNED_IN) {
                on_servers(r);
            }

            break;
        case PACKET_RESULTS:
            /* The byte is the newest game its ladder knows. */
            if (r.n == 2 && r.p[0] == RESULTS_INDEX && r.p[1] >= 1
                && openrac_transport_secure(hub.stream)) {
                hub.index = 1;
            }

            break;
        case PACKET_STATS:
            if (hub.phase == SIGNED_IN) {
                openrac_ladder_packet(r);
            }

            break;
        case PACKET_ERROR: {
            const int reason = openrac_net_read_u8(&r);

            hub.words[0] = 0;

            if (r.n >= 2) {
                openrac_net_read_text(&r, hub.words, sizeof hub.words);
            }

            /* WATCH follows sign-in and may be the first request to name an unsupported family. */
            const int version = reason == ERROR_INCOMPATIBLE || reason == ERROR_OTHER_GAME;
            const int watch = version && !hub.servers && openrac_hub_waits();

            /* A refused ladder request leaves the server list available. */
            if (hub.phase == SIGNED_IN && !watch) {
                openrac_ladder_refused();
            } else {
                refused(reason);
            }

            break;
        }
        default:
            break;
    }
}

/* Reads complete frames before treating a close after a refusal as a lost link. */
static void receive(int64_t now) {
    int closed = 0;

    /* A refusal and the end of the stream can arrive together. */
    while (hub.stream != NULL && hub.in_size < sizeof hub.in) {
        const int n =
            openrac_transport_read(hub.stream, hub.in + hub.in_size, sizeof hub.in - hub.in_size);

        /* A negative result leaves the stream open for another tick. */
        if (n <= 0) {
            closed = n == 0;
            break;
        }

        hub.in_size += (size_t)n;
        hub.heard = now;
    }

    size_t at = 0;

    while (hub.stream != NULL && hub.in_size - at >= 5) {
        reader length = {hub.in + at, 4};
        const int32_t size = openrac_net_read_i32(&length);

        if (size < 1 || size > FRAME_MOST) {
            refused(ERROR_SESSION_INVALID);
            return;
        }

        if (hub.in_size - at - 4 < (size_t)size) {
            break;
        }

        on_frame(hub.in[at + 4], (reader){hub.in + at + 5, (size_t)size - 1});
        at += 4 + (size_t)size;
    }

    /* A refusal or a direct offer already ended this connection. */
    if (closed && hub.stream != NULL) {
        lost("connection closed");
        return;
    }

    /* A link that ended meanwhile holds nothing. */
    if (hub.in_size >= at) {
        memmove(hub.in, hub.in + at, hub.in_size - at);
        hub.in_size -= at;
    }
}

/* ---- For the game ---- */

/* Starts a new connection without blocking the menu. */
static void connect_now(void) {
    hub.job = job_start();
    /* A retry follows a lost link without a new request from the player. */
    change_state(OPENRAC_HUB_CONNECTING, hub.tries ? "retry" : "opening link");

    /* A worker that could not start can be tried again. */
    if (hub.job == NULL) {
        lost("cannot start connection");
    }
}

int openrac_hub_open(const char* address, const char* name, const openrac_hub_game* game) {
    openrac_hub_close();
    snprintf(hub.port, sizeof hub.port, "7177");

    /* The greeting can declare a clean game only when no mod changes play. */
    if (openrac_game_online_mod(0).id != NULL) {
        refused(ERROR_MODS);
        return 0;
    }

    /* Bad addresses never start a connection worker. */
    if (!openrac_net_split_address(address, hub.host, sizeof hub.host, hub.port, sizeof hub.port)) {
        return 0;
    }

    snprintf(hub.name, sizeof hub.name, "%.16s", name);
    hub.game = *game;
    connect_now();

    return 1;
}

void openrac_hub_close(void) {
    hang_up();
    change_state(OPENRAC_HUB_OFF, "link closed");
    memset(&hub, 0, sizeof hub);
}

void openrac_hub_tick(void) {
    const int64_t now = openrac_net_ms();

    if (hub.state == OPENRAC_HUB_LOST && now >= hub.retry) {
        connect_now();
    }

    if (hub.stream == NULL && hub.job != NULL && atomic_load(&hub.job->state) == DONE) {
        hub.stream = hub.job->stream;

        if (hub.stream == NULL) {
            lost("cannot connect");
            return;
        }

        change_state(OPENRAC_HUB_SIGNING_IN, "connected");
        hub.phase = GREETING;
        hub.opened = hub.heard = hub.pumped = hub.alive = now;
        hub.tokens_at = 0;
        greet();
    }

    if (hub.stream == NULL) {
        return;
    }

    if (now - hub.pumped > GAP_MS) {
        hub.heard = now;
        hub.opened += now - hub.pumped;
    }

    hub.pumped = now;
    receive(now);

    if (hub.stream == NULL) {
        return;
    }

    if ((hub.phase != SIGNED_IN && now - hub.opened > SIGN_IN_MS) || now - hub.heard > SILENT_MS) {
        lost("timed out");
        return;
    }

    if (now - hub.alive >= HUB_KEEP_ALIVE_MS && begin(PACKET_TIME)) {
        hub.alive = now;
        i32((int32_t)(now >> 32));
        i32((int32_t)now);
        end();
    }

    flush();
}

enum openrac_hub_state openrac_hub_state(void) {
    return hub.state;
}

int32_t openrac_hub_account(void) {
    return hub.account;
}

int openrac_hub_reason(const char** words) {
    *words = hub.words;
    return hub.reason;
}

int openrac_hub_waits(void) {
    /* A full server may arrive in a packet of its own before a server with room. */
    return hub.state == OPENRAC_HUB_CONNECTING || hub.state == OPENRAC_HUB_SIGNING_IN
           || (hub.state == OPENRAC_HUB_READY && openrac_net_ms() - hub.entered < LIST_WAIT_MS);
}

const openrac_hub_server* openrac_hub_servers(int* count) {
    *count = hub.servers;
    return hub.server;
}

int openrac_hub_index(void) {
    return hub.index;
}

void openrac_hub_result(reader signed_result) {
    uint8_t body[2050];
    size_t size = 0;

    if (!hub.index || hub.account <= 0 || signed_result.n > sizeof body - 1) {
        return;
    }

    openrac_net_put_u8(body, &size, RESULTS_SIGNED_RESULT);
    openrac_net_put_bytes(body, &size, signed_result.p, signed_result.n);
    send(PACKET_RESULTS, body, size);
}

openrac_ladder_source openrac_hub_ladder(void) {
    const int has = hub.state == OPENRAC_HUB_READY && hub.index && hub.account > 0;

    return (openrac_ladder_source
    ){.send = has ? send : NULL, .account = hub.account, .family = hub.game.family};
}
