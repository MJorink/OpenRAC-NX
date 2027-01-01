/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Direct hits between players on different consoles (openrac/net_hits.h). Up Your Arsenal's
 * mp_hits.c, with the player's fields and the weapons given by the game.
 *
 * Game: two functions queue a hit for a moby, and the player's update takes it out. Every console
 * runs every shot, but only the target's own console does the damage. There the target is a round
 * trip further on than the shooter saw it, so a good hit is often a miss.
 *
 * Here the shooter's console sends each direct hit it queues for a remote player (a claim). The
 * target's console finds where that player was when the shooter saw it. If that was not long ago, the
 * claim is queued as the game's own damage, so shields, teams and the time after a hit count as
 * always. A shooter who claims decides alone: the target's console no longer queues the hits of its
 * own copy of the shot. With too much delay it decides again, as in the original game.
 *
 * Explosions, rockets and mines stay with the target, who can still jump away. */
#include <math.h>
#include <string.h>

#include "openrac/net_frame.h"
#include "openrac/net_hits.h"

#define ROOM_MAX OPENRAC_NET_PLAYERS

/* A damage record (damage_queue's second argument). */
#define RECORD_PUSH 0x00u
#define RECORD_SOURCE 0x10u
#define RECORD_FLAGS 0x14u
#define RECORD_KIND 0x18u /* two bytes and the source's class */
#define RECORD_DAMAGE 0x1Cu
#define RECORD_PUSHED 0x20u
#define RECORD_POWER 0x24u
#define RECORD_BYTES 0x30u
/* A place for one record: the end of the scratchpad, put back afterwards. */
#define RECORD_PLACE (GUEST_SCRATCHPAD + GUEST_SCRATCHPAD_SIZE - RECORD_BYTES)

#define HISTORY 64      /* frames, about a second */
#define NEAR 2.0f       /* units between the place that was hit and one the player was at */
#define LATE 27         /* frames, 450 ms: the way there and back with the playback, and 200 ms */
#define LATE_FOR_ONE 45 /* a first late claim still counts */
#define TRUST_AGAIN 5   /* good claims in a row after a late one */
#define PENDING 32
#define SAME_MS 400   /* a hit of both consoles */
#define STREAM_MS 50  /* the lava gun and the wrench hit on every frame */
#define SWING_MS 250  /* one swing of the wrench */
#define STREAMS 24    /* that many players hit by them at once */
#define STREAM_HITS 8 /* in one claim on a vehicle, which each of them hurts */
#define NOTES 8

/* A claim as it is sent, little endian. */
struct claim {
    uint8_t target, shooter, weapon;
    uint8_t what; /* CLAIM_ bits */
    uint8_t kind[4];
    uint32_t number, flags;
    float damage, power;
    float push[4];
    float seen[3]; /* where the shooter saw the target */
};

#define CLAIM_PUSHED 1u  /* the hit pushes */
#define CLAIM_VEHICLE 2u /* it is the vehicle the target rides in */

_Static_assert(sizeof(struct claim) == 52, "a claim has no holes");

static const struct openrac_net_hits_game* g_game;

static struct {
    /* This console's players as targets. */
    struct {
        float at[HISTORY][3];
        uint32_t frame;
    } was[ROOM_MAX];

    /* The others as shooters. */
    struct shooter {
        int claims;                        /* its console sends claims */
        int late;                          /* claims to come in time before they decide again */
        gaddr source[OPENRAC_NET_WEAPONS]; /* the moby its last hit came from, by weapon */

        struct notes {
            /* Hits that only one of the two told of so far: its claim or this console's own copy. */
            struct note {
                int64_t ms; /* 0 for a free place */
                int target, claim, counted;
            } note[NOTES];

            unsigned next;
            float claims_left;
            int64_t claims_ms;
        } notes[OPENRAC_NET_WEAPONS];
    } from[ROOM_MAX];

