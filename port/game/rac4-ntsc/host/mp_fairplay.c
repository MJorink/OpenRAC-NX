/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What this console sees of the others' play, for servers that ask (PACKET_INTEGRITY): how fast a
 * player moves, how often he fires and how much health he has, against what the game allows. What
 * does not fit goes to the server with the minute before it, for its staff. The match stays as it
 * is. The format is Up Your Arsenal's (rac3-pal/host/mp_fairplay.c, docs/MP_FAIRPLAY.md there).
 *
 * The limits are wide, as a late packet, a jump pad or a kick makes honest players quick: only
 * what no honest player can do is told. */
#include <math.h>
#include <string.h>

#include "mp_net.h"
#include "mp_wide.h"
#include "openrac/net_wire.h"
#include "rac4_game.h"

enum { FAIR_CLAIM = 5 };

/* The checks. */
enum { SPEED = 1, DISPLACEMENT = 2, FIRE = 4, HEALTH = 16 };

/* What else was going on. */
enum { SPAWN = 1, DEAD = 2, PLACED = 4, KNOCKBACK = 8, LOSS = 32, RIDING = 64, STALE = 128 };

#define HISTORY 60
#define ROW_BYTES 20
#define SHOTS 8

/* Units a second, and what a corrected place may add. */
#define FOOT_SPEED 45.0f
#define RIDE_SPEED 140.0f
#define KICK_SPEED 12.0f
#define CORRECTION 12.0f

#define LATE_S 1.0f     /* packets this late are normal play */
#define SILENT_MS 1000  /* no look for so long: start again */
#define GRACE_MS 2000   /* after a life, a ride or a pad begins */
#define KICK_MS 2000
#define KEEP_MS 60000
#define CLAIM_MS 2000   /* between two claims, and about the same player KEEP_MS */
#define MOST_HEALTH 1.5f /* over his own most */
#define FASTEST 0.35f   /* of a weapon's time between shots: speed mods take half at most */

#define STATE_LAUNCHED 0x83
#define STATE_TELEPORT 0x66
#define UNKNOWN_VEHICLE 0xFF
#define ITEMS 20
#define FIRED 8 /* the kind of a shot's message that is a shot */

float func_00548580(int item);

struct sample {
    int64_t ms;
    float place[3], health;
    uint16_t interval;
    uint8_t weapon, vehicle, context, flags;
};

static struct track {
    int32_t session;
    uint32_t id;
    struct sample last, anchor, pending, ring[HISTORY];
    unsigned next, count, fast, bursts;
    int64_t grace, kicked, claim_after;
    int32_t shot;
    int weapon, have_shot;

    struct {
        int32_t stamp;
        int item;
    } shots[SHOTS];

    int shot_count;
} tracks[MP_ROOM_MAX];

static uint32_t match;
static int64_t next_claim;

void rac4_mp_fairplay_start(uint32_t generation) {
    memset(tracks, 0, sizeof tracks);
    match = generation;
    next_claim = 0;
}

void rac4_mp_fairplay_shot(int slot, int kind, int item, int32_t stamp) {
    if (!match || kind != FIRED || slot < 0 || slot >= MP_ROOM_MAX || item < 2 || item >= ITEMS) {
        return;
    }

    struct track* t = &tracks[slot];

    if (t->session && t->shot_count < SHOTS) {
        t->shots[t->shot_count].stamp = stamp;
        t->shots[t->shot_count++].item = item;
    }
}

static float far(const struct sample* a, const struct sample* b, int axes) {
    float sum = 0;

    for (int i = 0; i < axes; i++) {
        sum += (a->place[i] - b->place[i]) * (a->place[i] - b->place[i]);
    }

    return sqrtf(sum);
}

static void check_motion(struct track* t, struct sample* s) {
    const float speed = (s->context & RIDING ? RIDE_SPEED : FOOT_SPEED)
                        + (s->context & KNOCKBACK ? KICK_SPEED : 0);
    const float step = (float)(s->ms - t->last.ms) * 0.001f;

    if (far(s, &t->last, 3) > CORRECTION + speed * (step + LATE_S)) {
        s->flags |= DISPLACEMENT;
    }

    const float span = (float)(s->ms - t->anchor.ms) * 0.001f;

    /* Two seconds, one after the other, and not counting a fall. */
    if (span >= 1) {
        const float most = CORRECTION + speed * (span + LATE_S / 2);

        t->fast = far(s, &t->anchor, 2) > most ? t->fast + 1 : 0;
        s->flags |= t->fast >= 2 ? SPEED : 0;
        t->anchor = *s;
    }
}

