/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's online screens against a real OpenRAC server, without the game and without drawing:
 * rac4_mp_front_live_test NAME. The files behind the screens, the client and the chat are the port's
 * own; the game's room object is made here from the server's seats. tests/rac4_mp_front_live.py runs
 * a server and several of these, and speaks to each in lines:
 *
 *   online                         the title menu's Multiplayer
 *   do KIND ID VALUE KEY NAME TEXT a command of the front end, "-" for no name
 *   say TEXT                       a line of chat
 *   raw PACKET HEX                 a packet as the game would send it
 *   show                           prints what the screens are given, as one line of JSON */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#endif

#include "../game/common/lib/mp_talk.h"
#include "../game/rac4-ntsc/host/coop_online.h"
#include "../game/rac4-ntsc/host/mp_front_live.h"
#include "../game/rac4-ntsc/host/mp_match.h"
#include "../game/rac4-ntsc/host/mp_net.h"
#include "../game/rac4-ntsc/host/mp_results.h"
#include "../game/rac4-ntsc/host/mp_wide.h"
#include "../game/rac4-ntsc/host/rac4_game.h"
#include "openrac/game_host.h"
#include "openrac/host_env.h"
#include "openrac/mp_front_people.h"
#include "openrac/mp_hub.h"
#include "openrac/mp_server.h"
#include "openrac/mp_tab.h"
#include "openrac/mp_ui.h"
#include "openrac/player_login.h"
#include "openrac/social.h"

#define FRAME_MS 16
#define SETTINGS_AT 0x00100000u

/* rac4_mp_live_udp.cpp */
void live_udp_open(openrac_transport* link, int32_t session, const uint8_t* offer, size_t size);
void live_udp_close(void);
int live_udp_send(void* user, const uint8_t* body, size_t size);
size_t live_udp_receive(void* user, uint8_t* body, size_t capacity);
int live_input_send(void* user, const uint8_t* body, size_t size);
size_t live_input_receive(void* user, uint8_t* body, size_t capacity);

gaddr openrac_relocate_low, openrac_relocate_high;
struct openrac_online_session openrac_online;
int openrac_game_language = 1;
const char* openrac_game_card_dir; /* no card */

gaddr openrac_relocate_data(gaddr address) {
    return address;
}

gaddr openrac_relocate_level_data(int from, gaddr address) {
    (void)from;
    return address;
}

uint32_t openrac_guest_ram_size = GUEST_RAM_SIZE;
gaddr openrac_guest_static(uint32_t size) {
    static gaddr next = 0x01000000u;
    const gaddr at = next;

    next += (size + 15) & ~15u;
    return at;
}

uint32_t rac4_program_loads(void) {
    return 1;
}

/* The player whose menu is open: the first one here. */
int func_00505B20(void);
int func_00505B20(void) {
    return 0;
}

/* ---- The client and the room, as mp_net.c and mp_match.c keep them ---- */

static struct {
    struct mp_client client;
    int open, ended, trouble, reason, asking, talks;
    int started; /* a guest's: the host's settings say so */
    struct mp_match_player me[2];
    int ready[2];
    struct rac4_mp_part part[RAC4_MP_PARTS];
    int parts;
    int (*rules)(void* user, const char* key, const char* policy);
    void* rules_user;
    const struct rac4_mp_campaign* campaign;
} net;

struct mp_client* rac4_mp_client(void) {
    return net.open ? &net.client : NULL;
}

int rac4_mp_ended(void) {
    return net.ended;
}

int rac4_mp_part(const struct rac4_mp_part* part) {
    net.part[net.parts++] = *part;
    return 1;
}

void rac4_mp_rules(int (*rules)(void* user, const char* key, const char* policy), void* user) {
    net.rules = rules;
    net.rules_user = user;
}

void rac4_mp_campaign(const struct rac4_mp_campaign* campaign) {
    net.campaign = campaign;
}

static void on_coop(void* u, int client, int channel, const uint8_t* body, size_t size) {
    (void)u;
    net.campaign->message(client, channel, body, size);
}

static void on_closed(void* u, int reason) {
    (void)u;
    net.ended = reason ? reason : -1;
}

static void on_refused(void* u, int reason) {
    (void)u;
    net.campaign->refused(reason);

    /* What asked for a campaign's room is no match's trouble (mp_match.c). */
    if (!net.asking) {
        return;
    }

    net.trouble = TROUBLE_REQUEST;
    net.reason = reason;
    net.asking = 0;
}

static void on_left(void* u, int kicked) {
    (void)u;
    net.campaign->left(kicked);
    net.trouble = kicked ? TROUBLE_KICKED : net.trouble;
}

