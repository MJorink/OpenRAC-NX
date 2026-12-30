/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Chat and marks for rac4_mp_live_test: common/lib's talk and pings on the test's client, as
 * rac4-ntsc/host/mp_chat.c and mp_ping.c have them on the game's. With OPENRAC_LIVE_TALK set each
 * console says a line to everybody, one to its team and a quick phrase, and marks a place. What it
 * has at the end:
 *
 *   line CHANNEL TEXT | mark SLOT KIND X | voice COUNT | map NUMBER | devices REFUSED */
#include "rac4_mp_live_talk.h"

#include <stdio.h>
#include <stdlib.h>

#include "../game/common/lib/mp_pings.h"
#include "../game/common/lib/mp_talk.h"
#include "../game/common/lib/mp_text.h"
#include "mp_client.h"
#include "openrac/game_host.h"
#include "openrac/mp_server.h"
#include "openrac/social.h"

/* A room's admission rules (game/rac4-ntsc/host/mp_client.c). */
enum {
    POLICY_VERSION = 1,
    EVERY_PLATFORM = 31,
    CONTROLLERS = 15, /* the bits of the four kinds */
    TALK_FLAG = 4     /* its players may talk */
};

struct openrac_online_session openrac_online;

static const struct mp_client* link;
static int said, playing;

static void state(mp_talk_state* at) {
    *at = (mp_talk_state){
        .ready = link->phase == MP_READY,
        .extended = (link->offer & OFFER_CHAT) != 0,
        .session = link->session,
        .in_room = link->room.in,
        .started = playing,
        .host = link->room.host,
        .map = playing,
        .placed = playing,
        .locals = 1,
        .quick = MP_QUICK_DEATHMATCH,
    };
}

static void out(int packet, const uint8_t* body, size_t size) {
    mp_client_packet((struct mp_client*)link, packet, body, size);
}

static int put(const uint8_t* body, size_t size) {
    return mp_client_packet((struct mp_client*)link, PACKET_PING, body, size);
}

static int quiet(void) {
    return 0;
}

static int member(int index, mp_talk_member* to) {
    if (index < 0 || index >= link->room.count) {
        return 0;
    }

    const struct mp_member* m = &link->room.member[index];

    *to = (mp_talk_member){.session = m->session, .client = m->client, .name = m->name};
    return 1;
}

static int shows(int map) {
    return map == 44;
}

static int program(void) {
    return 44;
}

static int ready(int32_t host) {
    return playing && host == link->room.host;
}

static int32_t session(void) {
    return link->session;
}

static int one(void) {
    return 1;
}

static const mp_talk_game TALK = {
    .teams = MP_ROOM_MAX,
    .version = MP_VERSION,
    .target = "test",
    .state = state,
    .now = openrac_net_ms,
    .send = out,
    .logging = quiet,
    .member = member,
};
static const mp_ping_game PINGS = {
    .first_map = 41,
    .last_map = 54,
    .shows = shows,
    .program = program,
    .ready = ready,
    .session = session,
    .locals = one,
    .now = openrac_net_ms,
    .send = put,
    .logging = quiet,
};

static int packet(void* user, int kind, openrac_net_reader body) {
    (void)user;

    if (kind == PACKET_PING) {
        if (body.n == 5) {
            printf("map %d\n", body.p[4]);
        }

        mp_ping_take(body);
        return 1;
    }

    if (kind == PACKET_PARTY && openrac_net_read_u8(&body) == PARTY_RULES) {
        mp_talk_rules(body);
        return 1;
    }

    if (kind == PACKET_CHAT || kind == PACKET_CHAT2 || kind == PACKET_CARD || kind == PACKET_ROSTER
        || kind == PACKET_VOICE_ROSTER) {
        mp_talk_receive(kind, body);
        return 1;
    }

    return 0;
}

void live_talk_open(struct mp_client* client) {
    link = client;
    client->extensions |= EXT_PING | EXT_VOICE | EXT_VOICE_MUTE | EXT_ROOM_RULES;
    client->events.packet = packet;
    mp_talk_use(&TALK);
    mp_ping_use(&PINGS);
}