static void check_shots(struct track* t, struct sample* s) {
    for (int i = 0; i < t->shot_count; i++) {
        const int item = t->shots[i].item;
        const int32_t since = (int32_t)((uint32_t)t->shots[i].stamp - (uint32_t)t->shot);

        if (t->weapon != item) {
            t->weapon = item;
            t->have_shot = t->bursts = 0;
        }

        if (t->have_shot && since <= 0) {
            continue; /* late, or the same again */
        }

        if (t->have_shot) {
            const float wait = func_00548580(item) * 1000.0f;

            s->interval = (uint16_t)(since > 0xFFFF ? 0xFFFF : since);
            t->bursts = isfinite(wait) && (float)since < wait * FASTEST ? t->bursts + 1 : 0;
            s->flags |= t->bursts >= 3 ? FIRE : 0;
        }

        t->shot = t->shots[i].stamp;
        t->have_shot = 1;
    }

    t->shot_count = 0;
}

static void look(struct track* t, struct sample* s, float most) {
    if (!isfinite(s->health) || (most > 0 && s->health > most * MOST_HEALTH)) {
        s->flags |= HEALTH;
    }

    if (!(s->health > 0)) {
        s->context |= DEAD;
    } else if (!t->last.ms || !(t->last.health > 0)) {
        s->context |= SPAWN;
    } else if (s->health < t->last.health) {
        t->kicked = s->ms + KICK_MS;
    }

    s->context |= s->ms < t->kicked ? KNOCKBACK : 0;

    if ((s->context & (SPAWN | DEAD | PLACED | LOSS | STALE)) || s->vehicle != t->last.vehicle) {
        t->grace = s->ms + GRACE_MS;
    }

    if (s->ms <= t->grace) {
        t->anchor = *s;
        t->fast = t->bursts = t->shot_count = 0;
        t->have_shot = 0;
    } else {
        check_motion(t, s);
        check_shots(t, s);
    }

    t->last = *s;
}

/* One look a second, whatever the frame rate. */
static void remember(struct track* t, const struct sample* s) {
    if (!t->count || s->ms - t->ring[(t->next + HISTORY - 1) % HISTORY].ms >= 1000) {
        t->ring[t->next] = *s;
        t->next = (t->next + 1) % HISTORY;
        t->count += t->count < HISTORY;
    }
}

static void put_u16(uint8_t* out, size_t* at, int v) {
    openrac_net_put_u8(out, at, v >> 8 & 0xFF);
    openrac_net_put_u8(out, at, v & 0xFF);
}

static int coordinate(float v) {
    return v > 0 ? (int)fminf(65535, v * 64 + 0.5f) : 0;
}

static void write_row(uint8_t* out, size_t* at, const struct sample* s, int64_t now) {
    put_u16(out, at, (int)(now - s->ms));

    for (int i = 0; i < 3; i++) {
        put_u16(out, at, coordinate(s->place[i]));
    }

    put_u16(
        out, at, isfinite(s->health) ? (int)fminf(32767, fmaxf(-32767, s->health * 100)) : -32768
    );
    openrac_net_put_u8(out, at, s->weapon);
    openrac_net_put_u8(out, at, s->vehicle);
    openrac_net_put_u8(out, at, s->context);
    openrac_net_put_u8(out, at, s->flags);
    put_u16(out, at, 0); /* which weapons have ammunition: not looked at */
    put_u16(out, at, s->interval);
    openrac_net_put_u8(out, at, 0);
    openrac_net_put_u8(out, at, 0); /* a hit's damage and weapon: the same */
}

