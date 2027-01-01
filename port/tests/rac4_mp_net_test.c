/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's calls into DME, its objects and Medius (host/mp_dme.c, mp_netobj.c, mp_medius.c),
 * made as the game's own code makes them, on a room written here. No server and no disc. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../game/rac4-ntsc/host/mp_client.c"
#include "../game/rac4-ntsc/host/mp_ids.h"
#include "../game/rac4-ntsc/host/mp_log.h"
#include "../game/rac4-ntsc/host/mp_match.h"
#include "../game/rac4-ntsc/host/mp_net.h"
#include "../game/rac4-ntsc/host/mp_probe.h"
#include "../game/rac4-ntsc/host/mp_results.h"
#include "../game/rac4-ntsc/host/mp_wide.h"
#include "../game/rac4-ntsc/host/rac4_game.h"
#include "game/rac4-ntsc/host/mp_front.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/net_playback.h"
#include "openrac/social.h"

static void check(int ok, int line) {
    if (!ok) {
        fprintf(stderr, "rac4 mp net check failed at line %d\n", line);
        exit(1);
    }
}

#define CHECK(value) check((value), __LINE__)

/* ---- The game's calls ---- */

int func_0015DBB8(void);
int func_01E9DF88(void);
int func_01E9E138(gaddr id_out, gaddr handler);
int func_01E9E270(int flags, int connection, int to, int channel, int size, gaddr body);
int func_01E9E360(gaddr request, gaddr result);
int func_01E9E5D0(gaddr out, int connection);
int func_01E9E630(gaddr out);
int func_01E9E668(int connection, gaddr out);
int func_01E9E6B0(gaddr out, int connection);
int func_01E9E798(void);
int func_01E9E838(int connection);
int func_01E9E8C8(gaddr request);
int func_01E9EB08(gaddr options, gaddr result);
int func_01EC9340(gaddr out, int offset, int size, int kind, int count, gaddr extra);
int func_01EC93E8(gaddr, int, int, int, int, int, int, gaddr, gaddr, int);
int func_01EC94C0(gaddr out, int id);
int func_01EC95D0(gaddr type_out, gaddr name, int size);
int func_01EC9640(int type, gaddr create, gaddr update, gaddr destroy);
int func_01EC9730(gaddr out, int connection);
int func_01ED5B90(gaddr settings, gaddr error);
int func_01ED5E08(gaddr request, gaddr result, int user);
int func_01ED7948(gaddr request, gaddr callback, int user);
int func_0015ADA8(void);
void func_L00_006EC4C8(gaddr hero);
void func_L00_006ED1F8(gaddr hero);
void func_L00_006E8DC8(gaddr hero);

/* ---- The runtime ---- */

uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = 0x02000000u;
gaddr openrac_relocate_low, openrac_relocate_high;
struct openrac_online_session openrac_online;
static gaddr statics = 0x01000000u;
static int in_level;

gaddr openrac_relocate_code(gaddr address) {
    return address;
}

gaddr openrac_relocate_data(gaddr address) {
    return address;
}

gaddr openrac_relocate_level_data(int from, gaddr address) {
    (void)from;
    return address;
}

/* The port's log: the lines so far, and the last. */
static int notes;
static char note[256];

void openrac_game_note(const char* text) {
    notes++;
    snprintf(note, sizeof note, "%s", text);
}

/* No script plays here (host/mp_probe_script.c). */
void rac4_mp_probe_script(void) {}

int rac4_mp_probe_by_hand(int results) {
    (void)results;
    return 0;
}

int rac4_mp_probe_first_slot(int slots) {
    (void)slots;
    return 0;
}

void rac4_mp_probe_rules(uint8_t rules[PROBE_RULES]) {
    (void)rules;
}

gaddr openrac_guest_static(uint32_t size) {
    const gaddr at = statics;

    statics += (size + 15) & ~15u;

    return at;
}

uint32_t rac4_program_loads(void) {
    return 1;
}

/* mp_report.c, mp_integrity.c and mp_presence.c have a test of their own (rac4_mp_trust_test.c). */
void rac4_mp_report_sent(int flags, int to, int channel, const uint8_t* body, size_t size) {
    (void)flags, (void)to, (void)channel, (void)body, (void)size;
}

void rac4_mp_report_tick(void) {}

void rac4_mp_integrity_reset(void) {}

void rac4_mp_integrity_tick(void) {}

void rac4_mp_integrity_receive(openrac_net_reader body) {
    (void)body;
}

int (*openrac_game_presence)(char* out, int size);

int rac4_mp_presence(char* out, int size) {
    (void)out, (void)size;
    return 0;
}

/* The chat's part of the link's life (mp_chat.c, rac4_mp_match_test.c). */
void rac4_talk_open(void) {}

void rac4_talk_tick(void) {}

void rac4_talk_close(void) {}

int rac4_in_level(void) {
    return in_level;
}

/* The test supplies the login and room directly after the dial starts. */
openrac_transport* openrac_transport_start(
    const char* host, const char* port, int wait, const char* plain, openrac_ticket** ticket
) {
    (void)host, (void)port, (void)wait, (void)plain, (void)ticket;
    return (openrac_transport*)&statics;
}

/* skin_model.c's */
static int skins_closed;

void rac4_skin_leave(void) {
    skins_closed++;
}

/* mp_controls.c's, tested in rac4_mp_match_test.c */
void rac4_mp_controls_start(int locals) {
    (void)locals;
}

int openrac_transport_write(openrac_transport* t, const uint8_t* data, size_t size) {
    (void)t, (void)data;
    return (int)size;
}

int openrac_transport_read(openrac_transport* t, uint8_t* data, size_t size) {
    (void)t, (void)data, (void)size;
    return -1;
}

void openrac_transport_close(openrac_transport* t) {
    (void)t;
}

void openrac_transport_forget(openrac_ticket** ticket) {
    *ticket = NULL;
}

void openrac_transport_expect_key(openrac_transport* t, const char* key) {
    (void)t, (void)key;
}

const char* openrac_transport_peer_key(const openrac_transport* t) {
    (void)t;
    return "";
}

