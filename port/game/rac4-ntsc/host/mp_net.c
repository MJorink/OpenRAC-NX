/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See mp_net.h. */
#include "mp_net.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "mp_chat.h"
#include "mp_layout.h"
#include "mp_log.h"
#include "mp_match.h"
#include "mp_probe.h"
#include "mp_wide.h"
#include "openrac/game_host.h"
#include "openrac/net_playback.h"
#include "openrac/player_login.h"
#include "openrac/social.h"
#include "rac4_game.h"

/* Updates the network and follows the room's start on both sides of the game's net_update. */
int func_0015ADA8(void);
int func_0015ADA8__game(void);
void func_L00_006EC4C8(gaddr hero);
void func_L00_006EC4C8__game(gaddr hero);
void func_L00_006ED1F8(gaddr hero);
void func_L00_006ED1F8__game(gaddr hero);
void func_L00_006E8DC8(gaddr hero);
void func_L00_006E8DC8__game(gaddr hero);
void func_L00_006ECBD0(gaddr hero);

static struct {
    struct mp_client* client; /* made by the first rac4_mp_open */
    struct mp_objects objects;
    struct mp_world world;
    struct openrac_net_wanted wanted;
    uint32_t fought; /* clients who hit, pushed or shot at somebody of this console */
    int open, ended;
    struct rac4_mp_part part[RAC4_MP_PARTS];
    int parts;
    int (*rules)(void* user, const char* key, const char* policy);
    void* rules_user;
    const struct rac4_mp_campaign* campaign;
} net;

struct mp_client* mp_net_client(void) {
    return net.open ? net.client : NULL;
}

struct mp_client* rac4_mp_client(void) {
    return mp_net_client();
}

struct mp_objects* mp_net_objects(void) {
    return &net.objects;
}

int rac4_mp_ended(void) {
    return net.ended;
}

gaddr mp_net_words(int32_t a, int32_t b, int32_t c) {
    static gaddr words;

    if (!words) {
        words = openrac_guest_static(16);
    }

    GREF(int32_t, words) = a;
    GREF(int32_t, words + 4) = b;
    GREF(int32_t, words + 8) = c;
    GREF(int32_t, words + 12) = 0;

    return words;
}

/* ---- The loaded map ---- */

#define MOBY_FIRST 0x002213F4u
#define MOBY_END 0x00221410u
#define MOBY_BYTES 0x100
#define MOBY_MOST 0x4000
/* The size of each category's pool (L00_006AA5F8), by the multiplayer menu's address for it. */
#define GUBER_COUNTS OPENRAC_LDATA(0, 0x004B4998u)
#define HERO_LINK 0x2F28u
#define EVENT_FREE 0x00220D88u
#define EVENT_NEXT 0x58u
#define KILLS_QUEUED 0x00220E4Cu
#define EVENTS_ENOUGH 2 /* mp_validate.c asks for no more */

gaddr mp_hero(int slot) {
    return slot >= 0 && slot < mp_wide_slots() ? GREF(gaddr, mp_wide_at(WIDE_HERO_LIST, slot)) : 0;
}

/* Whether the hero in slot `slot` takes messages: the game's own test in its receivers
 * (L00_00703320). */
int mp_hero_live(int slot) {
    const gaddr hero = mp_hero(slot);

    if (!hero || GREF(int32_t, hero + HERO_STATE) == 0x9B) {
        return 0;
    }

    const gaddr link = GREF(gaddr, hero + HERO_LINK);

    return link && GREF(int32_t, link + 4) != 0;
}

static int in_match(void) {
    const int level = GREF(int32_t, CURRENT_LEVEL);

    return level >= 41 && level < 75 && rac4_in_level();
}