    struct claim pending[PENDING];
    unsigned count;
    uint32_t sent;

    /* What this console's players hit on every frame. */
    struct stream {
        int64_t sent_ms;
        int32_t member;
        int waiting; /* `claim` is not sent yet */
        struct claim claim;
    } streams[STREAMS];

    gaddr credit; /* the claim's source and weapon while its damage is done */
    int credit_weapon[ROOM_MAX];
} hits;

void openrac_net_hits_game(const struct openrac_net_hits_game* game) {
    g_game = game;
}

void openrac_net_hits_reset(void) {
    memset(&hits, 0, sizeof hits);
}

static const struct openrac_net_weapon* row_of(int weapon) {
    static const struct openrac_net_weapon none;

    return weapon > 0 && weapon < OPENRAC_NET_WEAPONS ? &g_game->weapon[weapon] : &none;
}

static int is_direct(int weapon) {
    return row_of(weapon)->rate > 0;
}

static int is_stream(int weapon) {
    return row_of(weapon)->stream;
}

/* What one hit of the shooter's weapon can do at most, with everything he has on it. */
static float most_damage(const struct claim* c) {
    const gaddr shooter = g_game->player(c->shooter);
    const float most = shooter ? g_game->damage(shooter, c->weapon) : 0;

    return c->what & 2 && is_stream(c->weapon) ? STREAM_HITS * most : most;
}

/* The players who decide about a hit on a moby: the one whose body it is, or the riders of the vehicle.
 * Returns how many. */
static int targets_of(gaddr moby, gaddr* out) {
    int n = 0;

    for (int slot = 0; slot < ROOM_MAX && n < 2; slot++) {
        const gaddr player = g_game->player(slot);

        if (!player) {
            continue;
        }

        if (GREF(gaddr, player + g_game->at.moby) == moby) {
            out[0] = player;
            return 1;
        }

        const gaddr vehicle = GREF(gaddr, player + g_game->at.vehicle);

        if (vehicle && GREF(gaddr, vehicle + g_game->at.vehicle_moby) == moby
            && (GREF(gaddr, vehicle + g_game->at.driver) == player
                || GREF(gaddr, vehicle + g_game->at.gunner) == player)) {
            out[n++] = player;
        }
    }

    return n;
}

static gaddr player_by_uid(int32_t uid) {
    for (int slot = 0; slot < ROOM_MAX; slot++) {
        const gaddr player = g_game->player(slot);

        if (player && GREF(int32_t, player) == uid) {
            return player;
        }
    }

    return 0;
}

/* Who and what is behind a hit of `source` on `target`, as the game sees it. Returns the shooter,
 * or 0 for a team mate or no player. Leaves the target's own words alone. */
static gaddr find_shooter(gaddr target, gaddr source, int* weapon) {
    const int32_t attacker = GREF(int32_t, target + g_game->at.attacker);
    const int32_t before = GREF(int32_t, target + g_game->at.weapon);
    gaddr shooter = 0;

    GREF(int32_t, target + g_game->at.attacker) = -1;
    GREF(int32_t, target + g_game->at.weapon) = -1;

    if (source && g_game->attack(target, source)) {
        shooter = player_by_uid(GREF(int32_t, target + g_game->at.attacker));
        *weapon = GREF(int32_t, target + g_game->at.weapon);
    }

    GREF(int32_t, target + g_game->at.attacker) = attacker;
    GREF(int32_t, target + g_game->at.weapon) = before;

    return shooter;
}

static void send_claim(int32_t member, struct claim* c) {
    c->number = ++hits.sent;

    if (openrac_net_hits_valid((const uint8_t*)c, sizeof *c)) {
        g_game->send(member, (const uint8_t*)c, sizeof *c);
    }
}

static void send_stream(struct stream* s, int64_t now) {
    send_claim(s->member, &s->claim);
    s->sent_ms = now;
    s->waiting = 0;
}

