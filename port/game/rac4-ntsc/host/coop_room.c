/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See coop_room.h. Each player says only what is his own: a guest that he is ready, and for which
 * revision of the plan; the host the plan, and the start. All of it is said again to a newcomer. */
#include "coop_room.h"

#include <stdlib.h>
#include <string.h>

/* The messages, by their first byte; numbers of two bytes have the high one first. */
enum {
    SAY_ME = COOP_ROOM_FIRST, /* u8 flags, u16 revision, u8 skin, u8 0[3] */
    SAY_PLAN, /* u8 level, u16 revision, u16 mission, u8 difficulty, u8 slot + 1, u8 access, u8 0[3] */
    SAY_START /* u8 seats, u16 revision, u8 seconds, u8 0[3] */
};

#define ME_READY 1
#define ME_PLAYING 2
#define ME_BYTES 8
#define PLAN_BYTES 12
#define START_BYTES 8
#define EVERYBODY (-1)
#define NO_MISSION 0xFFFF

/* ---- What goes out ---- */

static void say(struct coop_room* r, int to, const uint8_t* bytes, size_t size) {
    mp_client_coop_send(r->client, to, MP_COOP_CONTROL, bytes, size);
}

static void say_me(struct coop_room* r, int to) {
    const struct coop_room_seat* me = &r->seat[r->own];
    const int revision = me->ready ? me->ready_for : 0;
    const uint8_t body[ME_BYTES] =
        {SAY_ME,
         (uint8_t)((me->ready ? ME_READY : 0) | (r->playing ? ME_PLAYING : 0)),
         (uint8_t)(revision >> 8),
         (uint8_t)revision,
         (uint8_t)r->skin};

    say(r, to, body, sizeof body);
}

static void say_plan(struct coop_room* r, int to) {
    const struct coop_room_plan* p = &r->plan;
    const uint8_t body[PLAN_BYTES] =
        {SAY_PLAN,
         (uint8_t)p->level,
         (uint8_t)(r->revision >> 8),
         (uint8_t)r->revision,
         (uint8_t)(p->mission >> 8),
         (uint8_t)p->mission,
         (uint8_t)p->difficulty,
         (uint8_t)(p->slot + 1),
         (uint8_t)p->access};

    say(r, to, body, sizeof body);
}

static void say_start(struct coop_room* r, int to, unsigned seats, int seconds) {
    const uint8_t body[START_BYTES] =
        {SAY_START,
         (uint8_t)seats,
         (uint8_t)(r->revision >> 8),
         (uint8_t)r->revision,
         (uint8_t)seconds};

    say(r, to, body, sizeof body);
}

static void advertise(struct coop_room* r) {
    const struct mp_coop_advert advert =
        {.level = r->plan.level,
         .difficulty = r->plan.difficulty,
         .mission = r->plan.mission < 0 ? NO_MISSION : r->plan.mission};

    mp_client_coop_advert(r->client, &advert);
}

/* ---- The messages of the game ---- */

static void drop_kept(struct coop_room* r) {
    while (r->first != NULL) {
        struct coop_room_kept* const next = r->first->next;

        free(r->first);
        r->first = next;
    }

    r->last = NULL;
    r->kept = 0;
}

static void keep(struct coop_room* r, int from, int channel, const uint8_t* body, size_t size) {
    struct coop_room_kept* m;

    /* The others may be in the game a moment before this one. */
    if ((!r->playing && r->starts == 0) || r->kept + size > COOP_ROOM_KEPT) {
        return;
    }

    m = malloc(sizeof *m + size);

    if (m == NULL) {
        return;
    }

    m->next = NULL;
    m->from = from;
    m->channel = channel;
    m->size = size;
    memcpy(m->bytes, body, size);

    if (r->last != NULL) {
        r->last->next = m;
    } else {
        r->first = m;
    }

    r->last = m;
    r->kept += size;
}

size_t coop_room_receive(struct coop_room* r, int* from, int* channel, uint8_t* bytes) {
    struct coop_room_kept* const m = r->first;

    if (m == NULL) {
        return 0;
    }

    const size_t size = m->size;

    *from = m->from;
    *channel = m->channel;
    memcpy(bytes, m->bytes, size);
    r->first = m->next;
    r->last = r->first != NULL ? r->last : NULL;
    r->kept -= size;
    free(m);

    return size;
}