static void claim(struct mp_client* c, struct track* t, int slot, int64_t now) {
    const gaddr settings = RAC4_HERE(gaddr, NET_SETTINGS);
    const struct sample* s = &t->pending;
    uint8_t body[1 + 8 + 5 + (HISTORY + 1) * ROW_BYTES];
    size_t n = 0;
    unsigned rows = 0;

    openrac_net_put_u8(body, &n, FAIR_CLAIM);
    openrac_net_put_i32(body, &n, (int32_t)match);
    openrac_net_put_i32(body, &n, t->session);
    openrac_net_put_u8(body, &n, slot);
    openrac_net_put_u8(body, &n, GREF(uint16_t, settings + SETTINGS_LEVEL) & 0xFF);
    openrac_net_put_u8(body, &n, GREF(uint8_t, settings + SETTINGS_MODE));
    openrac_net_put_u8(body, &n, s->flags);

    const size_t count_at = n;
    openrac_net_put_u8(body, &n, 0);

    /* The oldest first, and only what was before it. */
    for (unsigned i = t->count; i > 0; i--) {
        const struct sample* old = &t->ring[(t->next + HISTORY - i) % HISTORY];

        if (old->ms < s->ms && s->ms - old->ms <= KEEP_MS) {
            write_row(body, &n, old, s->ms);
            rows++;
        }
    }

    write_row(body, &n, s, s->ms);
    body[count_at] = (uint8_t)(rows + 1);

    if (mp_client_packet(c, PACKET_INTEGRITY, body, n)) {
        next_claim = now + CLAIM_MS;
        t->claim_after = now + KEEP_MS;
        t->pending.flags = 0;
    }
}

/* Who may be a witness: the host of everybody, the others of the host. */
static const struct mp_member* subject(const struct mp_client* c, int slot) {
    const int client = c->slot_client[slot];

    for (int i = 0; i < c->room.count; i++) {
        const struct mp_member* m = &c->room.member[i];

        if (m->client == client && client != 0xFF && m->session != c->session && !m->away
            && (c->room.host == c->session || m->session == c->room.host)) {
            return m;
        }
    }

    return NULL;
}

void rac4_mp_fairplay_tick(void) {
    struct mp_client* c = rac4_mp_client();
    const int64_t now = openrac_net_ms();

    if (!match || !c || c->phase != MP_READY || !c->room.in || c->room.campaign || !c->room.started
        || GREF(int32_t, CURRENT_LEVEL) == 0 || !rac4_in_level()
        || !RAC4_HERE(gaddr, NET_SETTINGS)) {
        return;
    }

    for (int slot = 0; slot < mp_wide_slots(); slot++) {
        const gaddr hero = mp_hero(slot);
        const struct mp_member* m = hero && mp_hero_live(slot) ? subject(c, slot) : NULL;
        struct track* t = &tracks[slot];

        if (!m || GREF(uint8_t, hero + HERO_LOCAL)) {
            t->session = 0;
            continue;
        }

        if (t->session != m->session || t->id != GREF(uint32_t, hero)) {
            memset(t, 0, sizeof *t);
            t->session = m->session;
            t->id = GREF(uint32_t, hero);
        }

        const int state = GREF(int32_t, hero + HERO_STATE), item = GREF(int32_t, hero + HERO_HELD);
        struct sample s = {.ms = now, .health = GREF(float, hero + HERO_HEALTH)};

        memcpy(s.place, G(hero + 0xA0), sizeof s.place);
        s.weapon = item > 0 && item < ITEMS ? (uint8_t)item : 0;
        s.vehicle = GREF(gaddr, hero + HERO_VEHICLE) ? UNKNOWN_VEHICLE : 0;
        s.context = (s.vehicle ? RIDING : 0)
                    | (state == STATE_LAUNCHED || state == STATE_TELEPORT ? PLACED : 0)
                    | (t->last.ms && now - t->last.ms > SILENT_MS ? LOSS : 0);
        look(t, &s, GREF(float, hero + HERO_MAX_HEALTH));

        if (s.flags && now >= t->claim_after && !t->pending.flags) {
            t->pending = s;
        }

        if (t->pending.flags && now - t->pending.ms > KEEP_MS) {
            t->pending.flags = 0;
        }

        if (t->pending.flags && now >= next_claim) {
            claim(c, t, slot, now);
        }

        remember(t, &s);
    }
}