static const struct mp_world* world_now(void* user) {
    (void)user;

    if (!in_match()) {
        return NULL;
    }

    struct mp_world* w = &net.world;
    const gaddr first = RAC4_HERE(gaddr, MOBY_FIRST), end = RAC4_HERE(gaddr, MOBY_END);

    memset(w, 0, sizeof *w);

    for (int i = 0; i < mp_wide_slots(); i++) {
        w->heroes |= (unsigned)mp_hero_live(i) << i;
    }

    if (first && end > first && (end - first) / MOBY_BYTES <= MOBY_MOST) {
        w->mobys = (int)((end - first) / MOBY_BYTES);
    }

    for (unsigned i = 0; i < MP_GUBERS; i++) {
        const int count = GREF(int32_t, GUBER_COUNTS + 4 * i);

        w->gubers[i] = count > 0 && count <= 0x1000 ? count : 0;
    }

    for (gaddr e = RAC4_HERE(gaddr, EVENT_FREE); e && w->events_free < EVENTS_ENOUGH;
         e = GREF(gaddr, e + EVENT_NEXT)) {
        w->events_free++;
    }

    w->kills_free = 2 * mp_wide_slots() - RAC4_HERE(int32_t, KILLS_QUEUED);

    return w;
}

/* ---- A map that loaded late ---- */

/* It gets all that happened at once, in its first frame. Two things undo a part of that:
 * - The map's objects set themselves up in their first frame. A node is nobody's then.
 * - The game notes a spawn and applies it in the hero's next update that has his movement, where he
 *   leaves any vehicle (seen in game code: L00_00703218, hero_net_apply_remote_state).
 * So the map's events wait for both. */
#define FRAMES OPENRAC_LDATA(0, 0x0022218Cu)
#define NOTED 0x14u
#define NOTED_SPAWN 2u
#define SETUP_FRAMES 2
#define SPAWN_MS 500     /* no longer than this: his movement can stay away */
#define CATCH_UP_MS 3000 /* from the first message in the map */

static struct {
    int64_t since;              /* the map takes messages, 0 while it doesn't */
    int64_t spawn[MP_ROOM_MAX]; /* by slot: his spawn is noted */
    uint32_t frame;             /* the map's at `since` */
} catching;

/* Whether the player in this slot still has to spawn here. */
static int spawn_waits(int slot, int64_t now) {
    if (!mp_hero_live(slot)
        || !(GREF(uint32_t, GREF(gaddr, mp_hero(slot) + HERO_LINK) + NOTED) & NOTED_SPAWN)) {
        catching.spawn[slot] = 0;
        return 0;
    }

    if (catching.spawn[slot] == 0) {
        catching.spawn[slot] = now;
    }

    return now - catching.spawn[slot] < SPAWN_MS;
}

/* Whether the map's events wait. Those of all players wait together, as one can build on another's: a
 * player gets into the vehicle that another left. */
static int events_wait(void) {
    const int64_t now = openrac_net_ms();

    if (now - catching.since >= CATCH_UP_MS) {
        return 0;
    }

    int waits = GREF(uint32_t, FRAMES) - catching.frame < SETUP_FRAMES;

    for (int i = 0; i < mp_wide_slots(); i++) {
        waits |= spawn_waits(i, now);
    }

    return waits;
}

/* A match's message is for a map that is loaded, whose sender has his hero. */
static enum mp_takes takes(void* user, int client, int channel) {
    const uint8_t* slots = net.client->slot_client;

    (void)user;

    /* The room's own messages wait for the game to be in it, as after a match. */
    if (channel >= CHANNEL_ROOM_JOIN_REQUEST) {
        return mp_dme_joined() ? MP_TAKES_NOW : MP_TAKES_LATER;
    }

    if (!mp_dme_joined()) {
        return net.client->room.started ? MP_TAKES_LATER : MP_TAKES_NEVER;
    }

    if (!in_match()) {
        memset(&catching, 0, sizeof catching);
        return MP_TAKES_LATER;
    }

    if (catching.since == 0) {
        catching.since = openrac_net_ms();
        catching.frame = GREF(uint32_t, FRAMES);
    }

    for (int i = 0; i < mp_wide_slots(); i++) {
        if (slots[i] == client && mp_hero_live(i)) {
            return channel == CHANNEL_GUBER_EVENT && events_wait() ? MP_TAKES_LATER : MP_TAKES_NOW;
        }
    }