static int on_packet(void* u, int packet, openrac_net_reader body) {
    (void)u;

    for (int n = 0; n < net.parts; n++) {
        if (net.part[n].packet(net.part[n].user, packet, body)) {
            return 1;
        }
    }

    return 0;
}

static void on_object(void* u, int32_t session, int kind, openrac_net_reader body) {
    (void)u;

    /* The settings, behind their id, type, owner and creator. */
    if (kind == RELAY_OBJECT && session == net.client.room.host
        && body.n == 16 + GAME_SETTINGS_BYTES) {
        net.started = body.p[16 + SETTINGS_STATES] == SLOT_STARTED;
    }
}

static int has_started(void) {
    return net.open && net.client.room.in && !net.client.room.campaign
           && (net.client.room.started || net.started);
}

static int on_rules(void* u, const char* key, const char* policy) {
    (void)u;
    return net.rules != NULL && net.rules(net.rules_user, key, policy);
}

static void on_datagrams(void* u, openrac_transport* link, const uint8_t* offer, size_t size) {
    (void)u;
    live_udp_open(link, net.client.session, offer, size);
}

static const struct mp_events EVENTS =
    {.closed = on_closed,
     .refused = on_refused,
     .left = on_left,
     .object = on_object,
     .coop = on_coop,
     .packet = on_packet,
     .rules = on_rules,
     .datagrams =
         {on_datagrams, live_udp_send, live_udp_receive, live_input_send, live_input_receive}};

void rac4_mp_close(void) {
    if (net.open) {
        mp_client_close(&net.client);
        live_udp_close();
        net.open = 0;
    }
}

int rac4_mp_open(const char* address, const char* name, int locals) {
    rac4_mp_close();
    mp_client_init(&net.client, &EVENTS);

    for (int n = 0; n < net.parts; n++) {
        net.client.extensions |= net.part[n].extensions;
    }

    net.ended = net.trouble = net.asking = 0;
    net.open = mp_client_open(&net.client, address, name, locals);

    return net.open;
}

/* The room object: a slot for each player, in the order of the server's seats. */
static void fill_settings(void) {
    static uint8_t sent[GAME_SETTINGS_BYTES];
    static int32_t sent_to;
    uint8_t* s = G(SETTINGS_AT);
    const struct mp_client* c = &net.client;
    uint8_t slots[MP_ROOM_MAX];
    int count = 0;

    GREF(gaddr, NET_SETTINGS) = SETTINGS_AT;
    mp_wide_open(c->room.capacity);
    memset(slots, 0xFF, sizeof slots);

    for (int slot = 0; slot < mp_wide_slots(); slot++) {
        GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, slot)) = 0xFF;
    }

    for (int client = 0; client < MP_ROOM_MAX; client++) {
        const struct mp_member* member = mp_client_member_at(c, client);
        const int own = member != NULL && member->session == c->session;

        for (int seat = 0; member != NULL && seat < (own ? c->locals : 1); seat++) {
            const int slot = count++;

            slots[slot] = (uint8_t)client;

            if (slot < mp_wide_slots()) {
                const struct mp_match_player* me = own ? &net.me[seat] : NULL;

                GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, slot)) = (uint8_t)client;
                GREF(uint8_t, mp_wide_at(WIDE_GS_TEAMS, slot)) =
                    (uint8_t)(me && me->team >= 0 ? me->team : slot & 1);
                GREF(uint8_t, mp_wide_at(WIDE_GS_SKINS, slot)) =
                    (uint8_t)(me && me->skin >= 0 ? me->skin : 0);
                GREF(uint8_t, mp_wide_at(WIDE_GS_STATES, slot)) =
                    c->room.started                ? SLOT_STARTED
                    : own && net.ready[seat] ? SLOT_READY
                                             : SLOT_JOINED;
            }
        }
    }

    s[SETTINGS_PLAYERS] = (uint8_t)count;
    s[SETTINGS_LEVEL] = (uint8_t)c->advert.level;
    s[SETTINGS_MODE] = (uint8_t)c->advert.mode;
    mp_client_slots(&net.client, slots, MP_ROOM_MAX);

    /* The host's word on the room, which the server reads too. */
    if (c->room.host == c->session
        && (memcmp(sent, s, sizeof sent) != 0 || sent_to != c->room.epoch * 1000 + c->room.count)) {
        const int me = mp_client_index(c);
        const int32_t head[4] = {(me + 1) << 16 | 1, 1, me, me};

        memcpy(sent, s, sizeof sent);
        sent_to = c->room.epoch * 1000 + c->room.count;

        if (mp_wide_slots() > MP_DISC_SLOTS) {
            mp_client_relay(
                &net.client, 0, RELAY_WIDE_SETTINGS, head, 1, mp_wide_settings(), MP_SETTINGS_WIDE
            );
        }

        mp_client_relay(&net.client, 0, RELAY_OBJECT, head, 4, s, GAME_SETTINGS_BYTES);
    }
}