/* The heartbeat starts only on a negotiated stream. */
const char* openrac_transport_protocol(const openrac_transport* t) {
    (void)t;
    return "TLS";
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

int openrac_player_signed(void) {
    return 0;
}

enum openrac_login_result openrac_player_answer(
    int hub, const char* challenge, size_t length, char* answer, size_t capacity
) {
    (void)hub, (void)challenge, (void)length, (void)answer, (void)capacity;
    return OPENRAC_LOGIN_PLAYER;
}

/* One launcher request held until the next frame of this single-threaded test. */
static struct {
    void* record;
    void (*work)(void*);
    void (*finish)(void*);
    int asked;
    int pumps; /* Deliveries, counted apart from the game connection. */
} launcher;

/* Copies an edit without consulting the launcher on submission. */
int openrac_player_post(
    void (*work)(void*), void (*finish)(void*), const void* record, size_t size
) {
    CHECK(work && finish && !launcher.record);
    launcher.record = malloc(size);
    CHECK(launcher.record != NULL);
    memcpy(launcher.record, record, size);
    launcher.work = work;
    launcher.finish = finish;

    return 1;
}

/* Refuses the edit and returns no profile. */
int openrac_player_social(const char* command, char* answer, size_t capacity) {
    (void)answer, (void)capacity;
    launcher.asked += strncmp(command, "change2 ", sizeof "change2 " - 1) == 0;
    return 0;
}

/* Runs the queued request and its callback together for a deterministic reply. */
void openrac_player_pump(void) {
    launcher.pumps++;

    /* Most frames have no pending edit. */
    if (launcher.record) {
        launcher.work(launcher.record);
        launcher.finish(launcher.record);
        free(launcher.record);
        launcher.record = NULL;
    }
}

/* A launcher reply reaches the next frame even before the player chooses a server. */
static void test_social_pump(void) {
    openrac_social_clear();
    rac4_mp_pump();
    CHECK(openrac_social_accept("request"));
    CHECK(!launcher.asked && openrac_social_take_outcome() == OPENRAC_SOCIAL_NONE);
    rac4_mp_pump();
    CHECK(launcher.asked == 1 && openrac_social_take_outcome() == OPENRAC_SOCIAL_REFUSED);
    CHECK(openrac_social_take_outcome() == OPENRAC_SOCIAL_NONE);
}

struct openrac_online_mod openrac_game_online_mod(unsigned index) {
    (void)index;
    return (struct openrac_online_mod){0};
}

/* ---- The game's functions the bindings call ---- */

#define JOINED 0x00101000u
#define MEMBER 0x00102000u
#define HOST 0x00103000u
#define CREATE 0x00104000u
#define UPDATE 0x00105000u
#define DESTROY 0x00106000u
#define GONE 0x00107000u
#define HANDLER 0x00108000u

static struct {
    int joined, result, members[MP_ROOM_MAX], host, gone;
    int created, destroyed;
    unsigned fields;
    int got, channel, client;
    uint8_t body[MP_PACKET_MAX];
    int updates;
    int broadcasts; /* Starts the host sent to everyone. */
    int snapshots;  /* Live match states sent to late consoles. */
    int recipient;  /* Seat that received the last live state. */
} game;

static void on_joined_game(gaddr words) {
    game.joined++;
    game.result = GREF(int32_t, words);
}

static void on_member(gaddr words) {
    CHECK(GREF(int32_t, words + 4) == MP_CONNECTION);
    game.members[GREF(int32_t, words + 8)] = !GREF(int32_t, words);
}

static void on_host_now(gaddr words) {
    game.host = GREF(int32_t, words + 4);
}

static void on_gone(gaddr words) {
    (void)words;
    game.gone++;
}

/* The callbacks find their object with an id they do not pass, as 0x0015F1D0 does. */
static gaddr own_record(void) {
    const gaddr out = 0x00200000u;

    CHECK(func_01EC94C0(out, 0x5EED) == 0 && GREF(gaddr, out));

    return GREF(gaddr, out);
}

static void on_create(int creator, int id) {
    CHECK(id && GREF(int32_t, own_record() + 8) == creator);
    game.created++;
}

static void on_update(int creator, int id, int field) {
    (void)creator, (void)id;
    own_record();

    if (field >= 0) {
        game.fields |= 1u << field;
    }
}

static void on_destroy(int creator, int id) {
    (void)creator, (void)id;
    own_record();
    game.destroyed++;
}

void func_L00_006F7E18(gaddr message);

static int on_message(int connection, int channel, int client, gaddr body) {
    CHECK(connection == MP_CONNECTION);
    game.got++;
    game.channel = channel;
    game.client = client;
    memcpy(game.body, G(body), sizeof game.body);

    if (channel == CHANNEL_MATCH_STATE) {
        func_L00_006F7E18(body);
    }

    return 1;
}

openrac_host_fn openrac_guest_function(gaddr address) {
    static const struct {
        gaddr at;
        openrac_host_fn f;
    } table[] = {
        {JOINED, (openrac_host_fn)on_joined_game},
        {MEMBER, (openrac_host_fn)on_member},
        {HOST, (openrac_host_fn)on_host_now},
        {CREATE, (openrac_host_fn)on_create},
        {UPDATE, (openrac_host_fn)on_update},
        {DESTROY, (openrac_host_fn)on_destroy},
        {GONE, (openrac_host_fn)on_gone},
        {HANDLER, (openrac_host_fn)on_message},
    };

    for (size_t i = 0; i < sizeof table / sizeof table[0]; i++) {
        if (table[i].at == address) {
            return table[i].f;
        }
    }

    CHECK(0);

    return NULL;
}

void func_0051FDC0(gaddr hero, gaddr place, gaddr rotation, int a, int b, int c, int d, int e) {
    (void)hero, (void)place, (void)rotation, (void)a, (void)b, (void)c, (void)d, (void)e;
}

int func_0015ADA8__game(void) {
    return game.updates++;
}

void func_L00_006EC4C8__game(gaddr hero) {
    (void)hero;
    game.updates++;
}

void func_L00_006ED1F8__game(gaddr hero) {
    (void)hero;
    game.updates++;
}

void func_L00_006E8DC8__game(gaddr hero) {
    (void)hero;
    game.updates++;
}

void func_L00_006ECBD0(gaddr hero) {
    (void)hero;
}

/* The damage queue (mp_hits.c), which tests/net_hits_test.c plays. */
OPENRAC_GUEST_GLOBAL gaddr openrac_guest_sp = 0x00700000u;

gaddr openrac_guest_frame(uint32_t size) {
    return openrac_guest_sp -= (size + 15) & ~15u;
}

static struct {
    int queued, added;
    float push;
} hit;

void func_00474488(gaddr moby, gaddr record);
void func_00474580(gaddr moby, int source, int flags, __int128 place, __int128 push, float damage);

void func_00474488__hooked(gaddr moby, gaddr record) {
    CHECK(moby && record);
    hit.queued++;
}

void func_00474580__game(
    gaddr moby, int source, int flags, __int128 place, __int128 push, float damage
) {
    CHECK(moby && !source && flags == 1 && !place && damage > 0);
    memcpy(&hit.push, &push, sizeof hit.push);
    hit.added++;
}

int func_00517BB0__game(gaddr player, gaddr moby, int keep) {
    (void)player, (void)moby, (void)keep;
    return 1;
}

float func_00548478(int inventory, int weapon, int part, int level) {
    (void)inventory, (void)weapon, (void)part, (void)level;
    return 10;
}

/* With no room every hit is the game's, untouched. */
static void test_hits_closed(void) {
    const float push[4] = {0.5f};
    __int128 word;

    memcpy(&word, push, sizeof word);
    func_00474488(0x1000, 0x2000);
    func_00474580(0x1000, 0, 1, 0, word, 2);
    CHECK(hit.queued == 1 && hit.added == 1 && hit.push == 0.5f);
    CHECK(openrac_guest_sp == 0x00700000u);
}

/* The game's session, as short as the port sees it. */
#define PHASE NET_STATE
#define SETUP 0x00500000u

static struct {
    int level, started, left, connects;
    int quits; /* Calls to the game's quit callback during a map. */
} session;

int func_0015D818(void) {
    GREF(int32_t, PHASE) = 5;
    return 0;
}

int func_0015A170(gaddr address) {
    CHECK(address && GREF(int32_t, address) == 0);
    session.connects++;
    GREF(int32_t, PHASE) = 7;
    return 0;
}

int func_0015AA58(void) {
    GREF(int32_t, PHASE) = 10;
    return 0;
}

/* Leaving the game's session releases its objects through DME. */
/* Leaves through DME so the next map must join a fresh session. */
void func_0015B370(void) {
    session.left++;
    CHECK(func_01E9E838(MP_CONNECTION) == 0);
    GREF(int32_t, PHASE) = 5;
    GREF(gaddr, NET_SETTINGS) = 0;
}

void func_0015F0D0(void) {
    session.started++;
}

void func_001608D0(int mode) {
    GREF(uint8_t, 0x001737E8u) = (uint8_t)mode;
}

/* Records a level request without loading another program. */
void func_0045CA60(int level, int warp, int mission) {
    CHECK(warp == 0 && mission == -1);
    session.level = level;
}

/* Checks that the map still owns its settings when the quit callback restores the controls. */
void func_004B7A68(int accepted) {
    CHECK(accepted && in_level && GREF(gaddr, NET_SETTINGS));
    CHECK(!GREF(int32_t, CHANGE_PENDING));
    session.quits++;
    session.level = 0;
    GREF(int32_t, CHANGE_PENDING) = 1;
}

void func_L00_00707A98(void) {}

/* mp_fairplay.c has its own test. */
static int g_shots_seen;

void rac4_mp_fairplay_tick(void) {}

void rac4_mp_fairplay_shot(int slot, int kind, int item, int32_t stamp) {
    (void)slot, (void)kind, (void)item, (void)stamp;
    g_shots_seen++;
}

/* ---- A player's own pad and shots (mp_shots.c) ---- */

#define SHOT_PAD 0x00700000u
#define SHOT_QUEUE 0x00701000u
#define SHOT_NOW 100000

void func_L00_006066F0(gaddr pad, int ticks);
int func_00548620(
    gaddr queue,
    int kind,
    gaddr pad,
    int local,
    int time,
    int source,
    int item,
    int slot,
    gaddr moby,
    gaddr data
);

static int g_shot_sent; /* the stamp in the last local shot's message */

void func_L00_006066F0__game(gaddr pad, int ticks) {
    GREF(int32_t, pad + 0x568) = ticks;
}

int func_00548620__game(
    gaddr queue,
    int kind,
    gaddr pad,
    int local,
    int time,
    int source,
    int item,
    int slot,
    gaddr moby,
    gaddr data
) {
    (void)kind, (void)source, (void)item, (void)moby, (void)data;

    if (time == -1) {
        time = GREF(int32_t, 0x00172378) + (int)((float)GREF(int32_t, pad + 0x568) * 16.666666f);
    }

    for (int i = 0; i < 32; i++) {
        const gaddr event = queue + 0x30 + i * 0x50;

        if (GREF(uint8_t, event + 2) == 0xFF) {
            GREF(uint8_t, event + 2) = (uint8_t)slot;
            GREF(int32_t, event + 4) = time;
            g_shot_sent = local ? time : g_shot_sent;
            return 1;
        }
    }

    return 0;
}

static int32_t shot_time(int i) {
    return GREF(int32_t, SHOT_QUEUE + 0x30 + i * 0x50 + 4);
}

static void test_shots(void) {
    const int32_t time = GREF(int32_t, 0x00172378), alone = GREF(int32_t, NET_ALONE);

    for (int i = 0; i < 32; i++) {
        GREF(uint8_t, SHOT_QUEUE + 0x30 + i * 0x50 + 2) = 0xFF;
    }

    GREF(int32_t, 0x00172378) = SHOT_NOW;
    GREF(int32_t, NET_ALONE) = 0;

    /* The game asks for five ticks and gets none; the shot acts now and its message says five later. */
    func_L00_006066F0(SHOT_PAD, 5);
    CHECK(GREF(int32_t, SHOT_PAD + 0x568) == 0);
    CHECK(func_00548620(SHOT_QUEUE, 8, SHOT_PAD, 1, -1, 0, 1, 0, 0, 0) == 1);
    CHECK(shot_time(0) == SHOT_NOW && g_shot_sent == SHOT_NOW + 83);
    CHECK(GREF(int32_t, SHOT_PAD + 0x568) == 0);

    /* Another console's: a little before its stamp, and at once when that is nonsense. */
    CHECK(func_00548620(SHOT_QUEUE, 8, 0, 0, SHOT_NOW + 83, 1, 1, 0, 0, SHOT_PAD) == 1);
    CHECK(shot_time(1) == SHOT_NOW + 33);
    CHECK(func_00548620(SHOT_QUEUE, 8, 0, 0, 0x7FFFFFFF, 1, 1, 0, 0, SHOT_PAD) == 1);
    CHECK(shot_time(2) == SHOT_NOW && g_shots_seen == 2);

    /* Nothing is sent: nothing is ahead. */
    GREF(int32_t, NET_ALONE) = 1;
    CHECK(func_00548620(SHOT_QUEUE, 8, SHOT_PAD, 1, -1, 0, 1, 0, 0, 0) == 1);
    CHECK(shot_time(3) == SHOT_NOW && g_shot_sent == SHOT_NOW);
    GREF(int32_t, 0x00172378) = time;
    GREF(int32_t, NET_ALONE) = alone;
}

int func_005185D0__hooked(gaddr hero, int apply) {
    (void)hero;
    return apply;
}

static int g_vehicle_sends;

void func_L00_006F3BC8(gaddr vehicle, int now);

void func_L00_006F3BC8__game(gaddr vehicle, int now) {
    if (now >= GREF(int32_t, vehicle + 0x2C0) + 67) {
        GREF(int32_t, vehicle + 0x2C0) = now;
        g_vehicle_sends++;
    }
}

static void test_vehicle(void) {
    const gaddr vehicle = SHOT_PAD;
    const int32_t alone = GREF(int32_t, NET_ALONE);

    GREF(int32_t, NET_ALONE) = 0;
    GREF(int32_t, vehicle + 0x2C0) = 1000;
    func_L00_006F3BC8(vehicle, 1017);
    CHECK(g_vehicle_sends == 0 && GREF(int32_t, vehicle + 0x2C0) == 1000);
    func_L00_006F3BC8(vehicle, 1034);
    CHECK(g_vehicle_sends == 1 && GREF(int32_t, vehicle + 0x2C0) == 1034);
    GREF(int32_t, NET_ALONE) = 1;
    func_L00_006F3BC8(vehicle, 1070);
    CHECK(g_vehicle_sends == 1);
    GREF(int32_t, NET_ALONE) = alone;
}

/* mp_spectate.c: nobody is out of the match here. */
int rac4_watched(int local) {
    (void)local;
    return -1;
}

void func_L00_0075C110(void) {}

/* ---- A room ---- */

#define BUFFER 0x00201000u
#define WORD 0x00202000u

/* The bytes of a relay as it comes: class, channel, body. */
static void arrive(struct mp_client* c, int32_t from, int kind, const uint8_t* body, size_t size) {
    static uint8_t bytes[4 + MP_PACKET_MAX];

    bytes[0] = (uint8_t)(from >> 24);
    bytes[1] = (uint8_t)(from >> 16);
    bytes[2] = (uint8_t)(from >> 8);
    bytes[3] = (uint8_t)from;
    bytes[4] = (uint8_t)kind;
    memcpy(bytes + 5, body, size);
    CHECK(enqueue(c, PACKET_RELAY, from, 0, (reader){bytes + 4, size + 1}));
}

static void message_from(struct mp_client* c, int32_t from, int channel, size_t size) {
    static uint8_t body[MP_PACKET_MAX];

    body[0] = MP_CLASS_GAME;
    body[1] = (uint8_t)channel;
    memset(body + 2, 0, sizeof body - 2);
    body[2] = 1;
    arrive(c, from, RELAY_ROOM_PACKET, body, size + 2);
}

/* An event of the object `id`, as the game sends one: flags with the length past the head, the time,
 * then whose it is. */
static void event_from(struct mp_client* c, int32_t from, uint32_t id) {
    uint8_t body[2 + 0x12] = {MP_CLASS_GAME, CHANNEL_GUBER_EVENT, 0x61};

    memcpy(body + 2 + 8, &id, 4);
    arrive(c, from, RELAY_ROOM_PACKET, body, sizeof body);
}

/* The settings of a room whose slot k is client k's. */
static void settings_fill(uint8_t* s) {
    memset(s, 0, GAME_SETTINGS_BYTES);
    memset(s + SETTINGS_TEAMS, 0xFF, 10);
    memset(s + SETTINGS_CLIENTS, 0xFF, 10);
    s[SETTINGS_CLIENTS] = 0;
    s[SETTINGS_CLIENTS + 1] = 1;
    s[SETTINGS_LEVEL] = 41;
    s[SETTINGS_PLAYERS] = 2;
}

/* Builds the id that object_from writes with the creator plus one in the high half. */
static int32_t object_id(int client, int serial) {
    return (client + 1) << 16 | serial;
}

static void object_from(
    struct mp_client* c, int32_t from, int client, int type, int count, const uint8_t* data
) {
    uint8_t body[16 + GAME_SETTINGS_BYTES] = {0};

    body[1] = (uint8_t)(client + 1);
    body[3] = (uint8_t)count;
    body[7] = (uint8_t)type;
    body[11] = body[15] = (uint8_t)client;
    memcpy(body + 16, data, mp_object_bytes(type));
    arrive(c, from, RELAY_OBJECT, body, 16 + mp_object_bytes(type));
}

static void enter(struct mp_client* c, int host) {
    c->phase = MP_READY;
    c->session = 101;
    c->entering = 0;
    c->room = (struct mp_room){.in = 1, .count = 2, .capacity = 10, .host = host ? 101 : 100};
    c->room.member[0] = (struct mp_member){.session = 100, .client = 0, .typed = 1};
    c->room.member[1] = (struct mp_member){.session = 101, .client = 1, .typed = 1};
}

static void connect_and_join(void) {
    CHECK(func_01E9E360(BUFFER, WORD) == 0 && GREF(int32_t, WORD + 8) == MP_CONNECTION);
    CHECK(func_01E9E6B0(WORD, MP_CONNECTION) == 0 && GREF(int32_t, WORD) == 1);
    memset(G(BUFFER), 0, 80);
    GREF(gaddr, BUFFER + 0x20) = JOINED;
    GREF(gaddr, BUFFER + 0x28) = MEMBER;
    GREF(gaddr, BUFFER + 0x30) = HOST;
    CHECK(func_01E9EB08(BUFFER, WORD) == 0 && !game.joined);
}

/* Without the online entry nothing answers but "no". */
static void test_closed(void) {
    CHECK(!rac4_mp_client() && !mp_dme_joined());
    CHECK(func_0015DBB8() == 0 && func_01E9E798() == 12 && func_01E9DF88() == 0);
    CHECK(func_01E9E360(BUFFER, WORD) == 8 && func_01E9EB08(BUFFER, WORD) == 8);
    CHECK(func_01E9E6B0(WORD, 0) == 8 && func_01E9E5D0(WORD, 0) == 8);
    CHECK(func_01E9E270(0, 0, -1, 0, 0x1C, BUFFER) == 8);
    CHECK(func_01EC93E8(WORD, 1, 4, 0, 0, 0, 0, BUFFER, 0, 1) != 0);
    CHECK(func_01EC94C0(WORD, 77) == 0 && !GREF(gaddr, WORD));
    CHECK(func_01ED5B90(0, 0) < 0 && func_01ED5E08(0, 0, 0) < 0 && func_01ED7948(0, GONE, 0) < 0);
    CHECK(!game.gone);
    CHECK(func_01E9E630(WORD) == 0 && func_01E9E668(0, WORD) == 0 && func_01E9E668(0, 0) == 0x17);
    CHECK(func_0015ADA8() == 0);
    CHECK(launcher.pumps == 1);
    func_L00_006EC4C8(0);
    func_L00_006ED1F8(0);
    func_L00_006E8DC8(0);
    CHECK(game.updates == 4);

    /* Leaving what was never joined calls back at once, as the game waits for it. */
    memset(G(BUFFER), 0, 16);
    GREF(gaddr, BUFFER + 8) = GONE;
    CHECK(func_01E9E8C8(BUFFER) == 0 && game.gone == 1);
}

/* What 0x0015DDF0 and 0x0015E848 register. */
static void set_up_library(void) {
    CHECK(func_0015DBB8() == 0);

    for (int i = 0; i < MP_CHANNELS; i++) {
        CHECK(func_01E9E138(WORD, HANDLER) == 0 && GREF(int32_t, WORD) == i);
    }

    CHECK(func_01E9E138(WORD, HANDLER) != 0);
    strcpy(G(BUFFER), "PlayerData");
    CHECK(func_01EC9340(WORD, 0, 16, 6, 4, 0) == 0 && GREF(int32_t, WORD) == 0);
    CHECK(func_01EC9340(WORD, 0, 16, 6, 4, 0) == 0 && GREF(int32_t, WORD) == 1);
    CHECK(func_01EC95D0(WORD, BUFFER, 0xC0) == 0 && GREF(int32_t, WORD) == OBJECT_PLAYER_DATA);
    CHECK(func_01EC95D0(WORD, BUFFER, 0x1C4) == 0 && GREF(int32_t, WORD) == OBJECT_GAME_SETTINGS);
    CHECK(func_01EC95D0(WORD, BUFFER, 0x1C8) != 0 && func_01EC9640(2, 0, 0, 0) != 0);
    CHECK(func_01EC9640(OBJECT_PLAYER_DATA, CREATE, UPDATE, DESTROY) == 0);
    CHECK(func_01EC9640(OBJECT_GAME_SETTINGS, CREATE, UPDATE, DESTROY) == 0);
}

/* Checks a broadcast release frame, including the size of its two tags and two words. */
static void check_release(reader* sent, int32_t id) {
    CHECK(openrac_net_read_i32(sent) == 10);
    CHECK(openrac_net_read_u8(sent) == PACKET_RELAY);
    CHECK(openrac_net_read_i32(sent) == 0);
    CHECK(openrac_net_read_u8(sent) == RELAY_OBJECT_RELEASE);
    CHECK(openrac_net_read_i32(sent) == id);
}

/* Sends a game message and feeds its typed relay back as the other console's. */
static void check_objective(struct mp_client* c, int channel, int size) {
    const int before = game.got;

    const struct mp_member* other = &c->room.member[0];
    c->out_len = 0;
    CHECK(func_01E9E270(MP_RELIABLE, MP_CONNECTION, -1, channel, size, BUFFER) == 0);
    reader sent = {c->out, c->out_len};

    /* Each frame has a length, a relay opcode, a broadcast destination and a relay kind. */
    CHECK(openrac_net_read_i32(&sent) == (int)c->out_len - (int)sizeof(int32_t));
    CHECK(openrac_net_read_u8(&sent) == PACKET_RELAY && openrac_net_read_i32(&sent) == 0);
    CHECK(openrac_net_read_u8(&sent) == RELAY_TYPED);
    arrive(c, other->session, RELAY_TYPED, sent.p, sent.n);
    mp_client_deliver(c);
    CHECK(game.got == before + 1 && game.channel == channel && game.client == other->client);
    CHECK(!memcmp(game.body, G(BUFFER), (size_t)size));
}

/* Builds an event for the map's object 13 in category six. The low four bits are the kind
 * (seen in game code: guber_event_get_send_size). */
static void check_map_event(struct mp_client* c, int kind, const void* data, size_t bytes) {
    const uint32_t header[] = {
        (uint32_t)bytes << 4 | (uint32_t)kind,
        1,
        mp_uid_make(0x0600000Du, MP_NOBODY, c->room.capacity),
    };
    memcpy(G(BUFFER), header, sizeof header);
    mp_event_sender(G(BUFFER), c->room.member[0].client);
    memcpy(G(BUFFER + sizeof header), data, bytes);
    check_objective(c, CHANNEL_GUBER_EVENT, (int)(sizeof header + bytes));
}

/* Checks the last player on both sides of the four-bit sender limit. */
static void test_wide_objectives(struct mp_client* c) {
    /* The same map object and two live consoles suffice at every capacity. */
    for (int width = MP_DISC_SLOTS + 1; width <= MP_ROOM_MAX; width++) {
        const int last = width - 1;

        mp_wide_open(width);
        c->room.capacity = width;
        c->room.member[0].client = c->slot_client[0] = (uint8_t)last;
        mp_dme_member(last, 0);

        /* A flag capture, node state and hide (kind nine), hill timer and capture point.
         * The hill timer and the change of owner both use kind two
         * (seen in game code: flag_handle_event, node_handle_net_event, hill_handle_event,
         * capture_point_handle_event). */
        const uint8_t flag[] = {1, (uint8_t)last};
        const int32_t node = 1;
        const int32_t hill[] = {last, 1};
        const int32_t point[] = {0, 1, last};
        const int32_t captured[] = {1, 0};

        check_map_event(c, 1, flag, sizeof flag);
        check_map_event(c, 0, &node, sizeof node);
        check_map_event(c, 9, &node, 0);
        check_map_event(c, 2, hill, sizeof hill);
        check_map_event(c, 0, point, sizeof point);
        check_map_event(c, 2, captured, sizeof captured);

        GREF(uint8_t, BUFFER) = (uint8_t)last;
        check_objective(c, CHANNEL_JUGGERNAUT, 1);
        mp_dme_member(last, 1);
    }

    c->room.member[0].client = c->slot_client[0] = 0;
    c->room.capacity = MP_DISC_SLOTS;
    mp_wide_open(MP_DISC_SLOTS);
}

/* Exercises a guest's game calls from joining to taking over the room and leaving the match. */
static void test_guest(void) {
    static uint8_t s[GAME_SETTINGS_BYTES], player[PLAYER_DATA_BYTES];
    struct mp_client* c = rac4_mp_client();

    CHECK(c && func_01E9E360(BUFFER, WORD) == 8); /* no room yet */
    enter(c, 0);
    connect_and_join();

    /* A record that came before the game was in its room is not kept: it is asked for again. */
    settings_fill(s);
    object_from(c, 100, 0, OBJECT_GAME_SETTINGS, 1, s);
    rac4_mp_pump();
    CHECK(!game.created);
    CHECK(func_01E9E798() == 0);
    CHECK(game.joined == 1 && game.result == 0 && game.members[0] == 1 && game.host == 0);
    CHECK(!game.members[1]); /* not itself */
    CHECK(func_01E9E5D0(WORD, MP_CONNECTION) == 0 && GREF(int32_t, WORD) == 1);
    CHECK(func_01EC9730(WORD, MP_CONNECTION) == 0 && GREF(int32_t, WORD) == 0);

    object_from(c, 100, 0, OBJECT_GAME_SETTINGS, 1, s);
    func_01E9E798();
    CHECK(game.created == 1 && c->slot_client[1] == 1);

    /* The room's messages go to their handler; a match's wait for the map, then for the hero. */
    message_from(c, 100, CHANNEL_MATCH_RULES, 0x58);
    func_01E9E798();
    CHECK(game.got == 1 && game.channel == CHANNEL_MATCH_RULES && game.client == 0);
    CHECK(game.body[0] == 1);
    message_from(c, 100, CHANNEL_PROXIMITY_TRIGGER, 3);
    func_01E9E798();
    CHECK(game.got == 1);
    in_level = 1;
    GREF(int32_t, CURRENT_LEVEL) = 41;
    func_01E9E798();
    CHECK(game.got == 1);
    GREF(gaddr, HERO_POINTERS) = 0x00300000u;
    GREF(gaddr, 0x00300000u + 0x2F28) = 0x00310000u;
    GREF(int32_t, 0x00310004u) = 1;
    func_01E9E798();
    CHECK(game.got == 2 && game.channel == CHANNEL_PROXIMITY_TRIGGER);

    /* A link to a moby past the map's table is refused, with this map's own table. */
    GREF(gaddr, 0x002213F4u) = 0x00400000u;
    GREF(gaddr, 0x00221410u) = 0x00400100u;
    message_from(c, 100, CHANNEL_OBJECT_LINK, 8);
    func_01E9E798();
    CHECK(game.got == 2);
    GREF(gaddr, 0x00221410u) = 0x00400200u;
    message_from(c, 100, CHANNEL_OBJECT_LINK, 8);
    func_01E9E798();
    CHECK(game.got == 3);

    /* A flag's or a node's event is taken when the map has that many objects of its kind: the counts
     * are beside the pools the map fills, not in the method table at 0x003D37A0. */
    GREF(gaddr, 0x00220D88u) = 0x00500000u;
    GREF(gaddr, 0x00500000u + 0x58u) = 0x00500100u;
    GREF(uint32_t, 0x0022218Cu) += 2; /* the map's objects are set up */
    GREF(int32_t, 0x003D37A0u + 6 * 4) = 512;
    event_from(c, 100, 0xF600000Du);
    func_01E9E798();
    CHECK(game.got == 3);
    GREF(int32_t, 0x003D37A0u + 6 * 4) = 0;
    GREF(int32_t, 0x004B4998u + 6 * 4) = 512;
    event_from(c, 100, 0xF600000Du);
    event_from(c, 100, 0xF6000200u);
    func_01E9E798();
    CHECK(game.got == 4 && game.channel == CHANNEL_GUBER_EVENT && game.client == 0);

    /* A match has no menu tick to collect the block and clan replies. */
    const int before_edits = launcher.asked;

    CHECK(openrac_social_block("Other") && launcher.asked == before_edits);
    func_0015ADA8();
    CHECK(openrac_social_take_outcome() == OPENRAC_SOCIAL_REFUSED);
    CHECK(openrac_social_clan_leave() && launcher.asked == before_edits + 1);
    func_0015ADA8();
    CHECK(openrac_social_take_outcome() == OPENRAC_SOCIAL_REFUSED);
    CHECK(openrac_social_take_outcome() == OPENRAC_SOCIAL_NONE);

    test_wide_objectives(c);

    /* Another player's data: each field is told, then only what changed. */
    game.fields = 0;
    object_from(c, 100, 0, OBJECT_PLAYER_DATA, 2, player);
    func_01E9E798();
    CHECK(game.created == 2 && game.fields == (1u << PLAYER_FIELDS) - 1);
    game.fields = 0;
    player[0x38] = 5;
    object_from(c, 100, 0, OBJECT_PLAYER_DATA, 2, player);
    func_01E9E798();
    CHECK(game.fields == 1u << 4);

    /* The game's own record of its player goes out, and is found by its id. */
    memset(G(BUFFER), 0, PLAYER_DATA_BYTES);
    GREF(int32_t, BUFFER + PLAYER_SLOT) = 1;
    c->out_len = 0;
    CHECK(func_01EC93E8(WORD, 1, 2, 0, 0, 0, 0, BUFFER, 0, OBJECT_PLAYER_DATA) == 0);
    const int32_t id = GREF(int32_t, WORD);

    CHECK(id && func_01EC94C0(WORD, id) == 0);
    const gaddr record = GREF(gaddr, WORD);

    CHECK(record && GREF(int32_t, record + 8) == 1);
    CHECK(GREF(int32_t, GREF(gaddr, record + 0x1C) + PLAYER_SLOT) == 1);
    CHECK(func_01EC93E8(WORD, 1, 4, 0, 0, 0, 0, BUFFER, 0, OBJECT_GAME_SETTINGS) != 0);

    /* The host goes: the game hears of the player, then his hero's record ends, the settings stay. */
    const int32_t before = game.destroyed;

    c->events.departed(NULL, 100, 0);
    CHECK(!game.members[0] && game.destroyed == before + 1);

    /* The guest inherits the settings, which were created before its own player. */
    c->room.host = c->session;
    c->events.host(NULL, 0, 1);
    c->out_len = 0;
    CHECK(func_01E9E838(MP_CONNECTION) == 0);

    /* The server must see the player release while its slot still exists. */
    reader sent = {c->out, c->out_len};

    check_release(&sent, id);
    check_release(&sent, object_id(0, 1));
    CHECK(!sent.n);
    CHECK(!mp_dme_joined() && game.destroyed == before + 3 && c->room.in);
    CHECK(func_01E9E270(0, MP_CONNECTION, -1, 0, 0x1C, BUFFER) == 8);
    game.joined = 0;
    connect_and_join();
    CHECK(func_01E9E798() == 0 && game.joined == 1);

    /* The link breaks for good: the game ends the match by its own flag. */
    GREF(uint8_t, NET_LINK_LOST) = 0;
    rac4_mp_close();
    CHECK(GREF(uint8_t, NET_LINK_LOST) == 1 && !rac4_mp_client());
    CHECK(func_01E9E798() == 12 && func_01E9E838(MP_CONNECTION) == 0 && !mp_dme_joined());
}

static void change(uint8_t* s, int slot, int client, int state) {
    s[SETTINGS_CLIENTS + slot] = (uint8_t)client;
    s[SETTINGS_STATES + slot] = (uint8_t)state;
}

/* A host's game from its room to its map and back into the room, then a guest's. */
static void test_match(void) {
    static const struct mp_match_player player = {.skin = 3, .team = 1};
    struct mp_advert game_made =
        {.mode = MODE_DEATHMATCH, .level = 44, .players = 1, .capacity = 10, .name = "Our game"};
    uint8_t* s = G(SETUP);

    in_level = 0;
    GREF(int32_t, CURRENT_LEVEL) = 0;
    GREF(gaddr, 0x0021DDA4u) = 0x00500800u;
    CHECK(!rac4_mp_match_create(&game_made, &player));
    CHECK(rac4_mp_open("server.example", "Player", 1));

    struct mp_client* c = rac4_mp_client();

    c->phase = MP_READY;
    c->session = 101;
    rac4_mp_match_rules(MODE_DEATHMATCH, game_made.rules);
    CHECK(game_made.rules[0] == MODE_DEATHMATCH);
    CHECK(rac4_mp_match_create(&game_made, &player) && !rac4_mp_match_create(&game_made, &player));
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_ENTERING);
    enter(c, 1);
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_SETTINGS && session.connects == 1);
    CHECK(GREF(uint16_t, NET_STATE + 0x198) == 44 && GREF(int32_t, 0x0021DBC0u) == MODE_DEATHMATCH);

    settings_fill(s);
    s[SETTINGS_LEVEL] = 44;
    GREF(int32_t, SETUP + 0x1A0) = -1;
    GREF(gaddr, NET_SETTINGS) = SETUP;
    GREF(int32_t, NET_STATE + 0x10) = 1;
    GREF(uint8_t, NET_STATE + 0x250) = 1;
    change(s, 0, 1, SLOT_JOINED);
    change(s, 1, 0, SLOT_JOINED);
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_STAGING && !rac4_mp_match_can_start());
    rac4_mp_log_changes();
    CHECK(strcmp(note, "rac4: online: match: staging") == 0);

    /* A line for a change, none for a frame. */
    const int told = notes;

    rac4_mp_log_changes();
    CHECK(notes == told);
    CHECK(rac4_mp_match_change(0, 1, 5, 1) && s[SETTINGS_SKINS] == 5);
    CHECK(!rac4_mp_match_change(1, 1, 5, 1) && !rac4_mp_match_change(0, 1, MP_SKINS, 1));
    s[SETTINGS_STATES + 1] = SLOT_READY;

    /* The slot of a host who left says "started" with no time: no map loads by it. */
    s[SETTINGS_STATES] = SLOT_STARTED;
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_STAGING && !s[SETTINGS_STATES]);
    GREF(int32_t, NET_STATE + 0x218) = 1000;
    CHECK(rac4_mp_match_can_start() && rac4_mp_match_start() && session.started == 1);
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_STARTING && rac4_mp_match_countdown() == 4);
    GREF(int32_t, NET_STATE + 0x218) = 5000;
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_PLAYING && session.level == 44);
    CHECK(skins_closed == 1); /* or the loading picture hangs */
    CHECK(GREF(int32_t, 0x00500800u) == 1);
    rac4_mp_match_update(); /* the menu runs a few frames more */
    CHECK(rac4_mp_match_phase() == MATCH_PLAYING);
    in_level = 1;
    GREF(int32_t, CURRENT_LEVEL) = 44;
    /* The same network update continues delivering replies during play. */
    const int before = launcher.pumps;

    func_0015ADA8();
    CHECK(launcher.pumps == before + 1);

    /* Back in level 0: the results, and the same room again. */
    in_level = 0;
    GREF(int32_t, CURRENT_LEVEL) = 0;
    rac4_mp_match_update(); /* the lobby still loads */
    CHECK(rac4_mp_match_phase() == MATCH_PLAYING && !session.left);
    GREF(uint8_t, 0x002209BCu) = 1;
    rac4_mp_match_update();
    CHECK(session.left == 1 && rac4_mp_match_played(0) && c->room.in && !c->room.started);
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_SETTINGS && session.connects == 2);
    CHECK(rac4_mp_match_played(1) && !rac4_mp_match_played(0));
    rac4_mp_match_leave();
    CHECK(rac4_mp_match_phase() == MATCH_NONE && !c->room.in && session.left == 2);

    /* A guest asks for his slot; the host says the room is full. */
    c->game_count = 1;
    strcpy(c->games[0].code, "ABCD");
    CHECK(rac4_mp_match_join("ABCD", &player));
    enter(c, 0);
    rac4_mp_match_update();
    change(s, 0, 0, SLOT_JOINED);
    change(s, 1, 0xFF, SLOT_JOINED);
    GREF(gaddr, NET_SETTINGS) = SETUP;
    GREF(uint8_t, NET_STATE + 0x250) = 0;
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_ASKING && GREF(uint8_t, NET_STATE + 0x634) == 1);
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_ASKING);
    GREF(uint8_t, NET_STATE + 0x634) = 0;
    GREF(int32_t, NET_STATE + 0x638) = JOIN_ROOM_FULL;
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_NONE && rac4_mp_match_trouble() == TROUBLE_FULL);
    CHECK(rac4_mp_match_trouble() == TROUBLE_NONE);
    rac4_mp_close();
}