    return MP_TAKES_LATER;
}

/* ---- Whose movement matters here ---- */

#define PLACE 0xA0
#define ANGLES 0xB0
#define VIEW 0.35f /* the cosine of 70 degrees: the sides of a wide picture, and a little more */

/* How near the hero at `other` is to the local one at `own`, and whether he is before him. */
static void look_at(gaddr own, gaddr other, struct openrac_net_interest* of) {
    const float* a = &GREF(float, own + PLACE);
    const float* b = &GREF(float, other + PLACE);
    const float x = b[0] - a[0], y = b[1] - a[1], z = b[2] - a[2];
    const float far = sqrtf(x * x + y * y + z * z), turn = GREF(float, own + ANGLES + 8);

    of->seen |= x * cosf(turn) + y * sinf(turn) > VIEW * sqrtf(x * x + y * y);

    if (!(far >= of->distance)) {
        of->distance = far;
    }
}

/* In a room of more than eight the server sends the others' movement less often. Not that of a player
 * who carries a flag, or whose view this console has. */
static void choose_wanted(void) {
    struct openrac_net_interest of[MP_ROOM_MAX] = {0};
    const int watched[2] = {rac4_watched(0), rac4_watched(1)};
    const uint8_t* clients = net.client->slot_client;
    const int me = mp_client_index(net.client);

    if (!in_match()) {
        memset(&net.wanted, 0, sizeof net.wanted);
        net.fought = 0;
        mp_client_wanted(net.client, UINT32_MAX);
        return;
    }

    for (int i = 0; i < mp_wide_slots(); i++) {
        const int client = clients[i];

        if (client >= MP_ROOM_MAX || client == me || !mp_hero_live(i)) {
            continue;
        }

        struct openrac_net_interest* o = &of[client];
        const gaddr other = mp_hero(i);

        /* A console with two players is as near as the nearer one. */
        o->distance = o->there ? o->distance : INFINITY;
        o->there = 1;
        o->urgent |= (net.fought >> client & 1) || GREF(gaddr, other + HERO_CARRIED) != 0
                     || i == watched[0] || i == watched[1];

        for (int k = 0; k < mp_wide_slots(); k++) {
            if ((clients[k] == me || k == watched[0] || k == watched[1]) && mp_hero_live(k)) {
                look_at(mp_hero(k), other, o);
            }
        }
    }

    net.fought = 0;
    mp_client_wanted(
        net.client,
        openrac_net_wanted_update(
            &net.wanted, of, MP_ROOM_MAX, mp_client_players(net.client), openrac_net_ms()
        )
    );
}

/* ---- The client's events ---- */

static void left(void* user, int kicked) {
    (void)user;
    rac4_mp_match_out(kicked);

    if (net.campaign) {
        net.campaign->left(kicked);
    }

    /* The game notices by itself in a map, and ends the match with its own message. Its room is
     * torn down when it leaves (mp_dme.c), as it still reads the settings until then. */
    if (mp_dme_joined()) {
        GREF(uint8_t, NET_LINK_LOST) = 1;
    }
}

static void closed(void* user, int reason) {
    (void)user;
    net.ended = reason ? reason : -1;
}

static void refused(void* user, int reason) {
    (void)user;
    rac4_mp_match_refused(reason);

    if (net.campaign) {
        net.campaign->refused(reason);
    }
}

static void departed(void* user, int32_t session, int client) {
    (void)user, (void)session;

    if (mp_dme_joined() && client >= 0) {
        /* The game keeps the leaver's score from the settings, so it hears of it first. */
        mp_dme_member(client, 1);
        mp_objects_departed(&net.objects, client);
    }
}

static void changed(void* user) {
    (void)user;

    for (int i = 0; mp_dme_joined() && i < net.client->room.count; i++) {
        const struct mp_member* m = &net.client->room.member[i];

        if (m->client >= 0 && m->session != net.client->session) {
            mp_dme_member(m->client, 0);
        }
    }
}

static void host(void* user, int before, int now) {
    (void)user, (void)before;

    if (mp_dme_joined() && now >= 0) {
        mp_dme_host(now);
        mp_objects_host(&net.objects, now);
    }
}