/* The match's end, as the game tells everybody: kills by slot, and the team or slot that won. */
static void end_match(int team, int slot, const char* kills) {
    static uint8_t end[MATCH_STATE_BYTES];

    memset(end, 0, sizeof end);
    end[0] = 1; /* the time is up */
    end[0x0C] = 0x82;
    end[0x0E + 2 * (team == 0)] = 10;
    end[0x0E + 2 * (team != 0)] = 30; /* Conquest's points of the first two teams */
    end[0x0D] = 2;
    memcpy(end + 0x2C, &team, 4);
    memcpy(end + 0x30, &slot, 4);

    for (int n = 0; n < mp_wide_slots(); n++) {
        const int now = (int)strtol(kills, (char**)&kills, 10);

        if (n < MP_DISC_SLOTS) {
            end[0x3A8 + 2 * n] = (uint8_t)now;
        }

        GREF(int16_t, mp_wide_at(WIDE_SCORE_KILLS, n)) = (int16_t)now;
    }

    if (mp_wide_slots() > MP_DISC_SLOTS) {
        uint8_t rows[1 + MP_MATCH_WIDE_ROW * MP_WIDE_ROWS];

        rows[0] = (uint8_t)mp_wide_slots();
        mp_client_relay(
            &net.client,
            0,
            RELAY_WIDE_MATCH,
            NULL,
            0,
            rows,
            1 + mp_wide_match_write(rows + 1, sizeof rows - 1, mp_wide_slots())
        );
    }

    if (mp_client_send(&net.client, MP_RELIABLE, -1, CHANNEL_MATCH_STATE, end, sizeof end)) {
        rac4_mp_report_sent(MP_RELIABLE, -1, CHANNEL_MATCH_STATE, end, sizeof end);
    }
}

/* A started match's map is up a moment later, on every console. */
static void follow_match(void) {
    static int64_t up;
    static int was;
    const int started = has_started();

    if (started && !was) {
        mp_client_loading(&net.client, 60);
        memcpy(G(0x001737E8u), net.client.advert.rules, 0x58);
        up = openrac_net_ms() + 1000;
    } else if (started && up != 0 && openrac_net_ms() >= up) {
        mp_client_loading(&net.client, 0);
        up = 0;
    }

    was = started;
}

/* mp_report.c asks for this. */
int rac4_in_level(void) {
    return net.client.room.started;
}

void rac4_mp_pump(void) {
    if (net.open) {
        mp_client_pump(&net.client);
        mp_client_deliver(&net.client);

        if (net.client.room.in && net.client.room.campaign) {
            net.asking = 0;
        } else if (net.client.room.in) {
            net.asking = 0;
            fill_settings();
        }
    }
}

enum mp_match_phase rac4_mp_match_phase(void) {
    return !net.open || net.client.room.campaign ? MATCH_NONE
           : has_started()                       ? MATCH_PLAYING
           : net.client.room.in                  ? MATCH_STAGING
           : net.asking                          ? MATCH_ENTERING
                                                 : MATCH_NONE;
}

int rac4_mp_match_trouble(void) {
    const int trouble = net.trouble;

    net.trouble = 0;
    return trouble;
}

int rac4_mp_match_reason(void) {
    return net.reason;
}

int rac4_mp_match_countdown(void) {
    return -1;
}

int rac4_mp_match_played(int seen) {
    (void)seen;
    return 0;
}

int rac4_mp_match_can_start(void) {
    return net.client.room.in && net.client.room.host == net.client.session;
}

int rac4_mp_match_start(void) {
    return mp_client_started(&net.client, 1);
}

void rac4_mp_match_leave(void) {
    if (net.open && net.client.room.in) {
        mp_client_leave(&net.client);
    }
}

void rac4_mp_match_rules(int mode, uint8_t rules[0x58]) {
    memset(rules, 0, 0x58);
    rules[0] = (uint8_t)mode;
    rules[RULE_MINUTES] = 10;
}

int rac4_mp_match_change(int slot, int team, int skin, int ready) {
    const int seat = slot > 0 && GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, slot - 1))
                                     == GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, slot));

    net.me[seat] = (struct mp_match_player){.team = team, .skin = skin};
    net.ready[seat] = ready;

    return 1;
}

static int asked(int done, const struct mp_match_player* player) {
    if (done) {
        net.me[0] = net.me[1] = *player;
        net.ready[0] = net.ready[1] = 0;
        net.asking = 1;
    }

    return done;
}