/* A host leaving staging hands the settings to the elected guest without a release in between. */
static void test_leave_staging(void) {
    const struct mp_match_player player = {0};
    const struct mp_advert advert =
        {.mode = MODE_DEATHMATCH, .level = 44, .players = 1, .capacity = 10, .name = "Room"};

    CHECK(rac4_mp_open("server.example", "Player", 1));
    struct mp_client* c = rac4_mp_client();

    c->phase = MP_READY;
    CHECK(rac4_mp_match_create(&advert, &player));
    enter(c, 1);
    rac4_mp_match_update();
    CHECK(mp_objects_create(mp_net_objects(), OBJECT_GAME_SETTINGS) >= 0);
    settings_fill(G(SETUP));
    GREF(gaddr, NET_SETTINGS) = SETUP;
    GREF(int32_t, NET_CONSOLE) = mp_client_index(c);
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_STAGING);
    c->out_len = 0;
    rac4_mp_match_leave();

    reader sent = {c->out, c->out_len};

    /* Only the party packet and its opcode. A relay would destroy the guest's settings. */
    CHECK(openrac_net_read_i32(&sent) == 2);
    CHECK(openrac_net_read_u8(&sent) == PACKET_PARTY);
    CHECK(openrac_net_read_u8(&sent) == PARTY_LEAVE && !sent.n);
    rac4_mp_close();
}

/* Enters the test room as its first guest, before the host sends the settings. */
static struct mp_client* guest_enter(void) {
    static const struct mp_match_player player = {.skin = 3, .team = 1};

    in_level = 0;
    GREF(int32_t, CURRENT_LEVEL) = 0;
    GREF(gaddr, NET_SETTINGS) = 0;
    GREF(uint8_t, NET_STATE + 0x250) = 0;
    CHECK(rac4_mp_open("server.example", "Player", 1));

    struct mp_client* c = rac4_mp_client();

    c->phase = MP_READY;
    c->session = 101;
    c->game_count = 1;
    strcpy(c->games[0].code, "ABCD");
    CHECK(rac4_mp_match_join("ABCD", &player));
    enter(c, 0);

    return c;
}

/* Into a room as a guest, through a match, and back in the menu with `s` as the room has it. */
static struct mp_client* guest_back(uint8_t* s) {
    struct mp_client* c = guest_enter();

    rac4_mp_match_update();
    settings_fill(s);
    s[SETTINGS_LEVEL] = 44;
    GREF(int32_t, NET_STATE + 0x10) = 1;
    GREF(int32_t, NET_STATE + 0x218) = 5000;
    GREF(int32_t, SETUP + SETTINGS_MAP_AT) = 5000;
    change(s, 0, 0, SLOT_STARTED);
    change(s, 1, 1, SLOT_READY);
    GREF(gaddr, NET_SETTINGS) = SETUP;
    rac4_mp_match_update();
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_PLAYING && session.level == 44);
    session.level = 0;
    in_level = 1;
    GREF(int32_t, CURRENT_LEVEL) = 44;
    rac4_mp_match_update();
    in_level = 0;
    GREF(int32_t, CURRENT_LEVEL) = 0;
    GREF(uint8_t, 0x002209BCu) = 1;
    rac4_mp_match_update();
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_SETTINGS);
    GREF(gaddr, NET_SETTINGS) = SETUP; /* the answer to his REPLAY */

    return c;
}

/* A guest is back in the menu before the host is, and is sent the settings of the match that is over. */
static void test_back_first(void) {
    uint8_t* s = G(SETUP);

    guest_back(s);

    /* While the host is away, no map loads. */
    for (int i = 0; i < 4; i++) {
        rac4_mp_match_update();
        CHECK(rac4_mp_match_phase() == MATCH_SETTINGS && !session.level);
    }

    /* The host leaves his old game and opens the next: the guest asks for a slot in it. */
    GREF(gaddr, NET_SETTINGS) = 0;
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_SETTINGS);
    change(s, 0, 0, SLOT_JOINED);
    change(s, 1, 0xFF, SLOT_JOINED);
    GREF(int32_t, SETUP + SETTINGS_MAP_AT) = -1;
    GREF(gaddr, NET_SETTINGS) = SETUP;
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_ASKING && !session.level);
    rac4_mp_close();
    rac4_mp_match_leave();
}

/* Object serials across two matches. Each console keeps counting when it rejoins. */
enum {
    FIRST_SETTINGS = 1,
    FIRST_PLAYER,
    NEXT_SETTINGS,
    NEXT_PLAYER
};

/* Publishes the host's settings through the relay and gives the game their record. */
static void publish_settings(struct mp_client* c, int serial, int state) {
    struct mp_objects* objects = mp_net_objects();
    const struct mp_object_host* host = &objects->host;
    const int32_t id = object_id(0, serial);
    uint8_t* settings = G(SETUP);

    settings_fill(settings);
    settings[SETTINGS_PLAYERS] = (uint8_t)c->room.count;
    settings[SETTINGS_STATES] = (uint8_t)state;

    /* A started map is due now. Staging has no map time. */
    GREF(int32_t, SETUP + SETTINGS_MAP_AT) = state == SLOT_STARTED ? GREF(int32_t, NET_TIME) : -1;

    /* In a full room the last guest and this console exchange slots on the rematch. */
    if (c->room.count > MP_DISC_SLOTS) {
        uint8_t packet[sizeof id + MP_SETTINGS_WIDE];
        uint8_t* wide = packet + sizeof id;
        uint8_t* clients = wide + MP_WIDE_ROWS * WIDE_CLIENTS_AT;
        size_t size = 0;

        openrac_net_put_i32(packet, &size, id);
        mp_wide_settings_clear(wide);

        /* Fill the disc's slots first, then the companion rows. */
        for (int slot = 0; slot < MP_DISC_SLOTS; slot++) {
            settings[SETTINGS_CLIENTS + slot] = (uint8_t)slot;
        }

        /* Each companion row names the client whose player can be accepted there. */
        for (int slot = MP_DISC_SLOTS; slot < c->room.count; slot++) {
            clients[slot - MP_DISC_SLOTS] = (uint8_t)slot;
        }

        /* The slow guest still owns slot one in the replay of the first match. */
        if (serial == FIRST_SETTINGS) {
            settings[SETTINGS_CLIENTS + 1] = (uint8_t)(c->room.count - 1);
            clients[c->room.count - 1 - MP_DISC_SLOTS] = 1;
        }

        arrive(c, c->room.host, RELAY_WIDE_SETTINGS, packet, sizeof packet);
    }

    object_from(c, c->room.host, 0, OBJECT_GAME_SETTINGS, serial, settings);
    mp_client_deliver(c);
    const int row = mp_objects_find(objects, id);

    CHECK(row >= 0);

    /* The game's settings callback normally installs this pointer. */
    GREF(gaddr, NET_SETTINGS) = GADDR(host->data(host->user, row, OBJECT_GAME_SETTINGS));
}

/* Sends one remote player's record from the console that holds the slot. */
static void publish_player(struct mp_client* c, int client, int slot, int serial) {
    uint8_t player[PLAYER_DATA_BYTES] = {0};

    player[PLAYER_SLOT] = (uint8_t)slot;
    object_from(c, c->room.member[client].session, client, OBJECT_PLAYER_DATA, serial, player);
    mp_client_deliver(c);
}

/* Delivers a single release. The server forgets all players on the settings release. */
static void release_from(struct mp_client* c, int client, int serial) {
    uint8_t packet[sizeof(int32_t)];
    size_t size = 0;

    openrac_net_put_i32(packet, &size, object_id(client, serial));
    arrive(c, c->room.member[client].session, RELAY_OBJECT_RELEASE, packet, size);
    mp_client_deliver(c);
}