/* The stream of the claim's shooter, target and weapon, or else the one longest silent. */
static struct stream* find_stream(const struct claim* c, int64_t now) {
    struct stream* oldest = &hits.streams[0];

    for (int i = 0; i < STREAMS; i++) {
        struct stream* s = &hits.streams[i];

        if (s->sent_ms && s->claim.shooter == c->shooter && s->claim.target == c->target
            && s->claim.weapon == c->weapon) {
            return s;
        }

        if (s->sent_ms < oldest->sent_ms) {
            oldest = s;
        }
    }

    if (oldest->waiting) {
        send_stream(oldest, now);
    }

    oldest->sent_ms = 0;

    return oldest;
}

/* A weapon that hits on every frame claims less often. A player is safe for a while after a hit, so
 * the last one is enough. A vehicle is not, so its claim has the damage of all. */
static void stream_claim(int32_t member, struct claim* c) {
    const int64_t now = openrac_net_ms();
    struct stream* s = find_stream(c, now);

    /* The game lets the wrench hurt a player again after 6 frames. A swing ends before that, but
     * the claims of its frames can come further apart than they were sent. So a swing has one. */
    if (row_of(c->weapon)->swing && !(c->what & CLAIM_VEHICLE) && now - s->sent_ms < SWING_MS) {
        return;
    }

    if (s->waiting && c->what & s->claim.what & CLAIM_VEHICLE) {
        c->damage = fminf(c->damage + s->claim.damage, most_damage(c));
    }

    s->claim = *c;
    s->member = member;
    s->waiting = 1;

    if (now - s->sent_ms >= STREAM_MS) {
        send_stream(s, now);
    }
}

/* Claims a hit on the player of session `member`, or on the vehicle it rides in. */
static void claim_hit(
    int32_t member, gaddr target, gaddr moby, gaddr shooter, int weapon, struct claim c
) {
    const int slot = GREF(int32_t, target + g_game->at.slot);

    if (slot < 0 || slot >= ROOM_MAX) {
        return;
    }

    if (GREF(gaddr, target + g_game->at.moby) != moby) {
        c.what |= CLAIM_VEHICLE;
    }

    c.target = (uint8_t)slot;
    c.shooter = (uint8_t)GREF(int32_t, shooter + g_game->at.slot);
    c.weapon = (uint8_t)weapon;
    memcpy(c.seen, G(target + g_game->at.place), sizeof c.seen);

    if (is_stream(weapon)) {
        stream_claim(member, &c);
    } else {
        send_claim(member, &c);
    }
}

/* The newest hit on `target` that only the other side told of: a claim, or this console's copy. */
static struct note* find_note(struct notes* notes, int target, int claim, int64_t now) {
    struct note* found = NULL;

    for (int i = 0; i < NOTES; i++) {
        struct note* n = &notes->note[i];

        if (n->ms && now - n->ms < SAME_MS && n->target == target && n->claim == claim
            && (!found || n->ms >= found->ms)) {
            found = n;
        }
    }

    return found;
}

static void add_hit_note(struct notes* notes, int target, int claim, int counted, int64_t now) {
    notes->note[notes->next++ % NOTES] = (struct note){now, target, claim, counted};
}

/* This console's own copy of a shot hit its player. Returns whether that counts. */
static int own_hit(struct shooter* from, int weapon, int target) {
    const int64_t now = openrac_net_ms();
    const int counts = !from->claims || from->late;
    struct notes* notes = &from->notes[weapon];
    struct note* claim = find_note(notes, target, 1, now);

    /* Here the claims are fewer than the hits. */
    if (is_stream(weapon)) {
        if (!counts || (claim && claim->counted && now - claim->ms < STREAM_MS)) {
            return 0;
        }
    } else if (claim) {
        const int done = claim->counted;

        claim->ms = 0;
        return !done;
    }

    add_hit_note(notes, target, 0, counts, now);

    return counts;
}