int rac4_mp_match_create(const struct mp_advert* game, const struct mp_match_player* player) {
    return asked(mp_client_create(&net.client, game), player);
}

int rac4_mp_match_create2(
    const struct mp_advert* game, const struct mp_match_player* player, const uint8_t* rest, size_t size
) {
    return asked(mp_client_create2(&net.client, game, rest, size), player);
}

int rac4_mp_match_join(const char* code, const struct mp_match_player* player) {
    return asked(mp_client_join(&net.client, code), player);
}

int rac4_mp_match_join2(const struct mp_match_player* player, const uint8_t* rest, size_t size) {
    return asked(mp_client_join2(&net.client, rest, size), player);
}

int rac4_mp_match_invited(const struct mp_match_player* player) {
    return asked(mp_client_invited(&net.client), player);
}

int rac4_mp_results(struct mp_results* out) {
    memset(out, 0, sizeof *out);
    return 0;
}

/* ---- A campaign, in the place of coop.c ---- */

/* Each frame of the game says how many there were, and hears the others over the same link. */
static struct {
    int playing, end, begins;
    struct rac4_coop_plan plan;
    uint32_t tick, heard[COOP_ROOM_SEATS];
    unsigned states; /* a bit for each seat whose piece of 4,096 bytes came whole */
} play;

int rac4_coop_start(const struct rac4_coop_plan* plan) {
    const struct coop_link* link = coop_link_room();

    if (link == NULL) {
        return 0;
    }

    play.plan = *plan;
    play.playing = 1;
    play.begins++;
    play.tick = play.states = 0;
    memset(play.heard, 0, sizeof play.heard);
    link->loads(1);
    link->loads(0);

    return 1;
}

int rac4_coop_take_end(void) {
    const int end = play.end;

    play.end = 0;
    return end;
}

void rac4_front_want_coop(void) {}

void rac4_skin_close(void) {}

static void play_frame(void) {
    const struct coop_link* link = coop_link_room();
    static uint8_t bytes[COOP_STATE_MOST], piece[COOP_STATE_MOST];
    int from, channel;
    size_t size;

    if (!play.playing) {
        return;
    }
    if (link == NULL) {
        play.playing = 0;
        play.end = RAC4_COOP_LINK_LOST;
        return;
    }

    memset(bytes, 7, 32);
    play.tick++;
    memcpy(bytes, &play.tick, 4);
    link->send(COOP_ALL, COOP_INPUT, bytes, 32);

    for (int n = 0; play.tick == 30 && n < COOP_ROOM_SEATS; n++) {
        if (n != play.plan.own && (link->here() >> n & 1u) != 0) {
            memset(piece, 0x50 + play.plan.own, sizeof piece);
            link->send(n, COOP_STATE, piece, sizeof piece);
        }
    }

    while ((size = link->receive(&from, &channel, bytes)) != 0) {
        if (channel == COOP_INPUT && size == 32) {
            memcpy(&play.heard[from], bytes, 4);
        } else if (
            channel == COOP_STATE && size == sizeof bytes && bytes[size - 1] == 0x50 + from
        ) {
            play.states |= 1u << from;
        }
    }
}

/* ---- The chat, as mp_chat.c binds it ---- */

static void talk_state(mp_talk_state* at) {
    const struct mp_client* c = rac4_mp_client();

    *at = (mp_talk_state){.locals = 1};

    if (c != NULL) {
        *at = (mp_talk_state){.ready = c->phase == MP_READY && c->resume.until == 0,
                              .extended = (c->offer & OFFER_CHAT) != 0,
                              .rooms = (c->offer & OFFER_CHAT) != 0 && (c->offer & OFFER_ROOMS) != 0,
                              .session = c->session,
                              .in_room = c->room.in,
                              .started = c->room.started,
                              .host = c->room.host,
                              .menu = 1,
                              .locals = c->locals};
    }
}

static void talk_out(int packet, const uint8_t* body, size_t size) {
    mp_client_packet(&net.client, packet, body, size);
}

/* OPENRAC_LIVE_LOG=1 writes what the chat does to the program's error log. */
static int logs(void) {
    return openrac_env_string("OPENRAC_LIVE_LOG") != NULL;
}

static void write_log(const char* event, int32_t session, int value) {
    fprintf(stderr, "chat %s session=%d value=%d\n", event, (int)session, value);
}

static const mp_talk_game TALK =
    {.teams = 10,
     .version = MP_VERSION,
     .state = talk_state,
     .now = openrac_net_ms,
     .send = talk_out,
     .logging = logs,
     .log = write_log,
     .silenced = openrac_staff_blocked,
     .delivered = openrac_staff_delivered,
     .replayed = openrac_staff_replayed};