/* Creates every player through its console's path and returns this console's own object id. */
static int32_t publish_players(struct mp_client* c, int serial) {
    const int before = game.created;
    int32_t local = 0;

    /* Each seat has one console in this room, including the rows beyond the disc's ten. */
    for (int slot = 0; slot < c->room.count; slot++) {
        const int client = c->slot_client[slot];

        CHECK(client < c->room.count);

        /* Only this console's player is created locally. All others arrive by relay. */
        if (client == mp_client_index(c)) {
            memset(G(BUFFER), 0, PLAYER_DATA_BYTES);
            GREF(int32_t, BUFFER + PLAYER_SLOT) = slot;
            CHECK(func_01EC93E8(WORD, 1, 0, 0, 0, 0, 0, BUFFER, 0, OBJECT_PLAYER_DATA) == 0);
            local = GREF(int32_t, WORD);
        } else {
            publish_player(c, client, slot, serial);
            CHECK(mp_objects_find(mp_net_objects(), object_id(client, serial)) >= 0);
        }
    }

    CHECK(game.created == before + c->room.count - 1);
    CHECK(mp_objects_find(mp_net_objects(), local) >= 0);

    return local;
}

/* Completes the game's asynchronous join before delivering any replay replies. */
static void join_objects(void) {
    game.joined = 0;
    connect_and_join();
    CHECK(func_01E9E798() == 0 && mp_dme_joined());
}

/* Plays through one map and returns to the same room, ahead of or behind the host. */
static struct mp_client* return_to_room(int players, int slow, int host_first) {
    struct mp_client* c = guest_enter();
    /* The last guest owned slot one. In a pair the host is the only remote player. */
    const int slot = slow ? 1 : 0;
    const int32_t old = object_id(slow, FIRST_PLAYER);

    /* The room already includes the host and this guest. */
    for (int i = c->room.count; i < players; i++) {
        c->room.member[i] =
            (struct mp_member){.session = c->room.host + i, .client = i, .typed = 1};
    }

    c->room.count = c->room.capacity = players;
    GREF(int32_t, NET_CONSOLE) = 1;
    rac4_mp_match_update();
    join_objects();
    publish_settings(c, FIRST_SETTINGS, SLOT_STARTED);
    rac4_mp_match_update();
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_PLAYING && session.level);

    /* The match counts as played once the level has loaded. */
    GREF(int32_t, CURRENT_LEVEL) = session.level;
    session.level = 0;
    in_level = 1;
    rac4_mp_match_update();
    publish_players(c, FIRST_PLAYER);
    CHECK(c->slot_client[slot] == slow && mp_objects_find(mp_net_objects(), old) >= 0);

    /* A slow return sees the host's release before leaving the old game. */
    if (host_first) {
        release_from(c, 0, FIRST_SETTINGS);
        CHECK(mp_objects_find(mp_net_objects(), old) < 0);
    }

    /* The game leaves its session while the server room stays open for PLAY AGAIN. */
    in_level = 0;
    GREF(int32_t, CURRENT_LEVEL) = 0;
    GREF(uint8_t, RAC4_LOBBY_DATA) = 1;
    CHECK(func_01E9E838(MP_CONNECTION) == 0);
    rac4_mp_match_update();
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_SETTINGS && rac4_mp_match_played(1));
    join_objects();

    /* A player's reply that beats the settings cannot use the old slot map. */
    publish_player(c, slow, slot, FIRST_PLAYER);
    CHECK(mp_objects_find(mp_net_objects(), old) < 0);

    /* A fast return gets a complete replay while the host is still on the old map. */
    if (!host_first) {
        publish_settings(c, FIRST_SETTINGS, SLOT_STARTED);
        publish_player(c, slow, slot, FIRST_PLAYER);
        rac4_mp_match_update();
        CHECK(rac4_mp_match_phase() == MATCH_SETTINGS && !session.level);
        CHECK(mp_objects_find(mp_net_objects(), old) >= 0);
    }

    return c;
}

/* Checks both orders of PLAY AGAIN and the host ending the match without a player's release. */
static void test_rematch(int players, int host_first) {
    /* Only the full room has a third console to act as a slow guest. */
    const int slow = players > MP_DISC_SLOTS ? players - 1 : 0;

    struct mp_client* c = return_to_room(players, slow, host_first);

    /* Releasing the settings alone must destroy both the replayed player and the settings. */
    if (!host_first) {
        const int before = game.destroyed;

        release_from(c, 0, FIRST_SETTINGS);
        CHECK(game.destroyed == before + 2);
        CHECK(mp_objects_find(mp_net_objects(), object_id(slow, FIRST_PLAYER)) < 0);
    }

    /* The settings callback clears the game's pointer until the next publication. */
    GREF(gaddr, NET_SETTINGS) = 0;
    CHECK(!mp_client_sender(c, c->room.member[slow].session).slots);
    publish_settings(c, NEXT_SETTINGS, SLOT_JOINED);
    rac4_mp_match_update();
    CHECK(rac4_mp_match_change(1, 0, 0, 1));
    publish_settings(c, NEXT_SETTINGS, SLOT_STARTED);
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_PLAYING);
    CHECK(c->slot_client[1] == 1 && c->slot_client[slow] == slow);

    /* A delayed old release cannot remove either of the new records. */
    const int32_t local = publish_players(c, NEXT_PLAYER);

    release_from(c, slow, FIRST_PLAYER);
    CHECK(mp_objects_find(mp_net_objects(), local) >= 0);
    CHECK(mp_objects_find(mp_net_objects(), object_id(slow, NEXT_PLAYER)) >= 0);
    CHECK(func_01E9E838(MP_CONNECTION) == 0);
    rac4_mp_match_leave();
    rac4_mp_close();
    mp_wide_open(0);
}

/* Checks that the elected host keeps the match until staging, even with the same settings id. */
static void test_rematch_host_left(void) {
    const int slow = MP_ROOM_MAX - 1;

    struct mp_client* c = return_to_room(MP_ROOM_MAX, slow, 0);
    const gaddr settings = GREF(gaddr, NET_SETTINGS);
    const int32_t player = object_id(slow, FIRST_PLAYER);

    /* Transferring the running match leaves other players in it. */
    c->events.departed(NULL, c->room.host, 0);
    c->room.host = c->session;
    c->events.host(NULL, 0, 1);
    mp_objects_send(mp_net_objects());
    CHECK(c->room.started && mp_objects_find(mp_net_objects(), player) >= 0);

    /* The game's host bit lets the new host stage the room without loading the old map. */
    GREF(uint8_t, NET_STATE + 0x250) = 1;
    rac4_mp_match_update();
    rac4_mp_match_update();
    mp_objects_send(mp_net_objects());
    CHECK(rac4_mp_match_phase() == MATCH_STAGING && !session.level);
    CHECK(!c->room.started && GREF(int32_t, settings + SETTINGS_MAP_AT) == -1);
    CHECK(!GREF(uint8_t, settings + SETTINGS_STATES));
    CHECK(mp_objects_find(mp_net_objects(), object_id(0, FIRST_SETTINGS)) >= 0);
    CHECK(mp_objects_find(mp_net_objects(), player) < 0);
    CHECK(func_01E9E838(MP_CONNECTION) == 0);
    rac4_mp_match_leave();
    rac4_mp_close();
    mp_wide_open(0);
}

/* A guest changes skin. The host takes the name and clan from this packet. */
static void test_wide_change(void) {
    uint8_t* s = G(SETUP);

    struct mp_client* c = guest_back(s);
    const int slots[] = {10, 16, 23};

    c->room.capacity = 24;
    mp_wide_open(24);
    change(s, 0, 0, SLOT_JOINED);
    change(s, 1, 0xFF, SLOT_JOINED);

    for (size_t i = 0; i < sizeof slots / sizeof slots[0]; i++) {
        const int slot = slots[i];

        GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, slot)) = 1;
        strcpy(G(mp_wide_at(WIDE_GS_NAMES, slot)), "Fifteen letters");
        strcpy(G(mp_wide_at(WIDE_GS_CLANS, slot)), "CLAN");
        rac4_mp_match_update();
        const size_t before = c->out_len;

        CHECK(rac4_mp_match_change(slot, 1, 5, 0));
        CHECK(c->out_len >= before + 0x20);
        const uint8_t* body = c->out + c->out_len - 0x20;

        CHECK(body[-1] == CHANNEL_SLOT_UPDATE && body[0] == slot);
        CHECK(!strcmp((const char*)body + 7, "Fifteen letters"));
        CHECK(!strcmp((const char*)body + 0x17, "CLAN"));
        GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, slot)) = 0xFF;
    }

    rac4_mp_match_leave();
    rac4_mp_close();
    mp_wide_open(0);
}

/* ---- Waiting for the map ---- */

/* Times on the simulated room clock, and the smallest room and first map used by the tests. */
enum {
    kSecondMs = 1000,
    kWaitMs = 10 * kSecondMs,
    kStepMs = 250,
    kGraceMs = 30 * kSecondMs,
    kOldWaitMs = 120 * kSecondMs,
    kLimitMs = 150 * kSecondMs,
    kPair = 2,
    kFirstMap = 41
};

/* Fields of the session, player record, hero and match (seen in game code: net_create_player,
 * hero_net_spawn_remote, net_player_record_spawn, match_update and level_main_loop). */
enum {
    kHostByte = NET_STATE + 0x250,
    kLocalMatch = NET_STATE + 0x25C,
    kBotCount = 0x0021DDA8,
    kRecordObject = 4,
    kRecordLocal = 8,
    kRecordPresent = 0xA,
    kRecordSpawned = 0xE,
    kRecordHeader = 0x10,
    kRecordNoted = 0x14,
    kNotedSpawn = 2,
    kLoadedMs = 0x1C,
    kHeroLink = 0x2F28,
    kMatchStart = MATCH_STATE + 4,
    kMatchPhase = MATCH_STATE + 8,
    kFrames = 0x0022218C
};

/* Five seconds before the room clock wraps. */
static const uint32_t kFirstMs = UINT32_MAX - 5 * kSecondMs;

/* Fills the fields used by the wait loop (seen in game code: net_create_player and
 * net_on_player_object_created). A remote record has no hero until the spawn callback runs. */
static gaddr load_player(int slot, uint32_t loaded) {
    const gaddr record = mp_wide_at(WIDE_NET_RECORDS, slot);
    const gaddr data = openrac_guest_static(PLAYER_DATA_BYTES);
    const int client = GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, slot));

    GREF(int32_t, record) = client;
    GREF(gaddr, record + kRecordObject) = data;
    GREF(int16_t, record + kRecordLocal) = client == GREF(int32_t, NET_CONSOLE);
    GREF(int16_t, record + kRecordPresent) = 1;
    GREF(int32_t, data + PLAYER_SLOT) = slot;
    GREF(uint32_t, data + kLoadedMs) = loaded;

    return record;
}

/* Links a hero to its record for mp_hero_live (seen in game code: hero_net_spawn_remote). */
static void put_hero(gaddr record) {
    const gaddr data = GREF(gaddr, record + kRecordObject);
    const int slot = GREF(int32_t, data + PLAYER_SLOT);
    const gaddr hero = openrac_guest_static(kHeroLink + sizeof(gaddr));

    CHECK(record == mp_wide_at(WIDE_NET_RECORDS, slot) && !mp_hero(slot));
    GREF(gaddr, hero + kHeroLink) = record;
    GREF(gaddr, mp_wide_at(WIDE_HERO_LIST, slot)) = hero;
}

/* Stands in for net_player_record_spawn. Only an unspawned remote record may get here. */
void func_0015EF00(gaddr record) {
    CHECK(!GREF(int16_t, record + kRecordLocal) && !GREF(int16_t, record + kRecordSpawned));
    put_hero(record);
    GREF(int16_t, record + kRecordSpawned) = 1;
}

/* Returns the two teams of the test match. */
int func_0053FAC8(void) {
    return kPair;
}

/* Records the recipients of match_send_state without running the map. */
void func_00540B40(int client) {
    /* The host broadcasts once, then sends to individual late consoles. */
    if (client == -1) {
        game.broadcasts++;
    } else {
        game.snapshots++;
        game.recipient = client;
    }
}

/* Loads an entered room through the normal countdown. */
static void load_map(struct mp_client* c, int players, int locals) {
    c->locals = locals;
    c->room.capacity = players;

    /* Give every console a seat. A second local player shares seat one. */
    for (int n = c->room.count; n < players - locals + 1; n++) {
        c->room.member[n] = (struct mp_member){.session = c->room.host + n, .client = n};
        c->room.count++;
    }

    GREF(int32_t, NET_CONSOLE) = 1;
    GREF(uint32_t, NET_TIME) = kFirstMs - kSecondMs;
    rac4_mp_match_update();
    join_objects();
    settings_fill(G(SETUP));
    GREF(gaddr, NET_SETTINGS) = SETUP;
    GREF(uint8_t, SETUP + SETTINGS_PLAYERS) = (uint8_t)players;
    GREF(uint32_t, SETUP + SETTINGS_MAP_AT) = GREF(uint32_t, NET_TIME);
    GREF(int32_t, SETUP + SETTINGS_START) = -1;

    /* Clear the records as a new session does, including the rows above ten. */
    for (int slot = 0; slot < mp_wide_slots(); slot++) {
        memset(G(mp_wide_at(WIDE_NET_RECORDS, slot)), 0, kRecordHeader);
        GREF(gaddr, mp_wide_at(WIDE_HERO_LIST, slot)) = 0;

        /* Free rows keep the sentinel from the settings. */
        if (slot < players) {
            /* A second player on the same console takes the last slot. */
            const int client = slot < c->room.count ? slot : 1;

            GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, slot)) = (uint8_t)client;
            c->slot_client[slot] = (uint8_t)client;
        }
    }

    GREF(uint8_t, SETUP + SETTINGS_STATES) = SLOT_STARTED;
    rac4_mp_match_update();
    rac4_mp_match_update();
    CHECK(
        rac4_mp_match_phase() == MATCH_PLAYING && session.level == rac4_mp_level(kFirstMap, locals)
    );
    in_level = 1;
    GREF(int32_t, CURRENT_LEVEL) = session.level;
    GREF(int32_t, GAME_MODE) = MODE_ASSEMBLE;
    /* match_state_init leaves the clock unset until play (seen in game code). */
    GREF(int32_t, kMatchStart) = -1;
    GREF(int32_t, kMatchPhase) = 0;
    GREF(int32_t, kFrames) = 0;
    session.quits = 0;
    game.broadcasts = 0;
    game.snapshots = 0;
    GREF(uint32_t, NET_TIME) = kFirstMs;
    rac4_mp_match_update();
    CHECK(GREF(int32_t, SETUP + SETTINGS_START) == -1);
}

/* Opens a new link for the first guest, who can take over from slot zero. */
static struct mp_client* begin_wait(int players, int locals) {
    struct mp_client* client = guest_enter();

    load_map(client, players, locals);

    return client;
}

/* Releases the simulated session before the next map. */
static void end_wait(void) {
    in_level = 0;
    GREF(int32_t, CHANGE_PENDING) = 0;
    GREF(int32_t, CURRENT_LEVEL) = 0;
    GREF(int32_t, GAME_MODE) = MODE_PLAY;
    rac4_mp_match_leave();
    rac4_mp_close();
    mp_wide_open(0);
}

/* Opens a room with only the host seated and a second console still waiting for a slot. */
static struct mp_client* stage_host(int mode, int teams, int capacity) {
    const struct mp_match_player player = {.team = 0};
    struct mp_advert advert =
        {.mode = mode, .level = kFirstMap, .players = 1, .capacity = capacity, .name = "Solo"};
    in_level = 0;
    GREF(int32_t, CURRENT_LEVEL) = 0;
    GREF(gaddr, NET_SETTINGS) = 0;
    CHECK(rac4_mp_open("server.example", "Host", 1));
    struct mp_client* client = rac4_mp_client();
    client->phase = MP_READY;
    rac4_mp_match_rules(mode, advert.rules);
    advert.rules[RULE_TEAMS] = (uint8_t)teams;
    CHECK(rac4_mp_match_create(&advert, &player));
    enter(client, 1);
    client->room.capacity = capacity;
    mp_wide_open(capacity);
    rac4_mp_match_update();

    /* The server knows the other console before it asks for a slot. */
    uint8_t* setup = G(SETUP);

    settings_fill(setup);
    setup[SETTINGS_MODE] = (uint8_t)mode;
    setup[SETTINGS_PLAYERS] = 1;
    setup[SETTINGS_TEAMS] = (uint8_t)player.team;
    change(setup, 0, mp_client_index(client), SLOT_JOINED);
    change(setup, 1, UINT8_MAX, SLOT_JOINED);
    GREF(gaddr, NET_SETTINGS) = SETUP;
    GREF(int32_t, NET_CONSOLE) = mp_client_index(client);
    GREF(uint8_t, kHostByte) = 1;
    GREF(uint32_t, NET_TIME) = kFirstMs;
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_STAGING);

    return client;
}