/* ---- The room ---- */

static int is_host(const struct coop_room* r) {
    return r->in && r->own >= 0 && r->own == r->host;
}

static int is_plan(const struct coop_room_plan* p) {
    return p->level >= MP_COOP_LEVEL_FIRST && p->level <= MP_COOP_LEVEL_LAST && p->mission >= -1
           && p->mission < NO_MISSION && p->difficulty >= 0 && p->difficulty < MP_COOP_DIFFICULTIES
           && p->slot >= -1 && p->slot < 0xFF && p->access >= COOP_ROOM_FRIENDS
           && p->access <= COOP_ROOM_EVERYONE;
}

static void next_revision(struct coop_room* r) {
    r->revision = r->revision % 0xFFFF + 1;
}

static void leave_seat(struct coop_room_seat* seat) {
    *seat = (struct coop_room_seat){.ready_for = -1};
}

static void clear(struct coop_room* r) {
    drop_kept(r);
    r->in = r->known = r->playing = r->start = 0;
    r->own = r->host = -1;
    r->starts = 0;
    r->players = 0;

    for (int n = 0; n < COOP_ROOM_SEATS; n++) {
        leave_seat(&r->seat[n]);
    }
}

void coop_room_init(struct coop_room* r) {
    memset(r, 0, sizeof *r);
    r->revision = 1;
    r->plan = (struct coop_room_plan){.level = MP_COOP_LEVEL_FIRST, .slot = -1};
    clear(r);
}

void coop_room_use(struct coop_room* r, struct mp_client* client) {
    if (r->client != client) {
        clear(r);
        r->client = client;
    }
}

void coop_room_plan_new(struct coop_room* r, const struct coop_room_plan* plan) {
    if (!r->in && is_plan(plan)) {
        r->plan = *plan;
        r->revision = 1;
    }
}

/* Whether the client is still in the room, a seat asked back being one too. */
static int is_kept(const struct coop_room* r) {
    return r->client != NULL && r->client->room.in && strcmp(r->client->room.code, r->code) == 0;
}

static int is_open(const struct coop_room* r) {
    const int own = r->client != NULL && r->client->room.in && r->client->room.campaign
                        ? mp_client_index(r->client)
                        : -1;

    return own >= 0 && own < COOP_ROOM_SEATS;
}

unsigned coop_room_seated(const struct coop_room* r) {
    unsigned seats = 0;

    for (int n = 0; n < COOP_ROOM_SEATS; n++) {
        seats |= r->seat[n].session != 0 ? 1u << n : 0u;
    }

    return seats;
}

/* Takes the seats as the client has them. Returns those of the others with somebody new, a bit
 * each. */
static unsigned follow_seats(struct coop_room* r) {
    unsigned fresh = 0;

    for (int n = 0; n < COOP_ROOM_SEATS; n++) {
        const struct mp_member* member = mp_client_member_at(r->client, n);
        struct coop_room_seat* seat = &r->seat[n];
        const int32_t session = member != NULL ? member->session : 0;

        if (session != seat->session) {
            leave_seat(seat);
            seat->session = session;
            fresh |= session != 0 && n != r->own ? 1u << n : 0u;
        }

        seat->away = member != NULL && member->away;
    }

    return fresh;
}

/* The host has gone, and the server made this player the host. */
static void become_host(struct coop_room* r) {
    /* The saved game went with its owner. In a running game everybody has it. */
    if (!r->playing) {
        if (!r->known || r->plan.slot >= 0) {
            r->plan = (struct coop_room_plan){
                .level = MP_COOP_LEVEL_FIRST,
                .slot = -1,
                .access = r->known ? r->plan.access : COOP_ROOM_EVERYONE
            };
        }

        next_revision(r);
    }

    r->known = 1;
    say_plan(r, EVERYBODY);
    advertise(r);
}

static void begin(struct coop_room* r, unsigned seats) {
    r->players = seats;
    r->starts = 0;
    r->playing = r->start = 1;

    /* It counted for this game only. */
    for (int n = 0; n < COOP_ROOM_SEATS; n++) {
        r->seat[n].ready = 0;
    }
}