static void talk_begin(void) {
    if (!net.talks) {
        net.talks = 1;
        mp_talk_open();
    }
}

static int talk_packet(void* user, int packet, openrac_net_reader body) {
    (void)user;

    if (net.client.phase == MP_READY) {
        talk_begin();
    }

    switch (packet) {
        case PACKET_CHAT:
        case PACKET_CHAT2:
        case PACKET_CARD:
        case PACKET_ROSTER:
        case PACKET_VOICE_ROSTER:
        case PACKET_WHISPER:
        case PACKET_ROOMS:
            mp_talk_receive(packet, body);
            return 1;
        default:
            return 0;
    }
}

/* ---- The runtime, the launcher and the drawing ---- */

static int options[128];
static char option_keys[128][48];

static int* option(const char* key) {
    int n = 0;

    while (n < 127 && option_keys[n][0] != 0 && strcmp(option_keys[n], key) != 0) {
        n++;
    }

    snprintf(option_keys[n], sizeof option_keys[n], "%s", key);
    return &options[n];
}

int openrac_game_option(const char* key, int fallback) {
    return *option(key) != 0 ? *option(key) - 1 : fallback;
}

void openrac_game_set_option(const char* key, int value) {
    *option(key) = value + 1;
}

static const char* data_path(const char* name, char out[512]) {
    snprintf(out, 512, "%s/%s", openrac_env_string("OPENRAC_LIVE_HOME"), name);
    return out;
}

int openrac_data_file_read(const char* name, char* out, size_t size) {
    char path[512];
    FILE* f = fopen(data_path(name, path), "rb");

    out[0] = 0;

    if (f == NULL) {
        return 0;
    }

    out[fread(out, 1, size - 1, f)] = 0;
    fclose(f);
    return 1;
}

int openrac_data_file_write(const char* name, const char* text) {
    char path[512];
    FILE* f = fopen(data_path(name, path), "wb");

    if (f == NULL) {
        return 0;
    }

    fputs(text, f);
    fclose(f);
    return 1;
}

static int screen = OPENRAC_FRONT_ONLINE;
static size_t described;

void openrac_front_open(int to) {
    screen = to;
}

int openrac_front_screen(void) {
    return screen;
}

int openrac_front_describe(const char* json, size_t size) {
    described = json != NULL ? size : 0;
    return 1;
}

int openrac_game_player_input(int port, char* name, int size) {
    (void)port, (void)name, (void)size;
    return 1;
}

const char* openrac_game_quick_phrase(int id, const char* text) {
    (void)id;
    return text != NULL ? text : "";
}

void openrac_game_note(const char* message) {
    fprintf(stderr, "note: %s\n", message);
}

void openrac_game_warn(const char* message) {
    fprintf(stderr, "warn: %s\n", message);
}

void rac4_front_close(void) {}

void rac4_front_text(char* out, size_t size, int id) {
    snprintf(out, size, "T%04X", id);
}

/* The launcher's data as the port reads it, with a profile of this test's. */
#define openrac_social_read social_read
#include "../game/common/lib/social.c"
#undef openrac_social_read

/* What the launcher keeps: the signed results, and a profile with a name alone. */
static openrac_social_profile profile;
static int receipts;

int openrac_player_result(const uint8_t* data, size_t size) {
    (void)data, (void)size;
    receipts++;
    return 1;
}

/* Nothing asks the launcher here. */
void openrac_player_guest(void) {}

/* This test has a fixed local profile and no launcher pipe. */
int openrac_player_post(
    void (*work)(void*), void (*finish)(void*), const void* record, size_t size
) {
    (void)work, (void)finish, (void)record, (void)size;
    return 0;
}

int openrac_player_social(const char* command, char* answer, size_t capacity) {
    (void)command, (void)answer, (void)capacity;
    return 0;
}

const openrac_social_profile* openrac_social_read(void) {
    return &profile;
}

/* ---- The lines ---- */

static void print_text(const char* name, const char* text) {
    printf("\"%s\":\"", name);

    for (; *text != 0; text++) {
        if (*text == '"' || *text == '\\') {
            printf("\\%c", *text);
        } else if ((unsigned char)*text < 32) {
            printf("\\u%04x", *text);
        } else {
            putchar(*text);
        }
    }

    printf("\",");
}

static void print_person(const openrac_front_person* p) {
    printf(
        "{\"key\":\"%llu\",\"session\":%d,\"flags\":%u,\"powers\":%u,\"ping\":%d,\"team\":%d,"
        "\"skin\":%d,",
        (unsigned long long)p->key,
        (int)p->session,
        p->flags,
        p->powers,
        p->ping,
        p->team,
        p->skin
    );
    print_text("tag", p->tag);
    print_text("name", p->name);
    printf("\"slot\":%d}", (int)p->slot);
}