/* Checks that every guest slot needs READY, including the second player on a split screen. */
static void test_guest_ready(void) {
    struct mp_client* client = stage_host(MODE_CAPTURE_THE_FLAG, 1, MP_ROOM_MAX);
    const int guest = client->room.member[0].client;
    const int last = mp_wide_slots() - 1;

    /* A guest's second slot can be beyond the disc's ten. */
    change(G(SETUP), 1, guest, SLOT_READY);
    GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, last)) = (uint8_t)guest;
    GREF(uint8_t, mp_wide_at(WIDE_GS_STATES, last)) = SLOT_JOINED;
    GREF(uint8_t, SETUP + SETTINGS_PLAYERS) = kPair + 1;
    CHECK(!rac4_mp_match_start());
    GREF(uint8_t, mp_wide_at(WIDE_GS_STATES, last)) = SLOT_READY;
    CHECK(rac4_mp_match_can_start());

    /* Another guest can be waiting for the server to assign a seat. */
    client->pending = client->room;
    CHECK(!rac4_mp_match_start());
    client->pending = (struct mp_room){0};
    client->room.host = client->room.member[0].session;
    CHECK(!rac4_mp_match_start());
    end_wait();
}

/* Checks that a seated host can start alone and the map clock runs with one hero. */
static void test_solo_start(int mode, int teams, int capacity) {
    struct mp_client* client = stage_host(mode, teams, capacity);
    uint8_t* setup = G(SETUP);

    CHECK(!rac4_mp_match_start());

    /* The guest leaves without taking a slot. The host still needs its own. */
    remove_member(&client->room, client->room.member[0].session);
    setup[SETTINGS_CLIENTS] = UINT8_MAX;
    CHECK(!rac4_mp_match_can_start());
    setup[SETTINGS_CLIENTS] = (uint8_t)mp_client_index(client);
    CHECK(rac4_mp_match_can_start() && rac4_mp_match_start() && client->room.started);
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_STARTING && !rac4_mp_match_can_start());
    GREF(uint32_t, NET_TIME) = GREF(uint32_t, SETUP + SETTINGS_MAP_AT);
    rac4_mp_match_update();
    CHECK(rac4_mp_match_phase() == MATCH_PLAYING && setup[kStartingPlayers] == 1);
    CHECK(session.level == kFirstMap && setup[SETTINGS_MODE] == mode);

    /* No guest load report is due. */
    in_level = 1;
    GREF(int32_t, CURRENT_LEVEL) = session.level;
    GREF(int32_t, GAME_MODE) = MODE_ASSEMBLE;
    GREF(int32_t, kMatchStart) = -1;
    memset(G(mp_wide_at(WIDE_NET_RECORDS, 0)), 0, kRecordHeader);
    GREF(gaddr, mp_wide_at(WIDE_HERO_LIST, 0)) = 0;
    put_hero(load_player(0, GREF(uint32_t, NET_TIME)));
    rac4_mp_match_update();
    CHECK(setup[SETTINGS_STATES] == SLOT_LOADED);
    GREF(int32_t, GAME_MODE) = MODE_PLAY;
    rac4_mp_match_update();
    CHECK(GREF(uint32_t, kMatchStart) == GREF(uint32_t, NET_TIME));
    CHECK(GREF(int32_t, kMatchPhase) == 1 && !GREF(int32_t, NET_ALONE));
    end_wait();
}

/* Runs the local loop at the slowest rate that counts every millisecond. */
static void run_loop(int64_t from_ms, int duration_ms) {
    rac4_mp_match_update_at(from_ms);

    /* Include the last partial step so a test can stop one millisecond before a limit. */
    for (int elapsed = kStepMs; elapsed < duration_ms; elapsed += kStepMs) {
        rac4_mp_match_update_at(from_ms + elapsed);
    }

    rac4_mp_match_update_at(from_ms + duration_ms);
}

/* Finishes the map shutdown and checks the one-shot trouble in place of results or a rematch. */
static void check_return(struct mp_client* client, int trouble) {
    const int left = session.left;

    CHECK(session.level == 0 && !client->room.in && client->phase == MP_READY);
    CHECK(rac4_mp_client() == client && !client->first);
    in_level = 0;
    GREF(int32_t, CURRENT_LEVEL) = 0;
    GREF(int32_t, CHANGE_PENDING) = 0;
    CHECK(!rac4_mp_match_played(0));
    rac4_mp_match_update();
    CHECK(session.left == left + 1 && !GREF(gaddr, NET_SETTINGS) && !mp_dme_joined());
    CHECK(rac4_mp_match_phase() == MATCH_NONE && !rac4_mp_match_played(0));
    CHECK(rac4_mp_match_trouble() == trouble && rac4_mp_match_trouble() == TROUBLE_NONE);
}

/* Checks that a stall counts for one step and an elected host leaves without a settings release. */
static void test_stalled_start(void) {
    struct mp_client* client = begin_wait(MP_ROOM_MAX, 1);
    const int64_t wake = kLimitMs + kLimitMs;

    put_hero(load_player(1, kFirstMs));
    GREF(uint8_t, SETUP + SETTINGS_STATES) = SLOT_LOADED;
    rac4_mp_match_update_at(0);
    GREF(uint32_t, NET_TIME) += wake;
    run_loop(wake, kGraceMs - kStepMs - 1);
    CHECK(!session.quits && client->room.in);

    /* A change of host cannot reset the wait. Only the leave packet should reach the server. */
    client->room.host = client->session;
    GREF(uint8_t, kHostByte) = 1;
    client->out_len = 0;
    const int before = notes;

    rac4_mp_match_update_at(wake + kGraceMs - kStepMs);
    rac4_mp_match_update();
    CHECK(session.quits == 1 && strstr(note, "match running"));
    CHECK(GREF(gaddr, NET_SETTINGS) == SETUP);
    check_return(client, TROUBLE_START);
    CHECK(notes == before + 1);
    reader sent = {client->out, client->out_len};

    /* The frame holds two bytes, the party packet and its opcode. */
    CHECK(openrac_net_read_i32(&sent) == 2);
    CHECK(openrac_net_read_u8(&sent) == PACKET_PARTY);
    CHECK(openrac_net_read_u8(&sent) == PARTY_LEAVE && !sent.n);
    end_wait();
}

/* Checks that an elapsed host deadline with state 7 counts across a room clock wrap. */
static void test_start_deadline(void) {
    struct mp_client* client = begin_wait(kPair, 1);

    load_player(1, kFirstMs);
    GREF(uint32_t, SETUP + SETTINGS_START) = kFirstMs + kWaitMs;
    GREF(uint32_t, NET_TIME) = kFirstMs + kWaitMs;
    run_loop(0, kGraceMs - 1);
    CHECK(client->room.in && !session.quits);
    rac4_mp_match_update_at(kGraceMs);
    CHECK(session.quits == 1);
    check_return(client, TROUBLE_START);
    end_wait();
}

/* Checks that entering play on the last update still wins over the timer. */
static void test_start_on_limit(void) {
    struct mp_client* client = begin_wait(kPair, 1);

    put_hero(load_player(1, kFirstMs));
    GREF(uint8_t, SETUP + SETTINGS_STATES) = SLOT_LOADED;
    run_loop(0, kGraceMs - 1);
    GREF(int32_t, GAME_MODE) = MODE_PLAY;
    run_loop(kGraceMs, kLimitMs);
    CHECK(client->room.in && !session.quits);
    end_wait();
}

/* Checks that play mode with a running clock but no local hero still has a deadline. */
static void test_missing_hero(void) {
    struct mp_client* client = begin_wait(kPair, 1);

    GREF(int32_t, kFrames) = 1;
    GREF(int32_t, GAME_MODE) = MODE_PLAY;
    GREF(uint32_t, kMatchStart) = kFirstMs;
    GREF(int32_t, kMatchPhase) = 1;
    run_loop(0, kGraceMs - 1);
    CHECK(client->room.in && !session.quits);
    rac4_mp_match_update_at(kGraceMs);
    CHECK(session.quits == 1);
    check_return(client, TROUBLE_START);
    end_wait();
}

/* Checks that a local release alone leaves room for an older server's full wait. */
static void test_old_server_wait(void) {
    struct mp_client* client = begin_wait(kPair, 1);

    put_hero(load_player(1, kFirstMs));
    client->room.started = 1;
    run_loop(0, kOldWaitMs);
    CHECK(GREF(uint8_t, SETUP + SETTINGS_STATES) == SLOT_LOADED);
    CHECK(client->room.in && !session.quits);
    GREF(int32_t, GAME_MODE) = MODE_PLAY;
    run_loop(kOldWaitMs, kSecondMs);

    /* Once playing, a death or spectating can leave this slot without a hero indefinitely. */
    GREF(gaddr, mp_wide_at(WIDE_HERO_LIST, 1)) = 0;
    run_loop(kOldWaitMs + kSecondMs, kLimitMs);
    CHECK(client->room.in && !session.quits);
    end_wait();
}

/* Checks the last resort even if no player record appeared and the server never sent a start. */
static void test_no_start(void) {
    struct mp_client* client = begin_wait(kPair, 1);

    /* Network service during the load cannot spend the player's time. */
    run_loop(0, kLimitMs);
    CHECK(client->room.in && !session.quits);
    GREF(int32_t, kFrames) = 1;
    run_loop(kLimitMs, kLimitMs - 1);
    CHECK(client->room.in && !session.quits);
    rac4_mp_match_update_at(kLimitMs + kLimitMs);
    CHECK(session.quits == 1 && strstr(note, "no start"));
    check_return(client, TROUBLE_START);
    end_wait();
}

/* Checks that removal during loading waits for the first safe update and keeps the kick reason. */
static void test_removed_loading(void) {
    struct mp_client* client = begin_wait(kPair, 1);
    const uint8_t kicked[] = {PARTY_KICKED};

    GREF(int32_t, GAME_MODE) = MODE_LOADING;
    on_frame(client, PACKET_PARTY, (reader){kicked, sizeof kicked});
    rac4_mp_match_update();
    CHECK(!client->room.in && !session.quits && session.level == kFirstMap);
    CHECK(rac4_mp_match_trouble() == TROUBLE_NONE);
    GREF(int32_t, GAME_MODE) = MODE_ASSEMBLE;
    rac4_mp_match_update();
    CHECK(!session.quits);
    load_player(1, kFirstMs);
    rac4_mp_match_update();
    CHECK(session.quits == 1 && strstr(note, "kicked"));
    check_return(client, TROUBLE_KICKED);
    end_wait();
}

/* Checks immediate exit on room loss and a fresh join over the same connection. */
static void test_retry_start(void) {
    const struct mp_match_player player = {0};
    struct mp_client* client = begin_wait(kPair, 1);
    const uint8_t ended[] = {PARTY_END};

    put_hero(load_player(1, kFirstMs));
    on_frame(client, PACKET_PARTY, (reader){ended, sizeof ended});
    rac4_mp_match_update();
    CHECK(session.quits == 1 && strstr(note, "room ended"));
    check_return(client, TROUBLE_START);
    CHECK(rac4_mp_match_join("ABCD", &player));
    enter(client, 0);
    load_map(client, kPair, 1);
    put_hero(load_player(1, kFirstMs));
    GREF(uint8_t, SETUP + SETTINGS_STATES) = SLOT_LOADED;
    rac4_mp_match_update_at(0);
    GREF(int32_t, GAME_MODE) = MODE_PLAY;
    run_loop(1, kLimitMs);
    CHECK(client->room.in && !session.quits && mp_dme_joined());
    CHECK(rac4_mp_match_phase() == MATCH_PLAYING && GREF(uint32_t, kMatchStart) == kFirstMs);
    CHECK(rac4_mp_match_trouble() == TROUBLE_NONE);
    end_wait();
}

/* Checks that an integrity refusal ends the wait and keeps the server's reason. */
static void test_integrity_refusal(void) {
    struct mp_client* client = begin_wait(kPair, 1);
    const uint8_t refused[] = {ERROR_GAME_DATA};

    load_player(1, kFirstMs);
    on_frame(client, PACKET_ERROR, (reader){refused, sizeof refused});
    rac4_mp_match_update();
    CHECK(session.quits == 1);
    check_return(client, TROUBLE_START);
    CHECK(rac4_mp_match_reason() == ERROR_GAME_DATA);
    end_wait();
}

/* Checks that a missing room ends a loaded map even when the refusal code is zero. */
static void test_room_gone(void) {
    struct mp_client* client = begin_wait(kPair, 1);
    const uint8_t refused[] = {ERROR_PARTY_NOT_FOUND};

    load_player(1, kFirstMs);
    GREF(int32_t, CHANGE_PENDING) = 1;
    on_frame(client, PACKET_ERROR, (reader){refused, sizeof refused});
    rac4_mp_match_update();
    CHECK(!session.quits && client->room.in);
    GREF(int32_t, CHANGE_PENDING) = 0;
    rac4_mp_match_update();
    CHECK(session.quits == 1 && strstr(note, "server refused"));
    check_return(client, TROUBLE_START);
    end_wait();
}

/* Checks that losing the settings still requests level zero without reading a missing slot. */
static void test_no_settings(void) {
    struct mp_client* client = begin_wait(kPair, 1);
    const uint8_t ended[] = {PARTY_END};

    GREF(gaddr, NET_SETTINGS) = 0;
    GREF(int32_t, kFrames) = 1;
    on_frame(client, PACKET_PARTY, (reader){ended, sizeof ended});
    rac4_mp_match_update();
    CHECK(!session.quits && session.level == 0);
    check_return(client, TROUBLE_START);
    end_wait();
}

/* Checks that a reconnect pauses recovery while the server holds the seat. */
static void test_start_reconnect(void) {
    struct mp_client* client = begin_wait(kPair, 1);

    put_hero(load_player(1, kFirstMs));
    GREF(uint32_t, SETUP + SETTINGS_START) = kFirstMs;
    client->resume.until = kLimitMs;
    run_loop(0, kLimitMs);
    CHECK(client->room.in && !session.quits);
    client->resume.until = 0;
    rac4_mp_match_update_at(kLimitMs + 1);
    CHECK(client->room.in && !session.quits);
    end_wait();
}

/* Checks that a split screen never loses its seat to the local timer. */
static void test_start_split(void) {
    struct mp_client* client = begin_wait(MP_DISC_SLOTS, MP_LOCAL_MAX);

    GREF(int32_t, kFrames) = 1;
    run_loop(0, kLimitMs);
    CHECK(client->room.in && !session.quits);
    end_wait();
}

/* Checks that the timer belongs only to an online match between players. */
static void test_start_other_modes(void) {
    struct mp_client* client = begin_wait(kPair, 1);
    const gaddr bots = openrac_guest_static(sizeof(int32_t));

    GREF(int32_t, kFrames) = 1;
    GREF(int32_t, NET_ALONE) = 1;
    run_loop(0, kLimitMs);
    GREF(int32_t, NET_ALONE) = 0;
    GREF(int32_t, kLocalMatch) = 1;
    run_loop(0, kLimitMs);
    GREF(int32_t, kLocalMatch) = 0;
    client->room.campaign = 1;
    run_loop(0, kLimitMs);
    client->room.campaign = 0;
    GREF(gaddr, kBotCount) = bots;
    GREF(int32_t, bots) = 1;
    run_loop(0, kLimitMs);
    GREF(gaddr, kBotCount) = 0;
    CHECK(client->room.in && !session.quits);
    end_wait();
}

/* Checks that a silent host in slot zero cannot block a guest or undo the start during the fade. */
static void test_silent_host(int players) {
    struct mp_client* c = begin_wait(players, 1);
    put_hero(load_player(1, kFirstMs));
    rac4_mp_match_update();
    GREF(uint32_t, NET_TIME) += kWaitMs - 1;
    rac4_mp_match_update();
    CHECK(GREF(uint8_t, SETUP + SETTINGS_STATES) == SLOT_STARTED);
    CHECK(GREF(int32_t, SETUP + SETTINGS_START) == -1);

    /* Losing the link and asking for the seat again does not give the host another wait. */
    c->resume.until = 1;
    GREF(uint32_t, NET_TIME)++;
    rac4_mp_match_update();
    CHECK(GREF(uint8_t, SETUP + SETTINGS_STATES) == SLOT_LOADED);
    c->resume.until = 0;
    GREF(uint8_t, SETUP + SETTINGS_STATES) = SLOT_STARTED;
    GREF(int32_t, SETUP + SETTINGS_START) = -1;
    rac4_mp_match_update();
    CHECK(GREF(uint8_t, SETUP + SETTINGS_STATES) == SLOT_LOADED);
    CHECK(GREF(uint32_t, SETUP + SETTINGS_START) == kFirstMs + kWaitMs);
    end_wait();
}

/* Checks that a reconnect during the local spawn still leaves the wait bounded. */
static void test_unpublished_player(void) {
    struct mp_client* c = begin_wait(kPair, 1);
    const gaddr record = load_player(1, kFirstMs);

    /* The local flags survived the failed attempt to create the object. */
    GREF(gaddr, record + kRecordObject) = 0;
    c->resume.until = 1;
    rac4_mp_match_update();
    GREF(uint32_t, NET_TIME) += kWaitMs;
    rac4_mp_match_update();
    CHECK(GREF(uint8_t, SETUP + SETTINGS_STATES) == SLOT_LOADED);
    c->resume.until = 0;
    end_wait();
}