static void message(void* user, int client, int channel, const uint8_t* body, size_t size) {
    (void)user;

    if (channel == CHANNEL_DAMAGE_EVENT || channel == CHANNEL_KNOCKBACK) {
        net.fought |= 1u << client;
    }

    if (channel == CHANNEL_HIT_CLAIM) {
        openrac_net_hits_receive(body, size);
    } else if (mp_dme_joined()) {
        mp_dme_message(client, channel, body, size);
    }
}

static void coop(void* user, int client, int channel, const uint8_t* body, size_t size) {
    (void)user;

    if (net.campaign) {
        net.campaign->message(client, channel, body, size);
    }
}

static void object(void* user, int32_t session, int kind, openrac_net_reader body) {
    (void)user;

    if (kind == RELAY_WIDE_MATCH) {
        mp_dme_wide_match(session, body.p, body.n);
        return;
    }

    /* What comes before this console's game is in the room is asked for again when it is. */
    if (mp_dme_joined()) {
        mp_objects_receive(&net.objects, session, kind, body);
    }
}

/* The secure datagrams are the runtime's, which the voice shares. */
static void udp_setup(void* user, openrac_transport* link, const uint8_t* offer, size_t size) {
    (void)user;
    /* The datagrams carry the session, which the server knows this end by. */
    openrac_online.session = net.client->session;

    if (openrac_online.voice_setup) {
        openrac_online.voice_setup(link, offer, size);
    }
}

static int udp_send(void* user, const uint8_t* body, size_t size) {
    (void)user;
    return openrac_online.state_send && openrac_online.state_send(body, size);
}

static size_t udp_receive(void* user, uint8_t* body, size_t capacity) {
    unsigned dropped = 0;

    (void)user;
    return openrac_online.state_receive ? openrac_online.state_receive(body, capacity, &dropped)
                                        : 0;
}

static int input_send(void* user, const uint8_t* body, size_t size) {
    (void)user;
    return openrac_online.input_send && openrac_online.input_send(body, size);
}

static size_t input_receive(void* user, uint8_t* body, size_t capacity) {
    (void)user;
    return openrac_online.input_receive ? openrac_online.input_receive(body, capacity) : 0;
}

static int packet(void* user, int kind, openrac_net_reader body) {
    (void)user;

    if (kind == PACKET_INTEGRITY) {
        rac4_mp_integrity_receive(body);
        return 1;
    }

    for (int i = 0; i < net.parts; i++) {
        if (net.part[i].packet && net.part[i].packet(net.part[i].user, kind, body)) {
            return 1;
        }
    }

    return 0;
}

static int rules(void* user, const char* key, const char* policy) {
    (void)user;
    return net.rules && net.rules(net.rules_user, key, policy);
}

int rac4_mp_part(const struct rac4_mp_part* part) {
    if (net.parts == RAC4_MP_PARTS) {
        return 0;
    }

    net.part[net.parts++] = *part;

    return 1;
}

void rac4_mp_campaign(const struct rac4_mp_campaign* campaign) {
    net.campaign = campaign;
}

void rac4_mp_rules(int (*ask)(void* user, const char* key, const char* policy), void* user) {
    net.rules = ask;
    net.rules_user = user;
}

static const struct mp_events events = {
    .closed = closed,
    .refused = refused,
    .changed = changed,
    .left = left,
    .departed = departed,
    .host = host,
    .message = message,
    .takes = takes,
    .world = world_now,
    .coop = coop,
    .object = object,
    .rules = rules,
    .packet = packet,
    .datagrams = {udp_setup, udp_send, udp_receive, input_send, input_receive},
};

/* ---- The players' movement ---- */

static int send_part(const uint8_t* packet, size_t size, int spare) {
    return net.open && mp_client_send_part(net.client, packet, size, spare);
}

static int playing_online(void) {
    return net.open && mp_dme_joined();
}

