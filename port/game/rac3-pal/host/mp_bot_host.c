/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The bots of this console's player (mp_bot.h): asks the server for a ticket for each bot that is
 * missing from the room, starts a copy of the game with it, and ends the copies when the room is no
 * longer this player's.
 *
 * Staggers starts and limits the number still loading their menus or logging in. */
#include <stdio.h>
#include <string.h>

#include "mp_bot.h"
#include "mp_bot_link.h"
#include "openrac/game_copy.h"
#include "openrac/host_env.h"

/* A ticket: 32 hexadecimal digits. */
#define TICKET 32

/* The wait between two requests, in milliseconds: after a ticket, with no answer, and after "no
 * place". The server takes one party request a second and drops the rest without a word. A bot costs
 * three: its ticket, then the host's new advert and list of successors. The list of people adds one
 * every ten seconds. */
#define NEXT_BOT_MS 3500
#define NO_ANSWER_MS 3000
#define NO_PLACE_MS 20000

/* Two outstanding loads let a slow login overlap the next start. Never queue a whole room. */
#define LOADING_MOST 2
/* Allow an unused two-minute ticket to expire and one more round of requests. */
#define FILL_WAIT_MS 150000
/* Check processes four times a second while all launch slots are occupied. */
#define CHECK_MS 250
/* A planning allowance per map and spare space for the player's own load, in bytes (assumed). */
#define COPY_BYTES (UINT64_C(512) * 1024 * 1024)
#define SPARE_BYTES (4 * COPY_BYTES)
/* The menu has not yet loaded the match. Budget a further 128 MiB per seated copy (assumed). */
#define MAP_BYTES (COPY_BYTES / 4)

/* The variables of a copy, and the null that ends their list. */
#define VARIABLES 7

static struct {
    int wanted;
    int watch;                 /* At 24 the host supplies the last pad. */
    int retried[MP_BOTS_MOST]; /* One fresh ticket after a failure before JOIN. */
    int64_t until_ms;          /* The deadline for progress while filling. */
    int joined;                /* The number last heard on the local pipes. */
    int finished;              /* A match or a timeout ends automatic starts. */
    enum mp_bot_skill skill;
    int limit;       /* What the server allows, 0 before it says anything. */
    int offered;     /* The same, kept after a room for the next one. */
    int32_t world;   /* The room the bots are for, 0 until this console is in it. */
    int64_t next_ms; /* When the next request may go. */
    int asked;       /* A request waits for its answer. */
    openrac_game_copy* copy[MP_BOTS_MOST];
} bots;

openrac_game_copy* mp_bots_copy(int number) {
    return bots.copy[number];
}

int mp_bots_run(void) {
    /* One is enough. */
    for (int i = 0; i < MP_BOTS_MOST; i++) {
        /* This place holds a bot. */
        if (bots.copy[i] != NULL) {
            return 1;
        }
    }

    return 0;
}

int mp_bots_possible(void) {
    return openrac_game_copy_possible();
}

int mp_bots_welcome(void) {
    return bots.limit > 0;
}

int mp_bots_offered(void) {
    return bots.offered;
}

void mp_bots_forget(void) {
    bots.offered = 0;
}

void mp_bots_want(int count, enum mp_bot_skill skill) {
    bots.watch = count == ROOM_MAX;
    /* Only the other seats take tickets. */
    bots.wanted = count > MP_BOTS_MOST ? MP_BOTS_MOST : count;

    /* A bad test count asks for nothing. */
    if (bots.wanted < 0) {
        bots.wanted = 0;
    }
    bots.skill = skill;
}

/* Takes the bots a test asks for, OPENRAC_RAC3_BOTS=COUNT,SKILL, in place of the menu's. */
static void read_test(void) {
    const char* const asked = openrac_env_string("OPENRAC_RAC3_BOTS");
    int count = 0, skill = MP_BOT_NORMAL;

    /* A text that makes no sense asks for nothing. */
    if (asked != NULL && sscanf(asked, "%d,%d", &count, &skill) >= 1 && skill >= 0
        && skill < MP_BOT_SKILLS) {
        mp_bots_want(count, (enum mp_bot_skill)skill);
    }
}

void mp_bots_limit(int most) {
    read_test();
    bots.limit = most > MP_BOTS_MOST ? MP_BOTS_MOST : most;
    bots.offered = bots.limit;
    /* A second offer on resume belongs to the same copies. */
    if (bots.world && room.in && bots.world == room.world) {
        bots.next_ms = 0;
        return;
    }

    bots.world = 0;
    bots.next_ms = 0;
    bots.asked = 0;
}

int mp_bots_watch(void) {
    return bots.watch && bots.limit == MP_BOTS_MOST && room.capacity == ROOM_MAX
           && mp_net_local_players() == 1;
}