/* Checks that a host outside slot zero starts on the last report, including the wide rows. */
static void test_last_report(int players) {
    struct mp_client* c = begin_wait(players, 1);
    const int last = players - 1;

    c->room.host = c->session;
    GREF(uint8_t, kHostByte) = 1;
    GREF(uint8_t, SETUP + SETTINGS_CLIENTS) = UINT8_MAX;
    GREF(uint8_t, SETUP + SETTINGS_PLAYERS)--;

    /* The other guests have reported, except for the last slot. */
    for (int slot = 1; slot < players; slot++) {
        put_hero(load_player(slot, kFirstMs));
        GREF(uint8_t, mp_wide_at(WIDE_GS_STATES, slot)) = SLOT_LOADED;
    }

    GREF(uint8_t, mp_wide_at(WIDE_GS_STATES, last)) = SLOT_READY;
    rac4_mp_match_update();
    CHECK(GREF(uint8_t, SETUP + SETTINGS_STATES) == SLOT_STARTED);
    CHECK(GREF(uint32_t, SETUP + SETTINGS_START) == kFirstMs + kWaitMs);
    GREF(uint8_t, mp_wide_at(WIDE_GS_STATES, last)) = SLOT_LOADED;
    rac4_mp_match_update();
    CHECK(GREF(uint8_t, SETUP + SETTINGS_STATES) == SLOT_LOADED);
    CHECK(GREF(uint32_t, SETUP + SETTINGS_START) == kFirstMs);
    end_wait();
}

/* Checks that a lost report cannot delay a host which finished after the deadline. */
static void test_lost_report(void) {
    struct mp_client* c = begin_wait(kPair, 1);

    /* The host owns the first slot and the remote player has already loaded. */
    c->room.host = c->session;
    GREF(uint8_t, kHostByte) = 1;
    GREF(uint8_t, SETUP + SETTINGS_CLIENTS) = 1;
    GREF(uint8_t, SETUP + SETTINGS_CLIENTS + 1) = 0;
    GREF(uint8_t, SETUP + SETTINGS_STATES + 1) = SLOT_READY;
    put_hero(load_player(1, kFirstMs));
    GREF(uint32_t, NET_TIME) += kWaitMs + kSecondMs;
    put_hero(load_player(0, GREF(uint32_t, NET_TIME)));
    rac4_mp_match_update();
    rac4_mp_match_before_update();
    CHECK(GREF(uint8_t, SETUP + SETTINGS_STATES) == SLOT_LOADED);
    CHECK(GREF(uint32_t, SETUP + SETTINGS_START) == kFirstMs + kWaitMs);
    end_wait();
}

/* Checks that the host keeps the first console's time when it leaves and others stay stuck. */
static void test_slow_host(void) {
    struct mp_client* c = begin_wait(MP_ROOM_MAX, MP_LOCAL_MAX);
    const int last = MP_ROOM_MAX - 1;

    c->room.host = c->session;
    GREF(uint8_t, kHostByte) = 1;
    GREF(uint32_t, NET_TIME) += kSecondMs;
    put_hero(load_player(1, GREF(uint32_t, NET_TIME)));
    put_hero(load_player(last, GREF(uint32_t, NET_TIME)));
    load_player(0, kFirstMs);
    rac4_mp_match_update();
    CHECK(GREF(uint32_t, SETUP + SETTINGS_START) == kFirstMs + kWaitMs);

    /* A stale stamp from a previous map cannot start this one early. */
    GREF(uint8_t, SETUP + SETTINGS_CLIENTS) = UINT8_MAX;
    GREF(uint8_t, SETUP + SETTINGS_PLAYERS)--;
    load_player(last - 1, kFirstMs - kWaitMs);
    GREF(uint32_t, NET_TIME) = kFirstMs + kWaitMs - 1;
    rac4_mp_match_update();
    CHECK(GREF(uint8_t, SETUP + SETTINGS_STATES) == SLOT_STARTED);
    GREF(uint32_t, NET_TIME)++;
    rac4_mp_match_update();
    CHECK(GREF(uint8_t, SETUP + SETTINGS_STATES) == SLOT_LOADED);
    /* Older guests can still spawn the missing heroes while newer guests use the deadline. */
    rac4_mp_match_before_update();
    CHECK(GREF(uint8_t, SETUP + SETTINGS_STATES) == SLOT_STARTED);
    CHECK(GREF(uint32_t, SETUP + SETTINGS_START) == kFirstMs + kWaitMs);
    rac4_mp_match_update();
    CHECK(GREF(uint8_t, SETUP + SETTINGS_STATES) == SLOT_LOADED);
    GREF(int32_t, GAME_MODE) = MODE_PLAY;
    GREF(uint32_t, NET_TIME) += kSecondMs;
    rac4_mp_match_update();
    CHECK(GREF(uint32_t, kMatchStart) == kFirstMs + kWaitMs && game.broadcasts == 1);
    end_wait();
}

/* Checks that the host's deadline covers a guest missing the first player object. */
static void test_announced_start(void) {
    begin_wait(kPair, 1);
    GREF(uint32_t, NET_TIME) += kWaitMs + kSecondMs;
    put_hero(load_player(1, GREF(uint32_t, NET_TIME)));
    GREF(uint32_t, SETUP + SETTINGS_START) = kFirstMs + kWaitMs;
    rac4_mp_match_update();
    CHECK(GREF(uint8_t, SETUP + SETTINGS_STATES) == SLOT_LOADED);
    GREF(int32_t, GAME_MODE) = MODE_PLAY;
    rac4_mp_match_update();
    CHECK(GREF(uint32_t, kMatchStart) == kFirstMs + kWaitMs && !game.broadcasts);
    end_wait();
}

/* Checks that a late split screen takes its original slots once, even after a replay. */
static void test_late_players(void) {
    struct mp_client* c = begin_wait(MP_ROOM_MAX, 1);
    const int last = MP_ROOM_MAX - 1;
    const int other = last - 1;

    c->room.host = c->session;
    GREF(uint8_t, kHostByte) = 1;
    put_hero(load_player(1, kFirstMs));
    GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, last)) = (uint8_t)other;
    c->slot_client[last] = (uint8_t)other;
    GREF(uint32_t, SETUP + SETTINGS_START) = kFirstMs;
    GREF(uint8_t, SETUP + SETTINGS_STATES) = SLOT_LOADED;
    rac4_mp_match_update();
    GREF(int32_t, GAME_MODE) = MODE_PLAY;
    load_player(other, kFirstMs);
    load_player(last, kFirstMs);
    rac4_mp_match_update();
    CHECK(mp_hero_live(other) && mp_hero_live(last));
    rac4_mp_match_update();
    CHECK(game.snapshots == 1 && game.recipient == other);
    CHECK(game.broadcasts == 1);
    end_wait();
}

/* Checks that a load report passes the original text checks even with dirty stack space. */
static void test_load_report(void) {
    struct mp_client* c = begin_wait(kPair, 1);
    memset(G(BUFFER), UINT8_MAX, kSlotBytes);
    GREF(int32_t, BUFFER) = 1;
    GREF(uint8_t, BUFFER + kSlotState) = SLOT_LOADED;
    CHECK(!func_01E9E270(MP_RELIABLE, MP_CONNECTION, 0, CHANNEL_SLOT_UPDATE, kSlotBytes, BUFFER));
    const struct mp_sender from = mp_client_sender(c, c->session);
    const uint8_t* body = c->out + c->out_len - kSlotBytes;

    CHECK(body[0] == 1 && body[kSlotState] == SLOT_LOADED);
    CHECK(mp_message_valid(CHANNEL_SLOT_UPDATE, body, kSlotBytes, &from, NULL));
    end_wait();
}

/* The results a map leaves, as match_finish writes them. */
static void test_results(void) {
    const gaddr r = 0x001E0D78u;

    struct mp_results out;

    CHECK(rac4_mp_results(&out) == 0);
    GREF(int32_t, r) = 5;
    GREF(int32_t, r + 8) = MODE_CAPTURE_THE_FLAG;
    GREF(int32_t, r + 0x10) = 61000;
    GREF(int32_t, r + 0x1C) = 1;
    GREF(int32_t, r + 0x20) = -1;
    strcpy(G(r + 0x410), "Blue");
    strcpy(G(r + 0x410 + 7 * 16), "Red");
    GREF(int32_t, r + 0x500 + 4 * 7) = 1;
    GREF(int32_t, r + 0x7C0 + 4 * 7) = 30;
    GREF(int16_t, r + 0x6A4 + 2 * 7) = 12;
    GREF(int32_t, r + 0x838 + 4) = 3;
    CHECK(rac4_mp_results(&out) == 2 && out.teams && out.seconds == 61);
    CHECK(out.player[0].slot == 7 && out.player[0].won && out.player[0].kills == 12);
    CHECK(!out.player[1].won && out.team_score[1] == 3 && out.team_score[0] == 0);
    CHECK(out.team_score[2] == -1);

    /* Closing the room before GAME OVER must still leave the last player's row and local flag. */
    mp_wide_open(MP_ROOM_MAX);
    mp_wide_played();

    for (int i = 0; i < MP_ROOM_MAX; i++) {
        snprintf((char*)G(mp_wide_at(WIDE_RESULT_NAMES, i)), 16, "Row%02d", i);
        GREF(int32_t, mp_wide_at(WIDE_RESULT_TEAM_OF, i)) = i % 2;
        GREF(int32_t, mp_wide_at(WIDE_RESULT_SCORES, i)) = MP_ROOM_MAX - i;
        GREF(int32_t, mp_wide_at(WIDE_RESULT_LOCAL, i)) = i == MP_ROOM_MAX - 1;
    }

    mp_wide_open(0);
    CHECK(rac4_mp_results(&out) == MP_ROOM_MAX);
    CHECK(out.player[23].slot == 23 && out.player[23].local && out.player[23].won);
    CHECK(strcmp(out.player[23].name, "Row23") == 0);
}

/* ---- The game's functions with a player's number in four bits ---- */

int func_0015C6E8(int type);
int func_00511318(int category, int creator, int index);
gaddr func_0053C920(gaddr id, int kind, int due, int now);
int func_L00_00703320(int connection, int channel, int client, gaddr data);
int func_L00_007034B8(int connection, int channel, int client, gaddr data);
void func_L00_006EA9C8(gaddr hero, gaddr place, int a, signed char kick, int b);
#define HERO_17 0x00320000u
#define LINK_17 0x00330000u

static struct {
    int fired, pushed, original;
} narrow;

int func_0015C6E8__game(int type) {
    return (int)(GREF(uint32_t, NET_CONSOLE) << 28 | (unsigned)type << 24 | 5);
}

int func_00511318__game(int category, int creator, int index) {
    return (int)((unsigned)category << 24 | (unsigned)creator << 28 | (unsigned)index | 0xFFF000u);
}

gaddr func_0053C920__game(gaddr id, int kind, int due, int now) {
    (void)id, (void)due, (void)now;
    GREF(uint32_t, BUFFER) =
        0xFFFFC000u | (unsigned)(GREF(int32_t, NET_CONSOLE) & 15) << 10 | (unsigned)kind;
    return BUFFER;
}

int func_L00_00703320__game(int connection, int channel, int client, gaddr data) {
    (void)connection, (void)channel, (void)client, (void)data;
    return ++narrow.original;
}

int func_L00_007034B8__game(int connection, int channel, int client, gaddr data) {
    (void)connection, (void)channel, (void)client, (void)data;
    return ++narrow.original;
}

void func_L00_006EA9C8__game(gaddr hero, gaddr place, int a, signed char kick, int b) {
    uint8_t body[16] = {0};

    (void)place, (void)a, (void)b;
    body[13] = (uint8_t)(GREF(uint8_t, hero + HERO_SLOT) | (kick + 1) << 4);
    mp_push_whole(body);
    memcpy(G(BUFFER), body, sizeof body);
}

void func_005198B8__game(gaddr hero, gaddr place, int a) {
    (void)hero, (void)place, (void)a;
}

void func_00522928(gaddr hero, uint8_t weapon, int target, int16_t aim, uint8_t local, gaddr shot) {
    CHECK(hero == HERO_17 && weapon == 3 && target == 7 && aim == -2 && !local && shot == BUFFER);
    narrow.fired++;
}

void func_L00_006BD738(gaddr hero, gaddr shove) {
    CHECK(hero == HERO_17 && shove == BUFFER);
    narrow.pushed++;
}

int func_00512748(gaddr hero, int more);
gaddr func_0053CA80(void);

void rac4_front_link_opening(void) {}

int func_00505B20(void) {
    return 0;
}

int func_00512748__game(gaddr hero, int more) {
    (void)hero, (void)more;
    return 7; /* a colour */
}

gaddr func_0053CA80__game(void) {
    const gaddr event = GREF(gaddr, 0x00220D88u);

    CHECK(event != 0);
    GREF(gaddr, 0x00220D88u) = GREF(gaddr, event + 0x58);
    GREF(gaddr, event + 0x58) = GREF(gaddr, 0x00220D8Cu);
    GREF(gaddr, 0x00220D8Cu) = event;

    return event;
}

/* The event lookup compiled with native links, with the payload at the game's +0xC. */
typedef int32_t s32;
typedef uint32_t u32;
typedef uint8_t u8;

typedef struct GuberEvent {
    u32 header;
    s32 f4, owner_uid;
    u8 padC[0x49], f55, pad56[2];
    struct GuberEvent* next;
} GuberEvent;

static GuberEvent* D_00220D8C;
#include "../game/rac4-ntsc/hand/game_53C9F0.c"

static void test_teleports(void) {
    s32 pad = 123, other = 456;
    GuberEvent entries[24] = {0};

    for (s32 i = 0; i < 24; i++) {
        /* Even when a lower slot is waiting on this same pad and category. */
        CHECK(!func_0053C9F0(&pad, 0x100 + i, 0));
        entries[i].header = (32u << 4) | (i % 10);
        entries[i].owner_uid = pad;
        memcpy(entries[i].padC, &i, sizeof i);
        entries[i].next = D_00220D8C;
        D_00220D8C = &entries[i];
    }

    for (int i = 0; i < 24; i++) {
        CHECK(func_0053C9F0(&pad, 0x100 + i, 0) == &entries[i]);
        CHECK(!func_0053C9F0(&other, 0x100 + i, 0));
    }

    entries[10].f55 = 1;
    CHECK(func_0053C9F0(&pad, 0, 0) == &entries[20]);
    CHECK(func_0053C9F0(&pad, 0, 1) == &entries[10]);
    entries[20].header = 0;
    CHECK(!func_0053C9F0(&pad, 0x100 + 20, 0));
    D_00220D8C = NULL;
}

static void test_events(void) {
    const gaddr first = 0x00354260u;

    for (int width = 10; width <= 24; width += 14) {
        mp_wide_open(width);
        GREF(gaddr, 0x00220D88u) = first;
        GREF(gaddr, 0x00220D8Cu) = 0;

        for (unsigned i = 0; i < 256; i++) {
            const gaddr event = first + i * 0x5C;

            GREF(gaddr, event + 0x58) = i < 255 ? event + 0x5C : 0;
        }

        const unsigned records = width == 10 ? 256 : 768;

        for (unsigned i = 0; i < records; i++) {
            const gaddr event = func_0053CA80();

            CHECK(event && GREF(gaddr, 0x00220D8Cu) == event);
            GREF(unsigned, event + 8) = i;
        }

        CHECK(GREF(gaddr, 0x00220D88u) == 0);

        if (width == 24) {
            const gaddr refused = func_0053CA80();

            CHECK(refused && GREF(int, refused + 0x50) == -1);
            GREF(unsigned, refused + 8) = 999;
        }

        gaddr event = GREF(gaddr, 0x00220D8Cu);

        for (unsigned i = records; i; i--) {
            CHECK(event && GREF(unsigned, event + 8) == i - 1);
            event = GREF(gaddr, event + 0x58);
        }

        CHECK(!event);
        GREF(gaddr, 0x00220D8Cu) = 0;
    }

    mp_wide_open(0);
}

