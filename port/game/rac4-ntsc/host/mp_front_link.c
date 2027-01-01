/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What the online screens know from a server beyond the room (mp_client.c): the hub's list, the
 * game list with its rooms' rules, its notices and pages, its staff, its ladder. The shared files
 * do the talking (openrac/mp_server.h, openrac/mp_hub.h, openrac/mp_listing.h); this one is the
 * wire between them and the client. */
#include <stdio.h>
#include <string.h>

#include "coop_online.h"
#include "mp_front_live.h"
#include "mp_match.h"
#include "mp_net.h"
#include "openrac/host_env.h"
#include "openrac/mp_hub.h"
#include "openrac/mp_server.h"
#include "openrac/net_wire.h"
#include "openrac/player_login.h"
#include "rac4_version.h"

#define HUB_ADDRESS "hub.openrac.dev:7177"
/* A result as a server signs it: a name and a version, ids, a hash, then the signature. */
#define RESULT_DOMAIN "OpenRAC/SIGNED_RESULT"
#define RESULT_LAYOUT 2 /* a player has more counters than in Up Your Arsenal, and ten teams */
#define SIGNATURE_BYTES 64
#define RESULT_LEAST (sizeof RESULT_DOMAIN + 1 + 16 + 32 + SIGNATURE_BYTES)
#define RESULT_MOST 2048

static struct {
    openrac_server_link link;
    char address[262]; /* The address whose offer decides between a hub and a game server. */
    int registered, ready;
    int index; /* this server keeps a ladder itself */
    struct rac4_front_listed games[MP_GAMES];
    int game_count;
    int listed; /* a list with rules came since the login */
    int campaigns; /* the list asked for is of the co-op games */
} g_link;

/* ---- The link the shared files speak over ---- */

static int send_packet(int packet, const uint8_t* body, size_t size) {
    struct mp_client* c = rac4_mp_client();

    return c != NULL && mp_client_packet(c, packet, body, size);
}

/* Keeps the link as the client has it now. */
static void follow_client(void) {
    const struct mp_client* c = rac4_mp_client();
    openrac_server_link* link = &g_link.link;

    link->send = send_packet;
    link->family = MP_FAMILY;
    link->ready = c != NULL && c->phase == MP_READY;
    link->code = "";
    link->host = 0;
    link->in_room = link->match_started = 0;

    if (c == NULL) {
        return;
    }

    link->session = c->session;
    link->secure = c->stream != NULL && openrac_transport_secure(c->stream);
    link->admin = c->admin;
    link->features = c->features;
    link->offer = c->offer;
    link->locals = c->locals;

    if (c->room.in) {
        link->in_room = 1;
        link->family = c->room.campaign ? MP_COOP_FAMILY : MP_FAMILY;
        /* Only the host's client knows by itself; the others see it in the settings. */
        link->match_started = c->room.started || rac4_mp_match_phase() == MATCH_PLAYING
                              || (c->room.campaign && rac4_coop_room()->playing);
        link->host = c->room.host;
        link->code = c->room.code;
    }
}

/* ---- The game list with rules ---- */

/* Rows are a plain list's, each with its room's rules behind it. A broken list changes nothing. */
static void read_games(openrac_net_reader r) {
    static struct rac4_front_listed rows[MP_GAMES];
    const int admin = g_link.link.admin;
    int found = 0;

    if (openrac_net_read_u8(&r) != RAC4_FRONT_POLICY) {
        return;
    }

    const int count = openrac_net_read_u8(&r);

    for (int n = 0; n < count; n++) {
        struct rac4_front_listed row;
        struct mp_game* game = &row.game;
        char about[129];

        memset(&row, 0, sizeof row);

        if (!openrac_net_read_field(&r, game->code, sizeof game->code) || game->code[0] == 0
            || !openrac_net_read_field(&r, game->host, sizeof game->host) || r.n < 2) {
            return;
        }

        game->players = openrac_net_read_u8(&r);
        game->capacity = openrac_net_read_u8(&r);

        if (!openrac_net_read_field(&r, about, sizeof about) || r.n < 2) {
            return;
        }

        const size_t size = (size_t)openrac_net_read_u16(&r);

        if (size > r.n) {
            return;
        }

        /* A room whose host has not described its game yet is not shown. */
        row.campaign = mp_coop_advert_read(&row.plays, r.p, size);

        const int whole = row.campaign || mp_advert_read(&game->advert, r.p, size);

        r.p += size;
        r.n -= size;

        if (!openrac_listing_read(&row.rules, &r, admin)) {
            return;
        }

        if (whole && found < MP_GAMES) {
            rows[found++] = row;
        }
    }

    if (r.n == 0) {
        struct mp_client* c = rac4_mp_client();

        /* A guest joining from Find Game needs the same advert as a plain list supplies. */
        if (c != NULL && !g_link.campaigns) {
            c->game_count = 0;

            for (int n = 0; n < found; n++) {
                if (!rows[n].campaign) {
                    c->games[c->game_count++] = rows[n].game;
                }
            }
        }

        memcpy(g_link.games, rows, sizeof rows);
        g_link.game_count = found;
        g_link.listed = 1;
    }
}