#define EACH(name, count, body)                                                                    \
    do {                                                                                           \
        printf("\"%s\":[", name);                                                                  \
        for (int n = 0; n < (count); n++) {                                                        \
            printf("%s", n ? "," : "");                                                            \
            body;                                                                                  \
        }                                                                                          \
        printf("],");                                                                              \
    } while (0)

static void show_coop(const openrac_front_coop* coop, const openrac_front_match* match) {
    const struct coop_link* link = coop_link_room();

    printf(
        "\"coop\":{\"offered\":%d,\"room\":%d,\"difficulty\":%d,\"options\":%d,\"mission\":%d,"
        "\"planet\":%d,\"host\":%d,\"can_start\":%d,\"ready\":%d,\"most\":%d,\"countdown\":%d,"
        "\"playing\":%d,\"begins\":%d,\"seats\":%u,\"own\":%d,\"hosts\":%d,\"here\":%u,\"seated\":%"
        "u,"
        "\"states\":%u,\"heard\":[%u,%u,%u,%u],",
        coop->offered,
        coop->room,
        coop->difficulty,
        coop->option_count,
        coop->mission,
        coop->planet.level,
        match->host,
        match->can_start,
        match->ready,
        match->most,
        match->countdown,
        play.playing,
        play.begins,
        play.plan.seats,
        play.plan.own,
        play.plan.host,
        link != NULL ? link->here() : 0,
        link != NULL ? link->seated() : 0,
        play.states,
        play.heard[0],
        play.heard[1],
        play.heard[2],
        play.heard[3]
    );
    print_text("access", coop->access);
    printf("\"games\":[");

    for (int n = 0; n < coop->game_count; n++) {
        const openrac_front_coop_game* g = &coop->games[n];

        printf(
            "%s{\"key\":\"%llu\",\"flags\":%u,\"players\":%d,\"most\":%d,\"difficulty\":%d,",
            n != 0 ? "," : "",
            (unsigned long long)g->key,
            g->flags,
            g->players,
            g->most,
            g->difficulty
        );
        print_text("host", g->host);
        print_text("reason", g->reason);
        printf("\"planet\":%d}", g->planet.level);
    }

    printf("]},");
}