static void test_numbers(void) {
    GREF(int32_t, NET_CONSOLE) = 17;
    GREF(uint8_t, HERO_17 + HERO_SLOT) = 17;
    GREF(gaddr, HERO_17 + 0x2F28) = LINK_17;
    GREF(int32_t, LINK_17 + 4) = 1;

    /* Sixteen and fewer have the game's own. */
    mp_wide_open(16);
    CHECK(func_0015C6E8(2) == 0x12000005);
    CHECK(rac4_mp_wide_address(0x1D, WIDE_WHOLE) == 0x1D);
    func_0053C920(0, 2, 0, 0);
    CHECK(GREF(uint32_t, BUFFER) == (0xFFFFC000u | 1u << 10 | 2));

    mp_wide_open(24);
    GREF(gaddr, mp_wide_at(WIDE_HERO_LIST, 17)) = HERO_17;
    CHECK(func_0015C6E8(2) == 0x12800005);
    CHECK((uint32_t)func_00511318(7, 17, 3) == 0x17FFF003u);
    CHECK((uint32_t)func_00511318(7, 1, 3) == 0x177FF003u);
    CHECK(mp_uid_creator((uint32_t)func_00511318(7, -1, 3), 24) == MP_NOBODY);

    for (int who = 1; who < 24; who += 16) {
        GREF(int32_t, NET_CONSOLE) = who;

        const uint32_t head = GREF(uint32_t, func_0053C920(0, 2, 0, 0));

        CHECK((head & 0xFFFF8000u) == 0xFFFF8000u && (head & 15) == 2);
        CHECK(rac4_mp_wide_address(head, WIDE_SEEN) == head);
        CHECK(rac4_mp_wide_address(head >> 10 & 15, WIDE_EVENT_SENDER) == (unsigned)who);
    }

    /* The sender's fifth bit is also bit zero of the event duration. Preserve the
     * expiration computed by 006EBFE8 across creation and the relay's sender stamp. */
    for (unsigned who = 0; who < 24; who++) {
        for (unsigned delay = 0; delay <= 3; delay++) {
            const uint32_t tick = delay ? 100 : 0;

            GREF(uint32_t, BUFFER) = (delay << 14) | 0x3F3u;
            GREF(uint32_t, BUFFER + 4) = tick;

            for (int pass = 0; pass < 2; pass++) {
                mp_event_sender(G(BUFFER), (int)who);
                const uint32_t head = GREF(uint32_t, BUFFER);

                CHECK((head & 0x3FF) == 0x3F3 && (head >> 10 & 31) == who);
                CHECK(GREF(uint32_t, BUFFER + 4) + (head >> 14) == tick + delay);
            }
        }
    }

    rac4_mp_wide_address(0x12800005, WIDE_SEEN);
    CHECK(rac4_mp_wide_address(1, WIDE_CREATOR) == 17);
    rac4_mp_wide_address(23, WIDE_SEEN);
    CHECK(rac4_mp_wide_address(7, WIDE_WHOLE) == 23);

    /* A shot and a push of slot 17. */
    memset(G(BUFFER), 0, 0x28);
    GREF(int16_t, BUFFER) = -2;
    GREF(uint8_t, BUFFER + 2) = 17;
    GREF(uint8_t, BUFFER + 3) = 3;
    GREF(int32_t, BUFFER + 8) = 7;
    CHECK(func_L00_00703320(0, 0, 0, BUFFER) == 0x28 && narrow.fired == 1);
    GREF(int32_t, LINK_17 + 4) = 0;
    CHECK(func_L00_00703320(0, 0, 0, BUFFER) == 0x28 && narrow.fired == 1);
    GREF(int32_t, LINK_17 + 4) = 1;
    func_L00_006EA9C8(HERO_17, 0, 0, 2, 0);
    CHECK(mp_push_slot(G(BUFFER), 24) == 17 && GREF(uint8_t, BUFFER + 13) >> 4 == 3);
    CHECK(func_L00_007034B8(0, 0, 0, BUFFER) == 0x10 && narrow.pushed == 1 && !narrow.original);
    GREF(uint8_t, BUFFER + 13) = GREF(uint8_t, BUFFER + 15) = 4;
    CHECK(func_L00_007034B8(0, 0, 0, BUFFER) == 1 && narrow.pushed == 1);
    mp_wide_open(0);
}

/* ---- Joining and leaving a room of 24 ---- */

int func_00160068(int connection, int channel, int client, gaddr request);
void func_0015C2D8(gaddr event);
#define RULES 0x00340000u
#define REQUEST 0x00341000u
static int changes, original_calls, banned;

int func_00160068__game(int connection, int channel, int client, gaddr request) {
    (void)connection, (void)channel, (void)client, (void)request;
    original_calls++;
    return 0x58;
}

void func_0015C2D8__game(gaddr event) {
    (void)event;
    original_calls++;
}

unsigned long long func_0012E370(void) {
    return 5;
}

unsigned long long func_0012FEB0(unsigned long long cycles, unsigned long long by) {
    CHECK(cycles == 5 && by == 0x24000);
    return 1000;
}

void func_0015B960(void) {
    changes++;
}

int func_0015F2F8__game(int mode, int teams, int wanted, int slot) {
    CHECK(mode == MODE_DEATHMATCH && (!teams || wanted >= 0));
    return teams ? wanted : slot;
}

int func_0015F368(int account) {
    return account == banned;
}

static int joins(int client, int players, int party, int keep) {
    memset(G(REQUEST), 0, 0x58);
    GREF(int32_t, REQUEST) = players;
    GREF(int32_t, REQUEST + 4) = 1000 + client;
    GREF(int32_t, REQUEST + 8) = party;
    GREF(int32_t, REQUEST + 0x0C) = keep;
    GREF(int32_t, REQUEST + 0x18) = 50;
    GREF(uint8_t, REQUEST + 0x2C) = 4;
    strcpy(G(REQUEST + 0x30), "Joiner");
    memset(G(REQUEST + 0x40), 'x', 16); /* no end */
    strcpy(G(REQUEST + 0x50), "CLAN");
    CHECK(func_00160068(0, CHANNEL_ROOM_JOIN_REQUEST, client, REQUEST) == 0x58);

    for (int i = 0; i < 24; i++) {
        if (GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, i)) == client) {
            return i;
        }
    }

    return -1;
}

static void leaves(int client) {
    GREF(int32_t, REQUEST) = 1;
    GREF(int32_t, REQUEST + 8) = client;
    func_0015C2D8(REQUEST);
}

int func_0015F2F8(int mode, int teams, int wanted, int slot);

/* Checks that each automatic assignment fills a smallest team, in picker order on ties. */
static void test_team_balance(int mode, int width, int colours) {
    GREF(gaddr, NET_SETTINGS) = SETUP;
    mp_wide_open(width);

    /* Ignore old colours in seats without clients. */
    for (int i = 0; i < width; i++) {
        GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, i)) = 0xFF;
        GREF(uint8_t, mp_wide_at(WIDE_GS_TEAMS, i)) = 0;
    }

    /* From an empty room each round adds one player per colour. */
    for (int i = 0; i < width; i++) {
        const int team = func_0015F2F8(mode, colours != 0, -1, i);

        /* In solo play each slot is a team of its own. */
        CHECK(team == (colours ? i % colours : i));
        GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, i)) = (uint8_t)i;
        GREF(uint8_t, mp_wide_at(WIDE_GS_TEAMS, i)) = (uint8_t)team;
    }
}

/* Counts queued kills before the host's scores replace them. */
static int kills_counted, scores_taken;

void func_00543338(void) {
    kills_counted++;

    if (mp_wide_slots() == 24) {
        GREF(int16_t, mp_wide_at(WIDE_SCORE_KILLS, 23))++;
    }
}

/* Checks that only a result or a live score update flushes the kill queue. */
void func_L00_006F7E18__game(gaddr message) {
    const int kind = GREF(uint8_t, message + MATCH_STATE_KIND);

    /* The four-byte tag distinguishes a live update from a clock broadcast. */
    CHECK(kills_counted == (kind == MATCH_FINAL || (kind == 1 && !memcmp(G(message), "R4LS", 4))));
    scores_taken++;
}

/* Checks that the host's extra scores wait for the same hero as the clock and first ten scores. */
static void test_live_packet(void) {
    struct mp_client* c = begin_wait(MP_ROOM_MAX, 1);
    const int last = MP_ROOM_MAX - 1;
    uint8_t rows[1 + MP_WIDE_ROWS * MP_MATCH_WIDE_ROW] = {MP_ROOM_MAX};
    /* The relay puts the class and channel before the message. */
    const size_t packet_size = MATCH_STATE_BYTES + 2;
    const gaddr first_score = mp_wide_at(WIDE_SCORE_KILLS, 1);
    const gaddr last_score = mp_wide_at(WIDE_SCORE_KILLS, last);

    kills_counted = 0;
    scores_taken = 0;

    /* A clock broadcast is already waiting when the host sends the late console its scores. */
    memset(G(BUFFER), 0, MATCH_STATE_BYTES);
    GREF(uint8_t, BUFFER + MATCH_STATE_KIND) = 1;
    arrive(c, c->room.host, RELAY_WIDE_MATCH, rows, sizeof rows);
    message_from(c, c->room.host, CHANNEL_MATCH_STATE, MATCH_STATE_BYTES);
    GREF(int16_t, first_score) = 1;
    GREF(int16_t, last_score) = last;
    CHECK(!func_01E9E270(
        MP_RELIABLE, MP_CONNECTION, 0, CHANNEL_MATCH_STATE, MATCH_STATE_BYTES, BUFFER
    ));
    CHECK(mp_wide_match_write(rows + 1, sizeof rows - 1, MP_ROOM_MAX) == sizeof rows - 1);
    arrive(c, c->room.host, RELAY_WIDE_MATCH, rows, sizeof rows);
    arrive(c, c->room.host, RELAY_ROOM_PACKET, c->out + c->out_len - packet_size, packet_size);
    GREF(int16_t, first_score) = 0;
    GREF(int16_t, last_score) = 0;
    mp_client_deliver(c);
    CHECK(!scores_taken && !kills_counted);

    /* Both messages can now reach the game, in order. */
    put_hero(load_player(0, kFirstMs));
    mp_client_deliver(c);
    CHECK(scores_taken == kPair && kills_counted == 1);
    CHECK(GREF(int16_t, first_score) == 1 && GREF(int16_t, last_score) == last);
    end_wait();
}

/* Checks that a map which loaded late takes its events only when its objects are set up and the noted
 * spawns are applied, all players' in their order, and that movement goes past them. */
static void test_late_events(void) {
    struct mp_client* c = begin_wait(MP_DISC_SLOTS, 1);
    const int32_t first = c->room.member[2].session, second = c->room.member[3].session;
    const gaddr record = load_player(2, kFirstMs);

    for (int kind = 0; kind < 7; kind++) {
        GREF(int32_t, 0x004B4998u + kind * 4) = 512;
    }

    GREF(gaddr, 0x00220D88u) = 0x00500000u;
    GREF(gaddr, 0x00500000u + 0x58u) = 0x00500100u;
    put_hero(record);
    put_hero(load_player(3, kFirstMs));

    /* The map has not set up its objects yet. The first player's movement comes after his event. */
    event_from(c, first, 0xF600000Du);
    event_from(c, second, 0xF600000Eu);
    message_from(c, first, CHANNEL_PLAYER_STATE_STREAM, 0x20);
    const int before = game.got;

    mp_client_deliver(c);
    CHECK(game.got == before + 1 && game.channel == CHANNEL_PLAYER_STATE_STREAM);

    /* It has now, but the first hero's spawn is only noted. */
    GREF(uint32_t, kFrames) += 2;
    GREF(uint32_t, record + kRecordNoted) = kNotedSpawn;
    mp_client_deliver(c);
    CHECK(game.got == before + 1);

    /* The spawn is applied: both events, the first player's first. */
    GREF(uint32_t, record + kRecordNoted) = 0;
    mp_client_deliver(c);
    CHECK(game.got == before + 3 && game.channel == CHANNEL_GUBER_EVENT && game.client == 3);

    /* From here on nothing waits. */
    event_from(c, first, 0xF600000Du);
    mp_client_deliver(c);
    CHECK(game.got == before + 4 && game.client == 2);
    end_wait();
}

static void test_last_scores(void) {
    kills_counted = scores_taken = 0;
    memset(G(REQUEST), 0, 0x10);
    GREF(uint8_t, REQUEST + 0xC) = 0x40;
    func_L00_006F7E18(REQUEST);
    GREF(uint8_t, REQUEST + 0xC) = 0x82;
    func_L00_006F7E18(REQUEST);
    CHECK(scores_taken == 2);
}

/* Counts occupied seats except the incoming slot and honours a player's own choice. */
static void test_team_of_slot(void) {
    GREF(gaddr, NET_SETTINGS) = 0;
    CHECK(func_0015F2F8(MODE_DEATHMATCH, 1, -1, 0) == 0);
    GREF(gaddr, NET_SETTINGS) = SETUP;
    mp_wide_open(24);

    for (int i = 0; i < 24; i++) {
        GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, i)) = i < 3 ? (uint8_t)i : 0xFF;
        GREF(uint8_t, mp_wide_at(WIDE_GS_TEAMS, i)) = i == 1;
    }

    /* Conquest has two sides. In Deathmatch the next player can start a third. */
    CHECK(func_0015F2F8(MODE_CONQUEST, 1, -1, 3) == 1);
    CHECK(func_0015F2F8(MODE_DEATHMATCH, 1, -1, 3) == 2);
    mp_wide_open(MP_DISC_SLOTS);
    CHECK(func_0015F2F8(MODE_DEATHMATCH, 1, -1, 3) == 1);
    CHECK(func_0015F2F8(MODE_DEATHMATCH, 1, -1, 2) == 0);
    mp_wide_open(MP_ROOM_MAX);
    CHECK(func_0015F2F8(MODE_DEATHMATCH, 1, 5, 3) == 5);
    CHECK(func_0015F2F8(MODE_DEATHMATCH, 0, -1, 17) == 17);
}

/* What the game's C does with a slot where ten entries are not ten players. */
static void test_slots_that_are_no_rows(void) {
    mp_wide_open(MP_ROOM_MAX);

    for (uint32_t slot = 0; slot < MP_ROOM_MAX; slot++) {
        CHECK(rac4_mp_wide_address(slot, WIDE_START_TURN) == slot % 8);
        CHECK(rac4_mp_wide_address(slot, WIDE_OWN_SLOT) == slot % MP_DISC_SLOTS);
        CHECK(rac4_mp_wide_address(slot, WIDE_SAVED_PAD) == 0);
    }

    mp_wide_open(0);
    CHECK(rac4_mp_wide_address(9, WIDE_START_TURN) == 9);
    CHECK(rac4_mp_wide_address(9, WIDE_OWN_SLOT) == 9);
    CHECK(rac4_mp_wide_address(9, WIDE_SAVED_PAD) == 9);
}

/* The grounds an aim lay on are fifteen a player, and the shields come right behind the ten players' in the game. */
static void test_a_players_grounds_and_shields(void) {
    mp_wide_open(MP_ROOM_MAX);

    const gaddr grounds = mp_wide_at(WIDE_SHOT_NORMALS, 0),
                shields = mp_wide_at(WIDE_HERO_SHIELDS, 0);

    CHECK(grounds + MP_DISC_SLOTS * 0xF0u == shields);
    CHECK(rac4_mp_wide_address(grounds + 9 * 0xF0u, WIDE_SHOT_NORMALS) == grounds + 9 * 0xF0u);

    for (int slot = MP_DISC_SLOTS; slot < MP_ROOM_MAX; slot++) {
        const gaddr last =
            rac4_mp_wide_address(grounds + (gaddr)slot * 0xF0u + 0xE0u, WIDE_SHOT_NORMALS);

        CHECK(last == mp_wide_at(WIDE_SHOT_NORMALS, slot) + 0xE0u);
        CHECK(last < shields || last >= shields + MP_DISC_SLOTS * 16u);
    }

    mp_wide_open(0);
}

static void test_points(void) {
    enum {
        HERO = 0x00350000
    };

    GREF(gaddr, 0x0021DFF0u) = RULES;
    GREF(int32_t, 0x0021EDD4u) = 1;
    GREF(int32_t, HERO + 0x2F10) = 17;
    mp_wide_open(10);
    GREF(uint8_t, RULES + 0x32) = 1;
    CHECK(func_00512748(HERO, 0) == 7);
    mp_wide_open(24);
    CHECK(func_00512748(HERO, 0) == 17);
    GREF(uint8_t, RULES + 0x32) = 0;
    CHECK(func_00512748(HERO, 0) == 7);
}

static void test_room(void) {
    GREF(gaddr, NET_SETTINGS) = SETUP;
    settings_fill(G(SETUP));
    GREF(uint8_t, SETUP + SETTINGS_MODE) = MODE_DEATHMATCH;
    GREF(gaddr, 0x0021DFF0u) = RULES;
    GREF(int32_t, 0x0021DBC0u) = MODE_DEATHMATCH;
    GREF(uint8_t, NET_STATE + 0x250) = 1;
    GREF(int32_t, NET_STATE + 0x24) = 24;
    mp_wide_open(10);
    joins(1, 1, -1, 0);
    leaves(1);
    CHECK(original_calls == 2);

    mp_wide_open(24);

    for (int i = 0; i < 24; i++) {
        GREF(int32_t, mp_wide_at(WIDE_NET_CONSOLES, i)) = i;
        GREF(uint8_t, NET_STATE + 0x6C9 + i) = (uint8_t)i;
    }

    GREF(int32_t, NET_STATE + 0x1C) = 24;
    CHECK(joins(1, 1, -1, 0) == 1); /* there already */

    for (int i = 2; i < 22; i++) {
        CHECK(joins(i, 1, -1, 0) == i);
    }

    CHECK(GREF(uint8_t, mp_wide_at(WIDE_GS_TEAMS, 17)) == 17);
    CHECK(!strcmp(G(mp_wide_at(WIDE_GS_NAMES, 17)), "Joiner"));
    CHECK(!strcmp(G(mp_wide_at(WIDE_GS_CLANS, 17)), "CLAN"));
    CHECK(GREF(int32_t, mp_wide_at(WIDE_GS_ACCOUNTS, 17)) == 1017);
    CHECK(GREF(float, mp_wide_at(WIDE_GS_RANKS, 17)) == 50);
    CHECK(GREF(uint8_t, SETUP + SETTINGS_PLAYERS) == 22);

    /* A place kept for a party is no stranger's, and its own player's. */
    banned = 1022;
    CHECK(joins(22, 1, 77, 1) == -1);
    banned = 0;
    CHECK(joins(22, 1, 77, 1) == 22 && GREF(int32_t, NET_STATE + 0x3C) == 1);
    CHECK(joins(23, 1, -1, 0) == -1 && joins(23, 1, 77, 0) == 23);
    CHECK(GREF(int32_t, NET_STATE + 0x3C) == 0);

    /* Two at one console: the second's name had no end. */
    leaves(23), leaves(12);
    CHECK(GREF(int32_t, NET_STATE + 0x1C) == 22);
    GREF(int32_t, mp_wide_at(WIDE_NET_CONSOLES, 22)) = 23;
    GREF(int32_t, NET_STATE + 0x1C) = 23;
    CHECK(joins(23, 2, -1, 0) == 12 && GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, 23)) == 23);
    CHECK(strlen(G(mp_wide_at(WIDE_GS_NAMES, 23))) == 15);
    CHECK(GREF(float, mp_wide_at(WIDE_GS_RANKS, 23)) == 0);

    /* In a match a leaver's name stays for the results. */
    GREF(uint8_t, mp_wide_at(WIDE_GS_STATES, 0)) = SLOT_STARTED;
    leaves(17);
    CHECK(GREF(uint8_t, mp_wide_at(WIDE_NET_SAVED, 17)) == 1);
    CHECK(!strcmp(G(mp_wide_at(WIDE_NET_SAVED_NAMES, 17)), "Joiner"));
    CHECK(GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, 17)) == 0xFF);
    CHECK(joins(17, 1, -1, 0) == -1); /* started */
    CHECK(changes > 0);
    GREF(gaddr, NET_SETTINGS) = 0;
    mp_wide_open(0);
}