int live_talk_create(struct mp_client* client, const struct mp_advert* advert) {
    uint8_t rest[64];
    size_t size = 0;

    /* As mp_client_create, but for the devices. */
    openrac_net_put_u8(rest, &size, POLICY_VERSION);
    openrac_net_put_text(rest, &size, MP_FAMILY);
    openrac_net_put_u8(rest, &size, client->locals);
    openrac_net_put_u8(rest, &size, advert->capacity);
    openrac_net_put_text(rest, &size, advert->name);
    openrac_net_put_u8(rest, &size, client->admin ? TALK_FLAG : 0);
    openrac_net_put_u8(rest, &size, EVERY_PLATFORM);
    openrac_net_put_u8(rest, &size, CONTROLLERS);
    openrac_net_put_u8(rest, &size, 0);
    openrac_net_put_u8(rest, &size, 0);

    /* No ping limit, and voice. */
    if (client->admin) {
        openrac_net_put_i32(rest, &size, 1 << 8);
    }

    openrac_net_put_text(rest, &size, "");

    return mp_client_create2(client, advert, rest, size);
}

/* Before anybody leaves: the server then takes all marks away. */
static void tell_marks(void) {
    int slot;
    const PingMarker* marks = mp_ping_marks(0, &slot);

    for (int i = 0; marks != NULL && i < PING_SLOTS * PING_LIMIT; i++) {
        if (marks[i].id) {
            printf("mark %d %d %d\n", i / PING_LIMIT, marks[i].kind, marks[i].point.xyz[0]);
        }
    }
}

void live_talk_turn(int64_t since) {
    static int up;

    /* As the game knows it: the client's room.started is the host's alone. */
    playing = since >= 0;

    if (link->phase != MP_READY) {
        return;
    }

    if (!up) {
        up = 1;
        mp_talk_open();
    }

    openrac_online.hud.visible = 1;
    mp_talk_tick();
    mp_ping_tick();

    if (since > 1500 + 700 * said) {
        const int me = mp_client_index(link);
        char text[32];

        switch (said++) {
            case 0:
                snprintf(text, sizeof text, "hello from %d", me);
                printf("said %d\n", mp_talk_send(0, -1, text));
                break;
            case 1:
                snprintf(text, sizeof text, "team of %d", me);
                printf("said %d\n", mp_talk_send(1, -1, text));
                break;
            case 2:
                printf("said %d\n", mp_talk_send(0, 1, ""));
                break;
            case 3: {
                const PingPoint point = {
                    {(uint16_t)((100 + me) * PING_SCALE), 200 * PING_SCALE, 50 * PING_SCALE}
                };

                mp_ping_put(0, me, 1, point);
                break;
            }
            case 4:
                tell_marks();
                printf(
                    "devices %d%d%d\n",
                    !openrac_game_takes(0),
                    !openrac_game_takes(OPENRAC_INPUT_KEYS),
                    !openrac_game_takes(OPENRAC_INPUT_TOUCH)
                );
                break;
            default:
                break;
        }
    }
}

void live_talk_report(void) {
    int voices = 0;

    for (int i = 0; i < openrac_online.lines && i < 64; i++) {
        const struct openrac_chat_line* line = &openrac_online.history[i];

        printf("line %d %s\n", line->channel, line->text);
    }

    for (int i = 0; i < openrac_online.count; i++) {
        voices += openrac_online.members[i].voice != 0;
    }

    printf("voice %d of %d\n", voices, openrac_online.count);
}

/* What the window and the menus give the talk. */
const char* openrac_game_quick_phrase(int id, const char* text) {
    (void)id, (void)text;
    return "";
}

int openrac_game_option(const char* key, int fallback) {
    (void)key;
    return fallback;
}

void openrac_game_set_option(const char* key, int value) {
    (void)key, (void)value;
}

int openrac_social_refresh(void) {
    return 0;
}

const openrac_social_profile* openrac_social_read(void) {
    return NULL;
}

int openrac_social_blocked(const char* key) {
    (void)key;
    return 0;
}

const char* openrac_social_key(int32_t who) {
    (void)who;
    return "";
}

const openrac_social_voice* openrac_social_settings(const char* key) {
    (void)key;
    return NULL;
}