static void show(void) {
    static openrac_front_state s;
    const char* words = "";
    int count;

    memset(&s, 0, sizeof s);
    rac4_front_live(&s);
    printf("{");
    print_text("notice_title", s.notice.id ? s.notice.title : "");
    print_text("notice", s.notice.id ? s.notice.text : "");
    print_text("motd", s.motd);
    print_text("server", s.link.server);
    printf("\"online\":%d,\"open\":%d,", s.link.players, s.link.games);
    print_text("room", net.client.room.in ? net.client.room.code : "");
    print_text("rules", s.rules.id ? s.rules.rules != NULL ? s.rules.rules : "" : "");
    print_text("invitation", s.invitation.id ? s.invitation.text : "");
    print_text("invited_by", s.invitation.id ? s.invitation.from : "");
    print_text("issuer", s.report_issuer);
    openrac_hub_reason(&words);
    print_text("hub_words", words != NULL ? words : "");
    printf(
        "\"notice_id\":%u,\"notice_kind\":%d,\"rules_id\":%u,\"rules_state\":%d,\"invitation_id\":%u,"
        "\"stage\":%d,\"phase\":%d,\"screen\":%d,\"hub\":%d,\"account\":%d,\"hub_account\":%d,"
        "\"locked\":%d,\"ping\":%d,\"described\":%zu,\"receipts\":%d,\"board\":%d,\"limit\":%d,"
        "\"epoch\":%d,\"session\":%d,\"host\":%d,\"played\":%d,\"loss\":%d,\"udp\":%d,",
        s.notice.id,
        s.notice.kind,
        s.rules.id,
        s.rules.state,
        s.invitation.id,
        s.stage,
        net.open ? (int)net.client.phase : 0,
        screen,
        (int)openrac_hub_state(),
        (int)net.client.account,
        (int)openrac_hub_account(),
        (int)openrac_server_locked(),
        s.link.ping,
        described,
        receipts,
        s.board,
        s.penalty_limit,
        (int)net.client.room.epoch,
        (int)net.client.session,
        (int)net.client.room.host,
        s.me.games,
        s.link.loss,
        s.link.udp
    );
    printf("\"me\":");
    print_person(&s.me);
    printf(",");
    show_coop(&s.coop, &s.match);
    EACH("servers", s.server_count, {
        const openrac_front_server* v = &s.servers[n];
        printf(
            "{\"key\":\"%llu\",\"flags\":%u,\"ping\":%d,\"players\":%d,\"capacity\":%d,\"games\":%d,",
            (unsigned long long)v->key,
            v->flags,
            v->ping,
            v->players,
            v->capacity,
            v->games
        );
        print_text("name", v->name);
        print_text("about", v->about);
        printf("\"admins\":%d}", v->admins);
    });
    EACH("games", s.game_count, {
        const openrac_front_game* g = &s.games[n];
        printf(
            "{\"key\":\"%llu\",\"flags\":%u,\"players\":%d,\"most\":%d,\"ping\":%d,",
            (unsigned long long)g->key,
            g->flags,
            g->players,
            g->most,
            g->ping
        );
        print_text("name", g->name);
        print_text("reason", g->reason);
        printf("\"mode\":%d}", g->mode);
    });
    EACH("people", s.people_count, print_person(&s.people[n]));
    EACH("rooms", s.room_count, {
        printf("{\"id\":%d,\"players\":%d,", (int)s.rooms[n].id, s.rooms[n].players);
        print_text("name", s.rooms[n].name);
        printf("\"here\":%d}", s.rooms[n].here);
    });
    EACH("lines", s.line_count, {
        printf("{\"kind\":%d,", s.lines[n].kind);
        print_text("name", s.lines[n].name);
        print_text("text", s.lines[n].text);
        printf("\"session\":%d}", (int)s.lines[n].session);
    });
    EACH("reasons", s.reason_count, {
        printf("{");
        print_text("text", s.reasons[n]);
        printf("\"n\":%d}", n);
    });
    EACH("facts", s.fact_count, {
        printf("{");
        print_text("label", s.facts[n].label);
        print_text("value", s.facts[n].value);
        printf("\"page\":%d}", s.facts[n].page);
    });
    EACH("boards", s.board_count, {
        printf("{");
        print_text("name", s.boards[n].name);
        printf("\"id\":%d}", (int)s.boards[n].id);
    });
    EACH("ranks", s.rank_count, {
        printf("{\"place\":%d,", s.ranks[n].place);
        print_text("name", s.ranks[n].name);
        print_text("score", s.ranks[n].score);
        print_text("record", s.ranks[n].record);
        printf("\"flags\":%u}", s.ranks[n].flags);
    });
    EACH("reports", openrac_staff_count(OPENRAC_STAFF_REPORTS, &count, &count), {
        const openrac_staff_row* r = openrac_staff_item(OPENRAC_STAFF_REPORTS, n);
        printf("{\"id\":%d,\"lines\":%d,", r->id, r->lines);
        print_text("player", r->player);
        print_text("text", r->text);
        printf("\"reason\":%d}", r->reason);
    });
    EACH("bans", openrac_staff_count(OPENRAC_STAFF_BANS, &count, &count), {
        const openrac_staff_row* r = openrac_staff_item(OPENRAC_STAFF_BANS, n);
        printf("{\"id\":%d,\"kind\":%d,\"seconds\":%d,", r->id, r->kind, r->seconds);
        print_text("player", r->player);
        print_text("text", r->text);
        printf("\"n\":%d}", n);
    });
    EACH("sanctions", openrac_staff_sanction_at(n) != NULL ? n + 1 : 0, {
        const openrac_staff_sanction* a = openrac_staff_sanction_at(n);
        printf("{\"kind\":%d,\"seconds\":%d,", a->kind, a->seconds);
        print_text("reason", a->reason);
        printf("\"closing\":%d}", a->closing);
    });
    printf("\"end\":0}\n");
}

static void send_raw(const char* line) {
    static uint8_t body[2048];
    char* end;
    const int packet = (int)strtol(line, &end, 10);
    size_t size = 0;

    for (end += *end == ' '; isxdigit((unsigned char)end[0]) && isxdigit((unsigned char)end[1])
                             && size < sizeof body;
         end += 2) {
        const char pair[3] = {end[0], end[1], 0};

        body[size++] = (uint8_t)strtol(pair, NULL, 16);
    }

    printf("{\"sent\":%d}\n", mp_client_packet(&net.client, packet, body, size));
}