int rac4_front_in_coop(void) {
    const int screen = openrac_front_screen();

    return screen >= OPENRAC_FRONT_COOP && screen <= OPENRAC_FRONT_COOP_STAGING;
}

int rac4_front_ask_games(void) {
    struct mp_client* c = rac4_mp_client();
    const int campaigns = c != NULL && c->campaigns && rac4_front_in_coop();
    uint8_t rest[64];
    size_t at = 0;

    if (c == NULL || openrac_server_locked() != OPENRAC_LOCK_OPEN) {
        return 0;
    }

    if (!(c->offer & OFFER_FILTERS)) {
        return mp_client_list(c);
    }

    /* The server keeps the two kinds of game apart, and so does the list. */
    if (campaigns != g_link.campaigns) {
        g_link.campaigns = campaigns;
        g_link.listed = g_link.game_count = 0;
    }

    openrac_net_put_u8(rest, &at, RAC4_FRONT_POLICY);
    openrac_net_put_text(rest, &at, campaigns ? MP_COOP_FAMILY : MP_FAMILY);
    openrac_net_put_u8(rest, &at, campaigns ? 1 : rac4_front_seats());
    return mp_client_list2(c, rest, at);
}

const struct rac4_front_listed* rac4_front_listed(int* count) {
    const struct mp_client* c = rac4_mp_client();

    if (c != NULL && !(c->offer & OFFER_FILTERS)) {
        memset(g_link.games, 0, sizeof g_link.games);
        g_link.game_count = c->game_count;
        g_link.listed = c->listed != 0;

        for (int n = 0; n < c->game_count; n++) {
            g_link.games[n].game = c->games[n];
        }
    }

    *count = c != NULL ? g_link.game_count : 0;

    return g_link.games;
}

int rac4_front_is_listed(void) {
    return g_link.listed;
}

/* ---- Results a server signs ---- */

/* The player keeps the exact bytes and passes them to the hub, which alone judges them. */
static void read_result(openrac_net_reader r) {
    const struct mp_client* c = rac4_mp_client();
    const int operation = openrac_net_read_u8(&r);

    if (operation == RESULTS_INDEX) {
        g_link.index |= r.n == 1 && r.p[0] >= 1;
    } else if (operation == RESULTS_START) {
        rac4_mp_report_start(r);
    } else if (operation == RESULTS_SIGNED_RESULT && r.n >= RESULT_LEAST && r.n <= RESULT_MOST
               && memcmp(r.p, RESULT_DOMAIN, sizeof RESULT_DOMAIN) == 0
               && r.p[sizeof RESULT_DOMAIN] == RESULT_LAYOUT) {
        if (openrac_player_result(r.p, r.n) && c->account > 0) {
            uint8_t body[2 + SIGNATURE_BYTES];
            size_t at = 0;

            openrac_net_put_u8(body, &at, RESULTS_ACK);
            openrac_net_put_u8(body, &at, 0);
            openrac_net_put_bytes(body, &at, r.p + r.n - SIGNATURE_BYTES, SIGNATURE_BYTES);
            send_packet(PACKET_RESULTS, body, at);
        }
        if (c->account > 0 && c->account == openrac_hub_account()) {
            openrac_hub_result(r);
        }

        openrac_ladder_changed();
    }
}