/* Decides about a hit of `source` on `moby`. `c` holds its damage, push and flags. */
static int queue_hit(gaddr moby, gaddr source, struct claim* c) {
    gaddr targets[2];
    const int count = g_game->on() ? targets_of(moby, targets) : 0;
    int weapon = -1;
    gaddr here = 0; /* the first of them on this console */
    const gaddr shooter = count ? find_shooter(targets[0], source, &weapon) : 0;

    if (!shooter || !is_direct(weapon)) {
        return 1;
    }

    const int shooter_here = GREF(uint8_t, shooter + g_game->at.local);
    int32_t told = 0;

    for (int i = 0; i < count; i++) {
        const int32_t member = g_game->member(targets[i]);

        if (GREF(uint8_t, targets[i] + g_game->at.local)) {
            here = here ? here : targets[i];
        } else if (shooter_here && member && member != told) {
            /* Two riders of one console need one claim. */
            told = member;
            claim_hit(member, targets[i], moby, shooter, weapon, *c);
        }
    }

    const int slot = GREF(int32_t, shooter + g_game->at.slot);
    const int target = here ? GREF(int32_t, here + g_game->at.slot) : -1;

    if (shooter_here || target < 0 || slot < 0 || slot >= ROOM_MAX) {
        return 1;
    }

    hits.from[slot].source[weapon] = source;

    return own_hit(&hits.from[slot], weapon, target);
}

int openrac_net_hits_queue(gaddr moby, gaddr record) {
    if (!g_game || !g_game->on()) {
        return 1;
    }

    struct claim c = {
        .what = GREF(int32_t, record + RECORD_PUSHED) & CLAIM_PUSHED,
        .flags = GREF(uint32_t, record + RECORD_FLAGS),
        .damage = GREF(float, record + RECORD_DAMAGE),
        .power = GREF(float, record + RECORD_POWER),
    };

    memcpy(c.kind, G(record + RECORD_KIND), sizeof c.kind);
    memcpy(c.push, G(record + RECORD_PUSH), sizeof c.push);

    return queue_hit(moby, GREF(gaddr, record + RECORD_SOURCE), &c);
}

int openrac_net_hits_add(gaddr moby, gaddr source, int flags, gaddr push, float damage) {
    if (!g_game || !g_game->on()) {
        return 1;
    }

    struct claim c = {.flags = (uint32_t)flags, .damage = damage, .power = damage};

    memcpy(c.push, G(push), sizeof c.push);
    c.what = hypotf(hypotf(c.push[0], c.push[1]), c.push[2]) > 0.0001f ? CLAIM_PUSHED : 0;

    return queue_hit(moby, source, &c);
}

int openrac_net_hits_valid(const uint8_t* body, size_t length) {
    struct claim c;

    if (length != sizeof c || !g_game) {
        return 0;
    }

    memcpy(&c, body, sizeof c);

    if (!is_direct(c.weapon)) {
        return 0;
    }

    int ok = c.target < ROOM_MAX && c.shooter < ROOM_MAX && c.target != c.shooter
             && c.what <= (CLAIM_PUSHED | CLAIM_VEHICLE) && !(c.flags & ~g_game->flags)
             && c.damage > 0 && c.damage < 1e4f && isfinite(c.power);

    for (int i = 0; i < 4; i++) {
        ok = ok && isfinite(c.push[i]) && fabsf(c.push[i]) < 10000.0f;
    }

    for (int i = 0; i < 3; i++) {
        ok = ok && c.seen[i] >= 0 && c.seen[i] <= 1024.0f;
    }

    return ok;
}