static void carry_out(char* line) {
    openrac_front_command command = {0};
    unsigned long long key;
    int at = 0;

    if (strcmp(line, "online") == 0) {
        rac4_front_go_online();
    } else if (strcmp(line, "show") == 0) {
        show();
    } else if (strncmp(line, "raw ", 4) == 0) {
        send_raw(line + 4);
    } else if (strncmp(line, "end ", 4) == 0) {
        char* rest;
        const int team = (int)strtol(line + 4, &rest, 10);
        const int slot = (int)strtol(rest, &rest, 10);

        end_match(team, slot, rest);
    } else if (strncmp(line, "invite ", 7) == 0) {
        openrac_server_invite(atoi(line + 7));
    } else if (strncmp(line, "screen ", 7) == 0) {
        screen = atoi(line + 7);
    } else if (strncmp(line, "friend ", 7) == 0) {
        snprintf(
            profile.friends[profile.friend_count].player.key,
            sizeof profile.friends[0].player.key,
            "%s",
            line + 7
        );
        profile.friend_count++;
    } else if (strncmp(line, "campaign ", 9) == 0) {
        play.playing = 0;
        play.end = atoi(line + 9);
    } else if (strcmp(line, "break") == 0) {
        net.client.heard -= 60000; /* nothing came for a minute */
    } else if (strcmp(line, "stage") == 0) {
        mp_client_started(&net.client, 0);
    } else if (strncmp(line, "staff ", 6) == 0) {
        openrac_staff_ask(atoi(line + 6), 0);
    } else if (strncmp(line, "lift ", 5) == 0) {
        openrac_staff_lift(atoi(line + 5), "Lifted");
    } else if (strncmp(line, "review ", 7) == 0) {
        openrac_staff_review(atoi(line + 7), 1);
    } else if (strncmp(line, "broadcast ", 10) == 0) {
        openrac_staff_broadcast(line + 10);
    } else if (strncmp(line, "say ", 4) == 0) {
        mp_talk_send(0, -1, line + 4);
    } else if (strcmp(line, "seats") == 0) {
        rac4_front_seats_step();
    } else if (
        sscanf(
            line,
            "do %d %d %d %llu %31s%n",
            &command.kind,
            &command.id,
            &command.value,
            &key,
            command.name,
            &at
        )
        == 5
    ) {
        command.key = key;
        snprintf(command.text, sizeof command.text, "%s", line[at] == ' ' ? line + at + 1 : "");

        if (strcmp(command.name, "-") == 0) {
            command.name[0] = 0;
        }

        rac4_front_command(&command);
    } else {
        fprintf(stderr, "not understood: %s\n", line);
        exit(2);
    }
}

int main(int argc, char** argv) {
    static const struct rac4_mp_part TALK_PART = {.extensions = EXT_VOICE, .packet = talk_packet};
    static char line[8192];
    static openrac_front_state state;
    size_t length = 0;

    if (argc != 2) {
        return 2;
    }

    openrac_guest_base = calloc(1, 0x02000000);
    snprintf(profile.name, sizeof profile.name, "%s", argv[1]);
#ifdef _WIN32
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    setvbuf(stdout, NULL, _IONBF, 0);
#else
    setvbuf(stdout, NULL, _IOLBF, 1 << 16);
    fcntl(0, F_SETFL, O_NONBLOCK);
#endif
    rac4_front_link_opening(); /* its part comes before the chat's */
    rac4_mp_part(&TALK_PART);
    mp_talk_use(&TALK);

    for (;;) {
        rac4_front_tick();
        rac4_coop_online_tick();
        play_frame();
        rac4_mp_report_tick();
        follow_match();
        GREF(int32_t, CURRENT_LEVEL) =
            net.open && net.client.room.started ? net.client.advert.level : 0;

        if (net.open && net.client.phase == MP_READY) {
            talk_begin();
            mp_talk_tick();
        } else if (net.talks) {
            net.talks = 0;
            mp_talk_close();
        }

        memset(&state, 0, sizeof state);
        rac4_front_live(&state); /* each frame, as the screens do */

#ifdef _WIN32
        // The runner pipes commands to stdin. Keep ticking while it waits for a reply.
        DWORD available = 0, got = 0;
        if (!PeekNamedPipe(input, NULL, 0, NULL, &available, NULL)) {
            break;
        }
        if (!available) {
            Sleep(FRAME_MS);
            continue;
        }
        if (!ReadFile(input, line + length, (DWORD)(sizeof line - 1 - length), &got, NULL)) {
            break;
        }
#else
        struct pollfd in = {.fd = 0, .events = POLLIN};
        if (poll(&in, 1, FRAME_MS) <= 0) {
            continue;
        }

        const ssize_t got = read(0, line + length, sizeof line - 1 - length);

#endif
        if (got <= 0) {
            break;
        }

        length += (size_t)got;
        line[length] = 0;

        for (char* end; (end = strchr(line, '\n')) != NULL;) {
            *end = 0;
            carry_out(line);
            length -= (size_t)(end + 1 - line);
            memmove(line, end + 1, length + 1);
        }
    }

    rac4_front_link_close();
    rac4_mp_close();
    return 0;
}
