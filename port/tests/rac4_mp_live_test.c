/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * One console of Deadlocked's online play against a real OpenRAC game server, without the game:
 * rac4_mp_live_test host|join ADDRESS NAME PLAYERS SECONDS. The host makes a room and starts once PLAYERS
 * consoles are in it; then each sends 60 movement packets a second in whole and in parts, and a shot
 * every 10. tests/rac4_mp_live.py runs a server and several of these, and reads the lines:
 *
 *   room COUNT CLIENT | started | from CLIENT MOVES LAST SHOTS LATE_MS | end HOST DROPPED REPEATS COMPACT
 *
 * OPENRAC_LIVE_LEAVE is the second in which this console goes early, OPENRAC_LIVE_SLEEP the one in
 * which it stops for SLEEP_S, longer than the server waits for a silent link. OPENRAC_LIVE_TALK: this
 * console also chats and marks places (rac4_mp_live_talk.c). OPENRAC_LIVE_PADS: the room takes
 * controllers only. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include "mp_client.h"
#include "mp_objects.h"
#include "openrac/host_env.h"
#include "rac4_mp_live_talk.h"

#define FRAME_MS 16
#define SHOT_EVERY 10
#define SLEEP_S 35
#define RULE_TEAMS 0x22

/* rac4_mp_live_udp.cpp: the runtime's secure datagrams, without its sound. */
void live_udp_open(openrac_transport* link, int32_t session, const uint8_t* offer, size_t size);
void live_udp_close(void);
int live_udp_send(void* user, const uint8_t* body, size_t size);
size_t live_udp_receive(void* user, uint8_t* body, size_t capacity);

static struct mp_client client;
static struct mp_objects objects;
static uint8_t memory[MP_OBJECTS][GAME_SETTINGS_BYTES];
static struct mp_world world =
    {.heroes = 0xFFFFFF,
     .mobys = 500,
     .gubers = {10, 64, 40, 0, 16, 8, 4, 0},
     .events_free = 256,
     .kills_free = 30};

static struct {
    int ready, over, entered, host;
    int moves[MP_ROOM_MAX], last[MP_ROOM_MAX], shots[MP_ROOM_MAX];
    int64_t late[MP_ROOM_MAX];
} seen;