/* Whether a player shoots no faster than the weapon can. */
static int in_rate(int shooter, int weapon) {
    struct notes* notes = &hits.from[shooter].notes[weapon];
    const int64_t now = openrac_net_ms();
    const float since = (float)(now - notes->claims_ms) * 0.001f;

    if (!notes->claims_ms || since * row_of(weapon)->rate > row_of(weapon)->burst) {
        notes->claims_left = row_of(weapon)->burst;
    } else {
        notes->claims_left =
            fminf(notes->claims_left + since * row_of(weapon)->rate, row_of(weapon)->burst);
    }

    notes->claims_ms = now;

    if (notes->claims_left < 1) {
        return 0;
    }

    notes->claims_left--;

    return 1;
}

static int is_local(int slot) {
    const gaddr player = g_game->player(slot);

    return player && GREF(uint8_t, player + g_game->at.local);
}

void openrac_net_hits_receive(const uint8_t* body, size_t length) {
    struct claim c;

    if (!openrac_net_hits_valid(body, length)) {
        return;
    }

    memcpy(&c, body, sizeof c);

    /* A full list is a flood. */
    if (g_game && hits.count < PENDING && is_local(c.target) && in_rate(c.shooter, c.weapon)) {
        hits.pending[hits.count++] = c;
    }
}

static float distance(const float* a, const float* b) {
    return hypotf(hypotf(a[0] - b[0], a[1] - b[1]), a[2] - b[2]);
}

/* How many frames ago the player was where the shooter saw it, or -1. */
static int seen_ago(int slot, const float* seen) {
    const uint32_t now = hits.was[slot].frame;

    for (uint32_t ago = 0; ago < HISTORY && ago < now; ago++) {
        if (distance(hits.was[slot].at[(now - ago) % HISTORY], seen) < NEAR) {
            return (int)ago;
        }
    }

    return -1;
}

/* Does the claim's damage to the player. */
static void hurt(gaddr player, gaddr shooter, const struct claim* c) {
    const gaddr vehicle = GREF(gaddr, player + g_game->at.vehicle);
    const gaddr moby = GREF(
        gaddr,
        c->what & CLAIM_VEHICLE ? vehicle + g_game->at.vehicle_moby : player + g_game->at.moby
    );
    const struct shooter* from = &hits.from[c->shooter];
    gaddr source = from->source[c->weapon];
    int weapon = -1;
    uint8_t saved[RECORD_BYTES];

    /* The weapon's moby, when this console knows it. The shooter's body has the same owner. */
    if (!source || find_shooter(player, source, &weapon) != shooter || weapon != c->weapon) {
        source = GREF(gaddr, shooter + g_game->at.moby);
    }

    memcpy(saved, G(RECORD_PLACE), sizeof saved);
    memset(G(RECORD_PLACE), 0, RECORD_BYTES);
    memcpy(G(RECORD_PLACE + RECORD_PUSH), c->push, sizeof c->push);
    memcpy(G(RECORD_PLACE + RECORD_KIND), c->kind, sizeof c->kind);
    GREF(gaddr, RECORD_PLACE + RECORD_SOURCE) = source;
    GREF(uint32_t, RECORD_PLACE + RECORD_FLAGS) = c->flags;
    GREF(float, RECORD_PLACE + RECORD_DAMAGE) = c->damage;
    GREF(int32_t, RECORD_PLACE + RECORD_PUSHED) = c->what & CLAIM_PUSHED;
    GREF(float, RECORD_PLACE + RECORD_POWER) = c->power;
    hits.credit = source;
    hits.credit_weapon[c->target] = c->weapon;
    g_game->queue(moby, RECORD_PLACE);
    memcpy(G(RECORD_PLACE), saved, sizeof saved);
}

/* Whether a claim comes too late to count, and with it the next ones. */
static int too_late(struct shooter* from, int own, int ago) {
    if (ago >= 0 && ago <= LATE) {
        return from->late && --from->late;
    }

    from->late = TRUST_AGAIN;

    return own || ago < 0 || ago > LATE_FOR_ONE;
}