int mp_bots_heavy(int count) {
    const unsigned threads = openrac_game_copy_threads();

    /* Leave a logical processor for the player. This is a warning, not a speed measurement. */
    return count > 0 && (!threads || (unsigned)count >= threads);
}

/* Returns how many copies the server and the host agree on. */
static int target(void) {
    return bots.wanted < bots.limit ? bots.wanted : bots.limit;
}

/* Counts only copies whose session is already in the host's room. */
static int joined_count(void) {
    int count = 0;

    /* The pipe and PARTY_INFO can arrive in either order. */
    for (int i = 0; i < MP_BOTS_MOST; i++) {
        const int32_t session = mp_bot_link_session(i);

        /* A copy on its way in still needs time to load. */
        if (session && mp_net_room_member(session)) {
            count++;
        }
    }

    return count;
}

int mp_bots_waiting(void) {
    /* No guest or finished match waits for copies. */
    if (bots.finished || !room.in || room.host != srv.session || target() <= joined_count()) {
        return 0;
    }

    /* A full room can have fewer bots than requested when people join. */
    if (room.capacity > 0 && rac3_room_count() >= room.capacity) {
        /* Wait for the last pipe announcement so that START uses the balanced teams. */
        for (int i = 0; i < MP_BOTS_MOST; i++) {
            /* This copy may have filled the last seat. */
            if (bots.copy[i] && !mp_bot_link_session(i)) {
                return 1;
            }
        }

        return 0;
    }

    return 1;
}

/* Releases an ended copy. A player keeps a seat taken from a bot that already joined. */
static void release_copy(int number) {
    openrac_game_copy_stop(bots.copy[number]);
    bots.copy[number] = NULL;

    /* Only a failed start gets a second ticket. */
    if (mp_bot_link_session(number) || bots.retried[number]) {
        bots.wanted--;
    } else {
        bots.retried[number] = 1;
        rac3_mp_log("[warning] rac3: bot %d failed before JOIN, retrying\n", number + 1);
    }

    mp_bot_link_closed(number);
}

/* Returns the first free number, or -1 while the room or the load queue is full. */
static int missing_bot(void) {
    int runs = 0, first = -1;

    /* A running process can still be loading its menu or waiting for admission. */
    for (int i = 0; i < MP_BOTS_MOST; i++) {
        /* A failed start and a player taking a bot's place have different retry rules. */
        if (bots.copy[i] && !openrac_game_copy_runs(bots.copy[i])) {
            release_copy(i);
        }

        /* Reuse a released number before allocating a new one. */
        if (bots.copy[i]) {
            runs++;
        } else if (first < 0) {
            first = i;
        }
    }

    /* Let slow loads finish before starting more. */
    if (runs >= target() || runs - joined_count() >= LOADING_MOST) {
        return -1;
    }

    return first;
}

/* Starts bot `number` with its ticket. Returns 0 when the system refuses. */
static int start_bot(int number, const char* ticket) {
    char order[64], server[300], profile[32], plain[64];
    const char* variables[VARIABLES] = {order, server, profile, "OPENRAC_NO_RENDER=1"};
    int count = 4;

    snprintf(order, sizeof order, "OPENRAC_RAC3_BOT=%s,%d,%d", ticket, bots.skill, number);
    snprintf(server, sizeof server, "OPENRAC_SERVER=%s:%d", srv.host, srv.port);
    snprintf(profile, sizeof profile, "OPENRAC_RAC3_PROFILE=Bot%d", number + 1);

    const char* const plain_server = openrac_env_string("OPENRAC_PLAIN_SERVER");

    /* A test's server without TLS is one for its bots too. */
    if (plain_server != NULL) {
        snprintf(plain, sizeof plain, "OPENRAC_PLAIN_SERVER=%.30s", plain_server);
        variables[count++] = plain;
    }

    /* A log of this game's messages wants those of its bots. */
    if (mp_net_log()) {
        variables[count++] = "OPENRAC_RAC3_NET_LOG=1";
    }

    variables[count] = NULL;
    bots.copy[number] = openrac_game_copy_start(variables);
    rac3_mp_log("[info] rac3: bot %d %s\n", number + 1, bots.copy[number] ? "starts" : "failed");

    return bots.copy[number] != NULL;
}