/* ---- The packets ---- */

static int take_packet(void* user, int packet, openrac_net_reader body) {
    (void)user;
    follow_client();

    switch (packet) {
        case PACKET_CHAT2:
        case PACKET_WHISPER:
            /* The proof of the line, for a report; the line itself is the chat's. */
            openrac_staff_capture(packet, body);
            return 0;
        case PACKET_ROOMS:
            openrac_staff_capture(packet, body);
            return openrac_server_packet(packet, body);
        case PACKET_RESULTS:
            if (g_link.link.secure && body.n > 0) {
                read_result(body);
            }

            return 1;
        case PACKET_STATS:
            if (g_link.index) {
                openrac_ladder_packet(body);
            }

            return 1;
        case PACKET_PARTY:
            if (body.n > 0 && body.p[0] == PARTY_LIST2) {
                read_games((openrac_net_reader){body.p + 1, body.n - 1});
                return 1;
            }

            return openrac_server_packet(packet, body);
        default:
            return openrac_server_packet(packet, body);
    }
}

void rac4_front_link_opening(void) {
    if (!g_link.registered) {
        const struct rac4_mp_part part = {
            .extensions = openrac_server_extensions() | EXT_RESULTS, .packet = take_packet
        };

        g_link.registered = rac4_mp_part(&part);
    }

    g_link.ready = g_link.index = g_link.listed = g_link.game_count = 0;
    g_link.campaigns = 0;
    rac4_coop_online_open();
    memset(&g_link.link, 0, sizeof g_link.link);
    follow_client();
    openrac_server_use(&g_link.link);
    openrac_server_opened();
}

/* ---- The hub ---- */

static const char* hub_address(void) {
    const char* named = openrac_env_string("OPENRAC_SERVER");

    if (named != NULL && named[0] != 0) {
        return named;
    }

    /* A test signs in nowhere unless it names a server: nothing answers at this address. */
    return openrac_env_string("OPENRAC_HIDDEN") != NULL || openrac_env_string("OPENRAC_PRESS") != NULL
               ? "127.0.0.1:1"
               : HUB_ADDRESS;
}

int rac4_front_hub_open(const char* address, char fallback[262]) {
    static const openrac_hub_game GAME = {MP_VERSION, MP_FAMILY, RAC4_DISC, MP_ROOM_LIMIT};
    const enum openrac_hub_state state = openrac_hub_state();

    /* A return from a match keeps the same directory and its sign-in. */
    if (address == NULL) {
        /* A refusal needs a new sign-in, a lost link already retries. */
        if (state != OPENRAC_HUB_OFF && state != OPENRAC_HUB_REFUSED) {
            return 1;
        }

        address = hub_address();
    }

    /* A standalone server needs the exact port that answered the greeting. */
    if (!rac4_front_address(address, g_link.address, fallback)) {
        return 0;
    }

    /* The menu handles a local refusal like one received during sign-in. */
    return openrac_hub_open(g_link.address, rac4_front_player_name(), &GAME)
           || openrac_hub_state() == OPENRAC_HUB_REFUSED;
}

/* The address itself, once it turned out to be a game server's. */
const char* rac4_front_hub_direct(void) {
    return openrac_hub_state() == OPENRAC_HUB_DIRECT ? g_link.address : "";
}

/* ---- Each frame ---- */

void rac4_front_link_tick(void) {
    const struct mp_client* c = rac4_mp_client();

    openrac_hub_tick();
    follow_client();

    if (g_link.link.ready && !g_link.ready) {
        g_link.ready = 1;
        openrac_server_ready();
    }

    openrac_server_tick();

    /* The hub's ladder is every server's; one that stands alone may keep its own. */
    openrac_ladder_source source = openrac_hub_ladder();

    if (source.send == NULL && g_link.link.ready && g_link.index && c->account > 0) {
        source =
            (openrac_ladder_source){.send = send_packet, .account = c->account, .family = MP_FAMILY};
    }

    openrac_ladder_use(&source);
}

void rac4_front_link_close(void) {
    openrac_hub_close();
    g_link.ready = 0;
    follow_client();
}