static int64_t wall_ms(void) {
    struct timespec t;

    timespec_get(&t, TIME_UTC);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void put_le32(uint8_t* p, uint32_t v) {
    for (int i = 0; i < 4; i++) {
        p[i] = (uint8_t)(v >> 8 * i);
    }
}

static uint32_t le32(const uint8_t* p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void on_ready(void* u) {
    (void)u;
    seen.ready = 1;
}

static void on_closed(void* u, int reason) {
    (void)u;
    printf("closed %d\n", reason);
    seen.over = 1;
}

static void on_refused(void* u, int reason) {
    (void)u;
    printf("refused %d\n", reason);
}

static void on_changed(void* u) {
    (void)u;
    printf("room %d %d\n", client.room.count, mp_client_index(&client));
}

static void on_left(void* u, int kicked) {
    (void)u;
    printf("left %d\n", kicked);
}

static void on_host(void* u, int before, int now) {
    (void)u;
    printf("host %d %d\n", before, now);
}

/* The sender's wall clock is in the packet: all consoles are on one computer. */
static void on_message(void* u, int from, int channel, const uint8_t* body, size_t size) {
    (void)u;

    if (from < 0 || from >= MP_ROOM_MAX) {
        return;
    }

    if (channel == CHANNEL_PLAYER_STATE_STREAM && size >= 0x20) {
        const int number = (int)le32(body);

        if (number <= seen.last[from]) {
            printf("backwards %d: %d after %d\n", from, number, seen.last[from]);
        }

        seen.last[from] = number;
        seen.moves[from]++;
        seen.late[from] += (uint32_t)wall_ms() - le32(body + 4);
    } else if (channel == CHANNEL_WEAPON_FIRE) {
        seen.shots[from]++;
    }
}

static void live_udp_setup(void* u, openrac_transport* link, const uint8_t* offer, size_t size) {
    (void)u;
    live_udp_open(link, client.session, offer, size);
}

static void on_object(void* u, int32_t session, int kind, openrac_net_reader body) {
    (void)u;
    mp_objects_receive(&objects, session, kind, body);
}

static uint8_t* memory_of(void* u, int row, int type) {
    (void)u, (void)type;
    return memory[row];
}

/* The rows of slots 10 to 23. */
static uint8_t* wide_of(void* u) {
    static uint8_t rows[MP_SETTINGS_WIDE];

    (void)u;
    return rows;
}

static void on_row(void* u, int row, const struct mp_object* o) {
    (void)u, (void)row, (void)o;
}

static void on_field(void* u, int row, const struct mp_object* o, int field) {
    (void)u, (void)row, (void)o, (void)field;
}

/* The server lets nothing of a match through before the host's settings name the map. */
static void seat_everybody(int players) {
    uint8_t* d = memory[mp_objects_create(&objects, OBJECT_GAME_SETTINGS)];

    for (int i = 0; i < MP_ROOM_MAX; i++) {
        const int rows = i < MP_DISC_SLOTS ? 1 : MP_ROOM_MAX - MP_DISC_SLOTS;
        uint8_t* w = wide_of(NULL) + i - MP_DISC_SLOTS;

        *(rows > 1 ? w + rows * WIDE_CLIENTS_AT : d + SETTINGS_CLIENTS + i) =
            (uint8_t)(i < players ? i : 0xFF);
        *(rows > 1 ? w + rows * WIDE_TEAMS_AT : d + SETTINGS_TEAMS + i) =
            (uint8_t)(i < players ? i & 1 : 0xFF);
        *(rows > 1 ? w + rows * WIDE_STATES_AT : d + SETTINGS_STATES + i) =
            (uint8_t)(i < players ? 7 : 0);
    }

    d[SETTINGS_PLAYERS] = (uint8_t)players;
    d[SETTINGS_MODE] = MODE_DEATHMATCH;
    d[SETTINGS_LEVEL] = 44;
    mp_objects_send_all(&objects, 0);
}

static const struct mp_world* world_of(void* u) {
    (void)u;
    return &world;
}

static int accept_rules(void* u, const char* key, const char* policy) {
    (void)u, (void)key, (void)policy;
    return 1;
}

static void wait_ms(int ms) {
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    const struct timespec pause = {ms / 1000, (ms % 1000) * 1000000L};
    nanosleep(&pause, NULL);
#endif
}

static void turn(void) {
    mp_client_pump(&client);
    mp_client_deliver(&client);
    mp_objects_send(&objects);
    wait_ms(FRAME_MS);
}

static void play(int number) {
    uint8_t body[64] = {0}, fire[0x28] = {0};

    put_le32(body, (uint32_t)number);
    put_le32(body + 4, (uint32_t)wall_ms());
    body[0x16] = (uint8_t)number;
    mp_client_send(&client, MP_REPLACED, -1, CHANNEL_PLAYER_STATE_STREAM, body, 0x20);

    if (number % SHOT_EVERY == 0) {
        fire[2] = (uint8_t)mp_client_index(&client);
        put_le32(fire + 4, (uint32_t)number);
        mp_client_send(&client, 0x40, -1, CHANNEL_WEAPON_FIRE, fire, sizeof fire);
    }
}

int main(int argc, char** argv) {
    const struct mp_events events = {
        .ready = on_ready,
        .closed = on_closed,
        .refused = on_refused,
        .entered = on_changed,
        .changed = on_changed,
        .left = on_left,
        .host = on_host,
        .message = on_message,
        .object = on_object,
        .world = world_of,
        .rules = accept_rules,
        .datagrams = {.setup = live_udp_setup, .send = live_udp_send, .receive = live_udp_receive}
    };
    struct mp_advert game =
        {.mode = MODE_DEATHMATCH,
         .level = 44,
         .players = 1,
         .capacity = MP_ROOM_LIMIT,
         .name = "Live"};

    if (argc != 6) {
        return 2;
    }

    /* The runner reads each status as it arrives. The Windows CRT rejects a
     * zero-size line buffer and has no line buffering for pipes. */
    setvbuf(stdout, NULL, _IONBF, 0);

    const int host = strcmp(argv[1], "host") == 0, players = atoi(argv[4]);
    const char* leave = openrac_env_string("OPENRAC_LIVE_LEAVE");
    const int64_t begun = wall_ms();
    int64_t until = begun + 30000, asked = 0, started = 0;
    int number = 0;
    const char* nap = openrac_env_string("OPENRAC_LIVE_SLEEP");
    const int talks = openrac_env_string("OPENRAC_LIVE_TALK") != NULL;
    const int pads = openrac_env_string("OPENRAC_LIVE_PADS") != NULL;

    mp_client_init(&client, &events);
    mp_objects_init(
        &objects,
        &client,
        &(struct mp_object_host){NULL, memory_of, wide_of, on_row, on_field, on_row}
    );

    if (talks) {
        /* A Deathmatch of teams: their lines and marks are for them alone. */
        game.rules[RULE_TEAMS] = 1;
        live_talk_open(&client);
    }

    if (!mp_client_open(&client, argv[2], argv[3], 1)) {
        return 1;
    }

    while (!seen.over && wall_ms() < until) {
        const int64_t now = wall_ms();

        turn();

        if (talks) {
            live_talk_turn(started ? now - started : -1);
        }

        if (!seen.ready) {
            continue;
        }

        if (!client.room.in && !client.entering && !started && now - asked > 1000) {
            asked = now;

            if (host && pads) {
                live_talk_create(&client, &game);
            } else if (host) {
                mp_client_create(&client, &game);
            } else if (client.game_count) {
                mp_client_join(&client, client.games[0].code);
            } else {
                mp_client_list(&client);
            }
        }

        if (client.room.in && host && !client.room.started && client.room.count >= players) {
            seat_everybody(players);
            mp_client_started(&client, 1);
        }

        if (client.room.in && !started && client.room.count >= players
            && mp_client_index(&client) >= 0) {
            uint8_t slots[MP_ROOM_MAX];

            for (int i = 0; i < MP_ROOM_MAX; i++) {
                slots[i] = (uint8_t)(i < players ? i : 0xFF);
            }

            mp_client_slots(&client, slots, MP_ROOM_MAX);
            started = now;
            until = now + 1000L * atoi(argv[5]) + 2000;
            printf("started generation %u\n", client.state.match.generation);
        }

        if (started && now < until - 2000) {
            play(++number);
        }

        if (started && nap && now - started > 1000L * atoi(nap)) {
            nap = NULL;
            wait_ms(SLEEP_S * 1000);
            until += SLEEP_S * 1000;
        }

        if (started && leave && now - started > 1000L * atoi(leave)) {
            mp_client_leave(&client);
            break;
        }
    }

    if (talks) {
        live_talk_report();
    }

    for (int i = 0; i < MP_ROOM_MAX; i++) {
        if (seen.moves[i]) {
            printf(
                "from %d %d %d %d %lld\n",
                i,
                seen.moves[i],
                seen.last[i],
                seen.shots[i],
                (long long)(seen.late[i] / seen.moves[i])
            );
        }
    }

    printf(
        "end %d %d %u %d %d\n",
        number,
        mp_client_host(&client),
        client.dropped,
        client.state.repeats,
        client.state.compact
    );

    for (int i = 0; i < 10; i++) {
        turn();
    }

    mp_client_close(&client);
    live_udp_close();
    return 0;
}