void mp_bots_ticket(const char* ticket) {
    const int64_t now = mp_net_host_ms();

    /* Only the answer to this console's own request starts anything. */
    if (!bots.asked) {
        return;
    }

    bots.asked = 0;
    const int number = missing_bot();

    /* Do not act on an answer left over from another room or after START. */
    if (!mp_bots_waiting() || room.world != bots.world || room.started) {
        return;
    }

    /* Recheck memory between starts. The first loads may have used more than expected. */
    const uint64_t available = openrac_game_copy_available();

    /* Unknown memory leaves the processor warning in effect. */
    const uint64_t reserve = SPARE_BYTES + COPY_BYTES + (uint64_t)joined_count() * MAP_BYTES;

    /* Existing copies can finish joining before START. */
    if (available && available < reserve) {
        bots.wanted = 0;

        /* Keep waiting for the copies already in flight. */
        for (int i = 0; i < MP_BOTS_MOST; i++) {
            bots.wanted += bots.copy[i] != NULL;
            bots.retried[i] = 1;
        }

        rac3_mp_log("[warning] rac3: stopped starting bots, low available memory\n");
        return;
    }

    /* The room is full, or the system starts nothing: both can change later. */
    if (strlen(ticket) != TICKET || number < 0 || !start_bot(number, ticket)) {
        bots.next_ms = now + NO_PLACE_MS;
        return;
    }

    bots.next_ms = now + NEXT_BOT_MS;
}

/* Ends every bot. */
static void stop_all(void) {
    /* A place without a copy is allowed. */
    for (int i = 0; i < MP_BOTS_MOST; i++) {
        openrac_game_copy_stop(bots.copy[i]);
        mp_bot_link_closed(i);
    }

    mp_bot_drive_host(0, bots.skill);
    const int offered = bots.offered;

    memset(&bots, 0, sizeof bots);
    bots.offered = offered;
}

/* Binds the offer to one hosted room and releases copies once that room is gone. */
static int host_room(int64_t now) {
    /* Bots are chosen for a room of one's own. One that this player takes over later gets none. */
    if (room.in && room.host != srv.session && !mp_resume_active()) {
        bots.wanted = 0;
        bots.watch = 0;
    }

    /* The limit is this player's for as long as the room is. */
    if (bots.limit == 0) {
        return 0;
    }

    /* The limit can come before the room does. */
    if (bots.world == 0 && room.in && room.host == srv.session) {
        bots.world = room.world;
        bots.until_ms = now + FILL_WAIT_MS;

        /* The menu also warns when the processor count is unknown. */
        if (mp_bots_heavy(target())) {
            rac3_mp_log("[warning] rac3: %d copies may slow the host\n", target());
        }
    }

    /* This player left the room, or another one hosts it now. */
    if (!room.in || room.world != bots.world || room.host != srv.session) {
        /* A broken link comes back to the same room, and its bots play on until then. */
        if (bots.world != 0 && !mp_resume_active()) {
            stop_all();
        }

        return 0;
    }

    /* Rooms with no bots need no process checks. */
    if (!bots.wanted && !mp_bots_run()) {
        /* The last companion may have left during a watched match. */
        if (bots.watch) {
            mp_bot_drive_host(0, bots.skill);
        }

        return 0;
    }

    return 1;
}

void mp_bots_frame(void) {
    const int64_t now = mp_net_host_ms();

    /* The lobby may be a guest of another host. */
    if (!host_room(now)) {
        return;
    }

    /* Check the pipes once per fill step, including the last copy. */
    const int joined = joined_count();

    /* Each successful join gives the next slow copy a full wait. */
    if (joined > bots.joined) {
        bots.until_ms = now + FILL_WAIT_MS;
    }

    bots.joined = joined;

    /* A bot-only game still has a host and cannot take a second local player's pad. */
    if (bots.watch) {
        mp_bot_drive_host(room.started && mp_bots_watch() && joined > 0, bots.skill);
    }

    /* Never keep launching late joiners after a stalled fill or a countdown. */
    if (room.started || bots.finished) {
        bots.finished = 1;

        /* Reap displaced copies without starting replacements during play. */
        if (now >= bots.next_ms) {
            missing_bot();
            bots.next_ms = now + NEXT_BOT_MS;
        }

        return;
    }

    /* A server that stops answering must not lock START forever. */
    if (now >= bots.until_ms && mp_bots_waiting()) {
        bots.finished = 1;
        rac3_mp_log("[warning] rac3: bot fill timed out, joined %d of %d\n", joined, target());
        return;
    }

    /* A request whose answer got lost is asked again after a while. */
    if (now < bots.next_ms) {
        return;
    }

    /* Waiting for a process or a seat needs no ticket. */
    if (missing_bot() < 0 || !mp_bots_waiting()) {
        bots.next_ms = now + CHECK_MS;
        return;
    }

    bots.asked = 1;
    bots.next_ms = now + NO_ANSWER_MS;
    mp_net_srv_begin(PACKET_INVITE, 5);
    mp_net_srv_end();
}