/* The rows past ten: the game's addresses go to the port's rows, and the scores over the network. */
static void test_wide(void) {
    static uint8_t rows[1 + MP_MATCH_WIDE_ROW * MP_WIDE_ROWS], state[2 + MATCH_STATE_BYTES];
    struct mp_client* c;

    GREF(gaddr, NET_SETTINGS) = SETUP;
    mp_wide_open(8);
    CHECK(mp_wide_slots() == 10 && rac4_mp_wide_bound(10) == 10 && rac4_mp_wide_bound(9) == 9);
    CHECK(rac4_mp_wide_address(BUFFER, WIDE_TEAM_COUNTS) == BUFFER);
    CHECK(rac4_mp_wide_address(40, WIDE_TEAM_BYTES) == 40);
    CHECK(rac4_mp_wide_address(BUFFER, WIDE_TEAM_SEEN) == BUFFER);
    CHECK(rac4_mp_wide_address(SETUP + SETTINGS_TEAMS + 12, WIDE_GS_TEAMS) == SETUP + 0x106);
    mp_wide_open(24);
    CHECK(mp_wide_slots() == 24 && rac4_mp_wide_bound(10) == 24 && rac4_mp_wide_bound(9) == 23);

    for (int t = 0; t < WIDE_COLOR_BEAM; t++) {
        const gaddr first = mp_wide_at(t, 0), size = mp_wide_at(t, 1) - first;

        for (int i = 0; i < MP_ROOM_MAX; i++) {
            const gaddr at = mp_wide_at(t, i) + size - 1;

            CHECK(rac4_mp_wide_address(first + (gaddr)i * size + size - 1, t) == at);
            CHECK(rac4_mp_wide_address(at, t) == at);
            CHECK(i < 10 ? at < 0x01000000u || at > 0x01F00000u : at >= 0x01000000u);
        }

        CHECK(rac4_mp_wide_address(first + 24 * size, t) == first + 24 * size);
        CHECK(rac4_mp_wide_address(first - 1, t) == first - 1);
    }

    /* 00498DE8 inserts a player into the sorted pointer list immediately after the
     * ten HUD rows. Insert each one first, moving the older rows across the split. */
    const gaddr scores = 0x002F3414u, order = 0x002F348Cu;

    for (unsigned i = 0; i < 24; i++) {
        const gaddr row = rac4_mp_wide_address(scores + 12 * i, WIDE_HUD_ROWS);

        if (i >= 10) {
            CHECK(GREF(int32_t, row) == -1);
        }

        GREF(unsigned, row) = i;
        GREF(unsigned, row + 8) = 100 + i;

        for (unsigned j = i; j; j--) {
            GREF(gaddr, rac4_mp_wide_address(order + j * 4, WIDE_HUD_ORDER)) =
                GREF(gaddr, rac4_mp_wide_address(order + (j - 1) * 4, WIDE_HUD_ORDER));
        }

        GREF(gaddr, order) = row;
    }

    for (unsigned i = 0; i < 24; i++) {
        const gaddr row = GREF(gaddr, mp_wide_at(WIDE_HUD_ORDER, i));

        CHECK(GREF(unsigned, row) == 23 - i && GREF(unsigned, row + 8) == 123 - i);
    }

    CHECK(!GREF(gaddr, order + 40));
    CHECK(rac4_mp_wide_address(0xC4, WIDE_HUD_RESET) == 0xC4);
    CHECK(GREF(int32_t, mp_wide_at(WIDE_HUD_ROWS, 23)) == -1);
    CHECK(!GREF(gaddr, mp_wide_at(WIDE_HUD_ORDER, 10)));

    /* 00542168 and 00418CE8 both use a local array indexed by the hero's team. */
    const gaddr counts = rac4_mp_wide_address(BUFFER, WIDE_TEAM_COUNTS);
    const gaddr seen = rac4_mp_wide_address(BUFFER, WIDE_TEAM_SEEN);

    CHECK(counts != BUFFER && seen != BUFFER && rac4_mp_wide_address(40, WIDE_TEAM_BYTES) == 96);
    memset(G(counts), 0, rac4_mp_wide_address(40, WIDE_TEAM_BYTES));
    memset(G(seen), 1, rac4_mp_wide_bound(10));

    for (int i = 0; i < 24; i++) {
        CHECK(!GREF(int32_t, counts + i * 4) && GREF(uint8_t, seen + i));
    }

    /* 0061E808 clears all ten team columns. At 14 players the elapsed-time column would
     * overwrite the pointer to the map's teams, then the score mode and spawn pointer. */
    for (int t = WIDE_SCORE_TEAM_POINTS; t <= WIDE_SCORE_TEAM_FLAGS; t++) {
        const gaddr first = mp_wide_at(t, 0), size = mp_wide_at(t, 1) - first;

        for (int i = 10; i < 24; i++) {
            memset(G(rac4_mp_wide_address(first + (gaddr)i * size, t)), i, size);
        }
    }

    CHECK(WIDE_SCORE_TEAM_FLAGS - WIDE_SCORE_TEAM_POINTS == 9);

    for (int i = 10; i < 24; i++) {
        const gaddr address = MATCH_STATE + 0x624u + (gaddr)i * 4;

        CHECK(
            GREF(uint32_t, rac4_mp_wide_address(address, WIDE_SCORE_TEAM_TIME))
            == 0x01010101u * (uint32_t)i
        );
        CHECK(GREF(uint32_t, address) == 0);
    }

    /* Queue a whole room of deaths twice before the next match tick. The node timers
     * start immediately after record 19. */
    for (unsigned i = 0; i < 48; i++) {
        const gaddr address = rac4_mp_wide_address(0x00354EA0u + 24 * i, WIDE_KILL_PAIRS);

        memset(G(address), (int)i + 1, 24);
    }

    CHECK(GREF(uint32_t, 0x00355080u) == 0);

    for (unsigned i = 0; i < 48; i++) {
        const gaddr address = mp_wide_at(WIDE_KILL_PAIRS, i / 2) + 24 * (i % 2);

        CHECK(GREF(uint8_t, address) == i + 1 && GREF(uint8_t, address + 23) == i + 1);
    }

    /* A full team, then a second finish at the same width. The list's count and score
     * start where the last four members would have been. */
    const gaddr team = mp_wide_at(WIDE_RESULT_TEAMS, 0) + 23 * 100;
    const gaddr count = mp_wide_at(WIDE_RESULT_TEAMS, 23) + 0x50;

    GREF(int, count) = 24;

    for (unsigned i = 0; i < 24; i++) {
        GREF(unsigned, rac4_mp_wide_address(team + 4 * i, WIDE_MEMBERS)) = i;
    }

    for (unsigned i = 0; i < 24; i++) {
        CHECK(GREF(unsigned, rac4_mp_wide_address(team + 4 * i, WIDE_MEMBERS)) == i);
    }

    CHECK(GREF(int, count) == 24);
    GREF(int, mp_wide_at(WIDE_RESULT_LEFT, 16)) = 1;
    GREF(int16_t, mp_wide_at(WIDE_RESULT_LAST_1, 23)) = 9;
    mp_wide_open(24);
    CHECK(GREF(int, count) == 24);
    CHECK(rac4_mp_wide_address(MATCH_RESULTS, WIDE_CLEAR_RESULTS) == MATCH_RESULTS);
    CHECK(!GREF(int, count) && !GREF(int, mp_wide_at(WIDE_RESULT_LEFT, 16)));
    CHECK(!GREF(int16_t, mp_wide_at(WIDE_RESULT_LAST_1, 23)));
    CHECK(GREF(uint8_t, mp_wide_at(WIDE_KILL_PAIRS, 23)) == 47);

    /* A colour for everybody without teams: eleven are the disc's, then the ten again. */
    for (int t = WIDE_COLOR_BEAM; t < WIDE_TABLES; t++) {
        const gaddr first = mp_wide_at(t, 0), size = mp_wide_at(t, 1) - first;

        for (int seat = 0; seat < MP_ROOM_MAX; seat++) {
            const gaddr at = first + (gaddr)(seat > 10 ? (seat - 1) % 10 : seat) * size + size - 1;

            CHECK(rac4_mp_wide_address(first + (gaddr)seat * size + size - 1, t) == at);
        }
    }

    CHECK(rac4_mp_wide_address(9 << 11, WIDE_TINT) == 9 << 11);
    CHECK(rac4_mp_wide_address(10 << 11, WIDE_TINT) == 10 << 11);
    CHECK(rac4_mp_wide_address(23 << 11, WIDE_TINT) == 2 << 11);

    /* 006F5628 reads three consecutive bytes, 006F5670 a whole word. */
    for (unsigned seat = 0; seat < 24; seat++) {
        const unsigned color = seat > 10 ? (seat - 1) % 10 : seat;

        CHECK(rac4_mp_wide_address(seat, WIDE_COLOR_INDEX) == color);

        for (unsigned channel = 0; channel < 3; channel++) {
            CHECK(
                rac4_mp_wide_address(0x00398070u + 3 * seat + channel, WIDE_COLOR_HERO)
                == 0x00398070u + 3 * color + channel
            );
        }
    }

    /* No two options of slots past ten are one word. */
    CHECK(rac4_mp_wide_rowoff(36, 80) == 116);

    for (int a = 0; a < 3 * 3 * 14; a++) {
        static uint32_t words[3 * 3 * 14];

        words[a] = 0x00171E00u + 120u * (a % 3)
                   + rac4_mp_wide_rowoff(4u * (10 + a / 9), 40u * (a / 3 % 3));
        CHECK(words[a] >= 0x01000000u);

        for (int k = 0; k < a; k++) {
            CHECK(words[k] != words[a]);
        }
    }

    /* The columns are as the network has them. */
    CHECK(G(mp_wide_at(WIDE_GS_CLIENTS, 10)) == mp_wide_settings() + 14 * WIDE_CLIENTS_AT);
    CHECK(G(mp_wide_at(WIDE_GS_ACCOUNTS, 23)) == mp_wide_settings() + MP_SETTINGS_WIDE - 4);
    CHECK(GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, 23)) == 0xFF);

    /* A result: the scores of slot 23 are the last two bytes of each column of halves. */
    CHECK(rac4_mp_open("server.example", "Player", 1));
    c = rac4_mp_client();
    enter(c, 0);
    c->room.capacity = 24;
    game.joined = 0;
    connect_and_join();
    CHECK(func_01E9E798() == 0 && mp_dme_joined() && mp_wide_slots() == 24);
    rows[0] = 24;
    rows[sizeof rows - 2] = 9;
    state[0] = MP_CLASS_GAME;
    state[1] = CHANNEL_MATCH_STATE;
    state[2 + MATCH_STATE_KIND] = MATCH_FINAL;
    in_level = 1;
    GREF(int32_t, CURRENT_LEVEL) = 41;
    c->slot_client[0] = 0;
    game.got = 0;
    arrive(c, 100, RELAY_ROOM_PACKET, state, sizeof state);
    func_01E9E798();
    CHECK(game.got == 0); /* nothing without its rows */
    arrive(c, 100, RELAY_WIDE_MATCH, rows, sizeof rows - 1);
    arrive(c, 100, RELAY_ROOM_PACKET, state, sizeof state);
    func_01E9E798();
    CHECK(game.got == 0);
    arrive(c, 100, RELAY_WIDE_MATCH, rows, sizeof rows);
    arrive(c, 100, RELAY_ROOM_PACKET, state, sizeof state);
    func_01E9E798();
    CHECK(game.got == 1 && GREF(int16_t, mp_wide_at(WIDE_SCORE_LAST_2, 23)) == 9);
    CHECK(kills_counted == 1 && GREF(int16_t, mp_wide_at(WIDE_SCORE_KILLS, 23)) == 0);
    arrive(c, 100, RELAY_ROOM_PACKET, state, sizeof state);
    func_01E9E798();
    CHECK(game.got == 1); /* a second result needs its own rows */
    memset(rows, 0, sizeof rows);
    CHECK(
        mp_wide_match_write(rows, sizeof rows, 24) == sizeof rows - 1 && rows[sizeof rows - 3] == 9
    );

    /* A room of ten has no such rows, and the last ones are forgotten. */
    in_level = 0;
    rac4_mp_close();
    mp_wide_open(0);
    CHECK(mp_wide_slots() == 10 && !GREF(int16_t, mp_wide_at(WIDE_SCORE_LAST_2, 23)));
}

/* Runs the game-facing network tests against the in-memory transport. */
int main(void) {
    openrac_guest_base = calloc(1, openrac_guest_ram_size);
    CHECK(openrac_guest_base != NULL);
    test_shots();
    test_vehicle();
    test_hits_closed();
    test_closed();
    test_social_pump();
    set_up_library();
    CHECK(rac4_mp_open("server.example", "Player", 1));
    CHECK(!mp_dme_joined());
    game.gone = 0;
    test_guest();
    test_match();
    test_leave_staging();
    test_back_first();

    /* Exercise the two return orders with both forms of the settings. */
    for (int host_first = 0; host_first <= 1; host_first++) {
        test_rematch(2, host_first);
        test_rematch(MP_ROOM_MAX, host_first);
    }

    test_rematch_host_left();
    test_wide_change();
    test_results();
    test_wide();
    test_numbers();
    test_events();
    test_teleports();
    test_last_scores();
    test_team_of_slot();

    /* Conquest and Capture the Flag fill two sides, the others one colour per disc slot. */
    for (int width = MP_DISC_SLOTS + 1; width <= MP_ROOM_MAX; width++) {
        test_team_balance(MODE_CONQUEST, width, 2);
        test_team_balance(MODE_CAPTURE_THE_FLAG, width, 2);
        test_team_balance(MODE_KING_OF_THE_HILL, width, MP_DISC_SLOTS);
        test_team_balance(MODE_DEATHMATCH, width, MP_DISC_SLOTS);
        test_team_balance(MODE_DEATHMATCH, width, 0);
    }

    test_slots_that_are_no_rows();
    test_a_players_grounds_and_shields();
    test_points();
    test_room();
    test_guest_ready();
    test_solo_start(MODE_DEATHMATCH, 0, kPair);
    test_solo_start(MODE_DEATHMATCH, 1, MP_ROOM_MAX);
    test_solo_start(MODE_CONQUEST, 1, MP_DISC_SLOTS);
    test_solo_start(MODE_CAPTURE_THE_FLAG, 1, MP_ROOM_MAX);
    test_solo_start(MODE_KING_OF_THE_HILL, 0, MP_DISC_SLOTS);
    test_solo_start(MODE_KING_OF_THE_HILL, 1, MP_ROOM_MAX);
    test_solo_start(MODE_JUGGERNAUT, 0, kPair);
    test_silent_host(kPair);
    test_silent_host(MP_DISC_SLOTS);
    test_silent_host(MP_ROOM_MAX);
    test_unpublished_player();
    test_last_report(MP_DISC_SLOTS);
    test_last_report(MP_ROOM_MAX);
    test_lost_report();
    test_slow_host();
    test_announced_start();
    test_late_players();
    test_stalled_start();
    test_start_deadline();
    test_start_on_limit();
    test_missing_hero();
    test_old_server_wait();
    test_no_start();
    test_removed_loading();
    test_retry_start();
    test_integrity_refusal();
    test_room_gone();
    test_no_settings();
    test_start_reconnect();
    test_start_split();
    test_start_other_modes();
    test_load_report();
    test_live_packet();
    test_late_events();
    free(openrac_guest_base);
    printf("rac4_mp_net: ok\n");

    return 0;
}