/* Decides about a claim. Returns why it does not count, or NULL. */
static const char* judge(const struct claim* c, gaddr player, gaddr shooter, int ago) {
    struct shooter* from = &hits.from[c->shooter];
    struct notes* notes = &from->notes[c->weapon];
    const int64_t now = openrac_net_ms();
    /* Until now this console did its own hits of that shooter. */
    const int own = !from->claims || from->late;

    if (!shooter || GREF(uint8_t, shooter + g_game->at.local)) {
        return "shooter";
    }

    from->claims = 1;

    if ((c->what & CLAIM_VEHICLE) && !GREF(gaddr, player + g_game->at.vehicle)) {
        return "no vehicle";
    }

    if (row_of(c->weapon)->reach > 0
        && distance((const float*)G(shooter + g_game->at.place), c->seen)
               > row_of(c->weapon)->reach) {
        return "reach";
    }

    if (c->damage > most_damage(c) + 0.01f) {
        return "damage";
    }

    const int late = too_late(from, own, ago);
    struct note* hit = find_note(notes, c->target, 0, now);

    if (is_stream(c->weapon)) {
        if (hit && now - hit->ms < STREAM_MS) {
            return "done";
        }
    } else if (hit) {
        /* This console saw the hit too. It counted then, or it waited for this claim. */
        hit->ms = 0;
        return hit->counted ? "done" : NULL;
    }

    add_hit_note(notes, c->target, 1, !late, now);

    return late ? "late" : NULL;
}

void openrac_net_hits_update(gaddr player) {
    if (!g_game) {
        return;
    }

    const int slot = GREF(int32_t, player + g_game->at.slot);

    if (slot < 0 || slot >= ROOM_MAX || !GREF(uint8_t, player + g_game->at.local)) {
        return;
    }

    const uint32_t frame = ++hits.was[slot].frame;

    memcpy(hits.was[slot].at[frame % HISTORY], G(player + g_game->at.place), 3 * sizeof(float));
    hits.credit = 0;

    /* What this player hit since its last claims. */
    for (int i = 0; i < STREAMS; i++) {
        struct stream* s = &hits.streams[i];
        const int64_t now = openrac_net_ms();

        if (s->waiting && s->claim.shooter == slot && now - s->sent_ms >= STREAM_MS) {
            send_stream(s, now);
        }
    }

    unsigned still = 0;
    int vehicle_hit = 0, by = 0;

    for (unsigned i = 0; i < hits.count; i++) {
        const struct claim c = hits.pending[i];
        const int from = c.shooter << 8 | c.weapon;

        /* The game keeps only the strongest hit of a frame. A player is safe for a while after it
         * anyway. A vehicle is not, so the next claim waits for the next frame, unless it is of the
         * same shot: a shotgun hits twice from close by. */
        const int waits =
            vehicle_hit && c.what & CLAIM_VEHICLE && (from != by || !row_of(c.weapon)->pellets);

        if (c.target != slot || waits) {
            hits.pending[still++] = c;
            continue;
        }

        const gaddr shooter = g_game->player(c.shooter);
        const int ago = seen_ago(slot, c.seen);
        const char* refused = judge(&c, player, shooter, ago);

        if (!refused) {
            vehicle_hit |= c.what & CLAIM_VEHICLE;
            by = from;
            hurt(player, shooter, &c);
        }

        if (g_game->told) {
            g_game->told(c.shooter, c.target, c.weapon, c.damage, ago, refused);
        }
    }

    hits.count = still;
}

void openrac_net_hits_credit(gaddr player, gaddr source) {
    if (!g_game) {
        return;
    }

    const int slot = GREF(int32_t, player + g_game->at.slot);

    /* The shooter's body does not say which weapon it was. */
    if (hits.credit && source == hits.credit && slot >= 0 && slot < ROOM_MAX) {
        GREF(int32_t, player + g_game->at.weapon) = hits.credit_weapon[slot];
    }
}