void func_L00_006EC4C8(gaddr hero) {
    if (playing_online()) {
        openrac_net_playback_pad(hero, func_L00_006EC4C8__game);
    } else {
        func_L00_006EC4C8__game(hero);
    }
}

void func_L00_006ED1F8(gaddr hero) {
    if (playing_online()) {
        openrac_net_playback_update(hero, func_L00_006ED1F8__game, func_L00_006ECBD0);
    } else {
        func_L00_006ED1F8__game(hero);
    }
}

#define HOST_SILENT_MS 1500

void func_L00_006E8DC8(gaddr hero) {
    if (!playing_online()) {
        func_L00_006E8DC8__game(hero);
        return;
    }

    /* A host not heard for two seconds takes every player's buttons away (func_00526470), until he is
     * back or the server has chosen another. Here they play on meanwhile. */
    const int32_t heard = GREF(int32_t, NET_HOST_HEARD);
    const int32_t oldest = GREF(int32_t, NET_TIME) - HOST_SILENT_MS;

    if (heard < oldest) {
        GREF(int32_t, NET_HOST_HEARD) = oldest;
    }

    openrac_net_hits_update(hero);
    openrac_net_playback_own_begin(hero, rac4_mp_pad_lead(GREF(gaddr, hero + HERO_PAD)));
    func_L00_006E8DC8__game(hero);
    openrac_net_playback_own_end();

    if (heard < oldest && GREF(int32_t, NET_HOST_HEARD) == oldest) {
        GREF(int32_t, NET_HOST_HEARD) = heard;
    }
}

/* ---- The link's life ---- */

int rac4_mp_open(const char* address, const char* name, int locals) {
    static const struct openrac_net_layout layout =
        {RAC4_NET_LAYOUT, .player = mp_hero, .send_part = send_part};

    rac4_mp_close();

    if (!net.client) {
        net.client = calloc(1, sizeof *net.client);

        if (!net.client) {
            return 0;
        }
    }

    rac4_talk_open();
    rac4_mp_integrity_reset();
    openrac_game_presence = rac4_mp_presence;
    mp_client_init(net.client, &events);
    net.client->integrity = 1;
    net.client->extensions |= EXT_FAIRPLAY;

    for (int i = 0; i < net.parts; i++) {
        net.client->extensions |= net.part[i].extensions;
    }

    mp_objects_init(&net.objects, net.client, &mp_netobj_host);
    openrac_net_playback_layout(&layout);
    openrac_net_hits_game(&mp_hits_game);
    openrac_net_hits_reset();
    mp_dme_reset();
    net.ended = 0;
    net.open = mp_client_open(net.client, address, name, locals);

    return net.open;
}

void rac4_mp_close(void) {
    if (!net.open) {
        return;
    }

    if (mp_dme_joined()) {
        GREF(uint8_t, NET_LINK_LOST) = 1;
    }

    rac4_talk_close();
    mp_client_close(net.client);
    net.open = 0;

    if (openrac_online.voice_close) {
        openrac_online.voice_close(0);
    }
}

void rac4_mp_pump(void) {
    /* The launcher serves the server picker too, before a game link exists. */
    openrac_social_background(openrac_player_post);
    openrac_player_pump();

    if (!net.open) {
        return;
    }

    mp_client_pump(net.client);

    choose_wanted();

    /* The game takes its messages in dme_update. Before it is in the room, only the roster is due. */
    if (!mp_dme_joined()) {
        mp_client_deliver(net.client);
    }
}

int func_0015ADA8(void) {
    rac4_mp_probe();
    rac4_mp_pump();
    rac4_mp_log_changes();

    /* A match that goes on alone keeps its rows until its map is left. */
    if (in_match()) {
        mp_wide_played();
    } else if (!mp_dme_joined()) {
        mp_wide_open(0);
    }

    /* Settings are sent during the game's update, before its wait loop checks them. */
    rac4_mp_match_before_update();
    const int result = func_0015ADA8__game();

    rac4_mp_match_update();
    rac4_talk_tick();
    rac4_mp_report_tick();
    rac4_mp_integrity_tick();
    rac4_mp_fairplay_tick();

    return result;
}