/* The count is over: the host says who plays, and the others begin with that. */
static void launch(struct coop_room* r) {
    const unsigned seats = coop_room_here(r);

    begin(r, seats);
    say_start(r, EVERYBODY, seats, 0);
    mp_client_started(r->client, 1);
}

static void let_in(struct coop_room* r, int seat) {
    r->players |= 1u << seat;
    say_start(r, seat, r->players, 0);
}

static void welcome(struct coop_room* r, int seat, int first) {
    if (!first) {
        say_me(r, seat);
    }
    if (is_host(r)) {
        say_plan(r, seat);

        if (r->playing) {
            let_in(r, seat);
        }
    }
}

void coop_room_tick(struct coop_room* r, int64_t now) {
    if (r->in && !is_kept(r)) {
        clear(r);
    }
    /* The seats of a link that came back are not all known at once. */
    if (!is_open(r)) {
        return;
    }

    const int first = !r->in, before = r->host;

    r->in = 1;
    memcpy(r->code, r->client->room.code, sizeof r->code);
    r->own = mp_client_index(r->client);
    r->host = mp_client_host(r->client);

    const unsigned fresh = follow_seats(r);

    r->seat[r->own].skin = r->skin;
    r->seat[r->own].playing = r->playing;

    if (first) {
        r->known = is_host(r);
        say_me(r, EVERYBODY);
    } else if (r->host != before) {
        r->starts = 0;

        if (is_host(r)) {
            become_host(r);
        }
    }

    for (int n = 0; n < COOP_ROOM_SEATS; n++) {
        if (fresh >> n & 1u) {
            welcome(r, n, first);
        }
    }

    if (is_host(r) && r->starts != 0 && now >= r->starts) {
        launch(r);
    }
}

static void take_me(struct coop_room* r, int from, const uint8_t* body) {
    struct coop_room_seat* seat = &r->seat[from];
    const int was = seat->ready;

    seat->ready = (body[1] & ME_READY) != 0;
    seat->playing = (body[1] & ME_PLAYING) != 0;
    seat->ready_for = seat->ready ? body[2] << 8 | body[3] : -1;
    seat->skin = body[4];

    /* One who fell out of the running game asks to come back. */
    if (is_host(r) && r->playing && seat->ready && !was && !seat->playing) {
        let_in(r, from);
    }
}

static void take_plan(struct coop_room* r, const uint8_t* body) {
    const int mission = body[4] << 8 | body[5];
    const struct coop_room_plan plan =
        {.level = body[1],
         .mission = mission == NO_MISSION ? -1 : mission,
         .difficulty = body[6],
         .slot = body[7] - 1,
         .access = body[8]};

    if (!is_plan(&plan)) {
        return;
    }

    r->plan = plan;
    r->revision = body[2] << 8 | body[3];
    r->known = 1;
}

static void take_start(struct coop_room* r, const uint8_t* body, int64_t now) {
    const unsigned seats = body[1] & ((1u << COOP_ROOM_SEATS) - 1u);

    if (!r->known || r->playing || !(seats >> r->own & 1u)
        || (body[2] << 8 | body[3]) != r->revision) {
        return;
    }
    if (body[4] != 0) {
        r->starts = now + body[4] * 1000;
        r->players = seats;
    } else {
        begin(r, seats);
        say_me(r, EVERYBODY);
    }
}

void coop_room_message(
    struct coop_room* r, int from, int channel, const uint8_t* body, size_t size, int64_t now
) {
    if (!is_open(r) || from < 0 || from >= COOP_ROOM_SEATS) {
        return;
    }

    /* Who is speaking may have come in since the last frame. */
    coop_room_tick(r, now);

    if (from == r->own) {
        return;
    }
    if (channel != MP_COOP_CONTROL || body[0] < COOP_ROOM_FIRST) {
        keep(r, from, channel, body, size);
    } else if (body[0] == SAY_ME && size == ME_BYTES) {
        take_me(r, from, body);
    } else if (body[0] == SAY_PLAN && size == PLAN_BYTES && from == r->host) {
        take_plan(r, body);
    } else if (body[0] == SAY_START && size == START_BYTES && from == r->host) {
        take_start(r, body, now);
    }
}

int coop_room_change(struct coop_room* r, const struct coop_room_plan* plan) {
    if (!is_host(r) || !is_plan(plan) || r->playing || r->starts != 0) {
        return 0;
    }
    if (memcmp(&r->plan, plan, sizeof *plan) != 0) {
        r->plan = *plan;
        next_revision(r);
        say_plan(r, EVERYBODY);
        advertise(r);
    }

    return 1;
}

void coop_room_ready(struct coop_room* r, int ready) {
    if (!r->in || !r->known || r->playing || r->starts != 0) {
        return;
    }

    r->seat[r->own].ready = ready != 0;
    r->seat[r->own].ready_for = ready ? r->revision : -1;
    say_me(r, EVERYBODY);
}

int coop_room_look(int skin) {
    /* Both of the disc's lists name their skins by the same texts: the matches' SKIN_TEXTS, and the
     * campaign's D_003D2D70, whose looks stand in D_003D2DF0 (0x004E6048). The campaign refuses text
     * 0x30EB, the matches' skin 19, with two players (0x004DAB90). */
    static const int LOOK[] = {
        [5] = 6, [6] = 8, [8] = 14, [11] = 13, [12] = 10, [13] = 11, [15] = 5, [16] = 9, [17] = 7, [18] = 12
    };
    const int look = skin > 0 && skin < (int)(sizeof LOOK / sizeof *LOOK) ? LOOK[skin] : 0;

    return skin == 0 || look != 0 ? look : -1;
}

void coop_room_skin(struct coop_room* r, int skin) {
    r->skin = skin & 0xFF;

    if (r->in) {
        r->seat[r->own].skin = r->skin;
        say_me(r, EVERYBODY);
    }
}

int coop_room_is_ready(const struct coop_room* r, int seat) {
    return r->seat[seat].session != 0 && r->seat[seat].ready
           && r->seat[seat].ready_for == r->revision;
}

int coop_room_can_start(const struct coop_room* r) {
    if (!is_host(r) || r->playing || r->starts != 0) {
        return 0;
    }

    for (int n = 0; n < COOP_ROOM_SEATS; n++) {
        const struct coop_room_seat* seat = &r->seat[n];

        if (n != r->own && seat->session != 0
            && (seat->away || seat->playing || !coop_room_is_ready(r, n))) {
            return 0;
        }
    }

    return 1;
}

int coop_room_start(struct coop_room* r, int64_t now) {
    if (!coop_room_can_start(r)) {
        return 0;
    }

    r->starts = now + COOP_ROOM_SECONDS * 1000;
    r->players = coop_room_seated(r);
    say_start(r, EVERYBODY, r->players, COOP_ROOM_SECONDS);

    return 1;
}

int coop_room_countdown(const struct coop_room* r, int64_t now) {
    return r->starts == 0 ? -1 : r->starts > now ? (int)(r->starts - now) : 0;
}

int coop_room_take_start(struct coop_room* r, struct rac4_coop_plan* out) {
    if (!r->start) {
        return 0;
    }

    r->start = 0;
    *out = (struct rac4_coop_plan){
        .level = r->plan.level,
        .mission = r->plan.mission,
        .difficulty = r->plan.difficulty,
        .slot = r->plan.slot,
        .seats = r->players,
        .own = r->own,
        .host = r->host
    };

    for (int n = 0; n < COOP_ROOM_SEATS; n++) {
        const int look = coop_room_look(r->seat[n].skin);

        out->look[n] = look > 0 ? look : 0;
    }

    return 1;
}

void coop_room_ended(struct coop_room* r) {
    drop_kept(r);
    r->playing = r->start = 0;
    r->starts = 0;

    if (!r->in) {
        return;
    }

    r->seat[r->own].ready = r->seat[r->own].playing = 0;
    say_me(r, EVERYBODY);

    if (is_host(r)) {
        mp_client_started(r->client, 0);
    }
}

unsigned coop_room_here(const struct coop_room* r) {
    unsigned seats = 0;

    for (int n = 0; r->in && n < COOP_ROOM_SEATS; n++) {
        const struct mp_member* member = mp_client_member_at(r->client, n);
        const int away =
            n == r->own ? r->client->resume.until != 0 : member != NULL && member->away;

        seats |= member != NULL && !away ? 1u << n : 0u;
    }

    return seats;
}
