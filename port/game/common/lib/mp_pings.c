/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Team markers are scoped to a server generation, a settings map and a local seat.
 * Nothing here registers a game object, touches the room's messages or uses UDP. */
#include "mp_pings.h"

#include <string.h>

#include "openrac/game_host.h"
#include "openrac/net_wire.h"

enum {
    PING_CANCEL = 4,
    PING_LOCALS = 2
};

typedef openrac_net_reader reader;

static const mp_ping_game* ping_rules;

void mp_ping_use(const mp_ping_game* game) {
    ping_rules = game;
}

static struct {
    uint32_t generation;
    int map, overlay;
    uint8_t next;
    PingMarker live[PING_SLOTS * PING_LIMIT];
} pings;

static void ping_log(const char* event, int32_t session, int slot, int id) {
    if (ping_rules->logging()) {
        ping_rules->log(event, session, slot, id, pings.generation, pings.map);
    }
}

void mp_ping_clear(void) {
    memset(&pings, 0, sizeof pings);
    memset(&openrac_online.ping, 0, sizeof openrac_online.ping);
}

static int ping_slot(int32_t session, int local) {
    for (int i = 0; i < PING_SLOTS; i++) {
        const struct openrac_online_seat* seat = openrac_online.seats + i;
        if (seat->session == session && seat->local == local) {
            return i;
        }
    }
    return -1;
}

void mp_ping_forget(int32_t session, int local) {
    const int slot = ping_slot(session, local);
    if (slot >= 0) {
        memset(pings.live + slot * PING_LIMIT, 0, PING_LIMIT * sizeof(PingMarker));
    }
}

/* A shared display must have a complete single-team roster. */
static int ping_team(void) {
    if (!pings.generation || !openrac_online.active || !ping_rules->shows(pings.map)
        || !ping_rules->ready(openrac_online.host)) {
        return -1;
    }
    const int32_t self = ping_rules->session();
    const int first = ping_slot(self, 0);
    if (first < 0) {
        return -1;
    }
    const int team = openrac_online.seats[first].team;
    const int second = ping_slot(self, 1);
    return (ping_rules->locals() == 2) == (second >= 0)
                   && (second < 0 || openrac_online.seats[second].team == team)
               ? team
               : -1;
}

static void ping_expire(int64_t now) {
    for (int i = 0; i < PING_SLOTS * PING_LIMIT; i++) {
        PingMarker* m = pings.live + i;
        if (m->id && now >= m->expires) {
            ping_log("expire", m->session, i / PING_LIMIT, m->id);
            m->id = 0;
        }
    }
}

void mp_ping_tick(void) {
    if (!pings.generation) {
        return;
    }
    const int overlay = ping_rules->program();
    if (pings.overlay && pings.overlay != overlay) {
        mp_ping_clear();
    }
    if (ping_team() < 0) {
        memset(&openrac_online.ping, 0, sizeof openrac_online.ping);
        memset(pings.live, 0, sizeof pings.live);
        return;
    }
    pings.overlay = overlay;
    openrac_online.ping.players = (1u << ping_rules->locals()) - 1;
    ping_expire(ping_rules->now());
}

/* A short server-only announcement acknowledges the HELLO bit. Keep it through
 * initial loading, when PARTY_INFO may still be waiting for a DME callback. */
static void ping_announce(reader r) {
    const uint32_t generation = (uint32_t)openrac_net_read_i32(&r);
    const int map = openrac_net_read_u8(&r);
    if (pings.generation == generation && pings.map == map) {
        return;
    }
    mp_ping_clear();
    if (generation && map >= ping_rules->first_map && map <= ping_rules->last_map
        && openrac_online.host) {
        pings.generation = generation;
        pings.map = map;
    }
    ping_log("generation", ping_rules->session(), -1, 0);
}

static int ping_audible(int32_t session, int local, int team) {
    for (int i = 0; i < openrac_online.count; i++) {
        const struct openrac_chat_member* member = openrac_online.members + i;
        if (member->session == session) {
            return !(ping_rules->silenced && ping_rules->silenced(session)) && member->team == team
                   && !(member->ping_muted & (1u << local));
        }
    }
    return 0;
}

/* The sender also waits for the authoritative echo. Rejected attempts never
 * leave an unconfirmed marker, or start a local cooldown. */
void mp_ping_take(reader r) {
    if (r.n == 5) {
        ping_announce(r);
        return;
    }
    if (r.n != 16) {
        ping_log("drop=size", 0, -1, 0);
        return;
    }
    const int32_t session = openrac_net_read_i32(&r);
    const uint32_t generation = (uint32_t)openrac_net_read_i32(&r);
    const int id = openrac_net_read_u8(&r);
    const int flags = openrac_net_read_u8(&r);
    const int local = flags >> 3;
    const int slot = ping_slot(session, local);
    const int team = ping_team();
    if (generation != pings.generation || local >= PING_LOCALS || !id || session <= 0 || slot < 0
        || team < 0 || openrac_online.seats[slot].team != team
        || !ping_audible(session, local, team)) {
        ping_log("drop=audience", session, slot, id);
        return;
    }
    PingPoint point;
    for (int i = 0; i < 3; i++) {
        point.xyz[i] = (uint16_t)openrac_net_read_u16(&r);
        if (point.xyz[i] > 1024 * PING_SCALE) {
            ping_log("drop=point", session, slot, id);
            return;
        }
    }
    const int64_t now = ping_rules->now();
    ping_expire(now);
    PingMarker* oldest = pings.live + slot * PING_LIMIT;
    for (int i = 0; i < PING_LIMIT; i++) {
        PingMarker* m = pings.live + slot * PING_LIMIT + i;
        if (m->id == id) {
            if (flags & PING_CANCEL) {
                m->id = 0;
                ping_log("cancel", session, slot, id);
            }
            return;
        }
        if (oldest->id && (!m->id || m->expires < oldest->expires)) {
            oldest = m;
        }
    }
    /* Arrival jitter can compress six seconds of server time. Retire the oldest
     * at the fourth confirmed add even if the local expiry is slightly later. */
    if (!(flags & PING_CANCEL)) {
        *oldest = (PingMarker){point, session, id, flags & 3, now + PING_LIFE_MS};
        ping_log("add", session, slot, id);
    }
}

static int same_spot(PingPoint a, PingPoint b) {
    int64_t distance = 0;
    for (int i = 0; i < 3; i++) {
        const int64_t d = (int)a.xyz[i] - (int)b.xyz[i];
        distance += d * d;
    }
    return distance <= PING_SCALE * PING_SCALE;
}

void mp_ping_put(int local, int slot, int kind, PingPoint point) {
    const int32_t self = ping_rules->session();
    if (!++pings.next) {
        ++pings.next;
    }
    int id = pings.next;
    int flags = kind;
    for (int i = 0; i < PING_LIMIT; i++) {
        const PingMarker* m = pings.live + slot * PING_LIMIT + i;
        if (m->id && same_spot(m->point, point)) {
            id = m->id;
            flags = m->kind | PING_CANCEL;
            point = m->point;
            break;
        }
    }
    uint8_t body[12];
    size_t length = 0;
    openrac_net_put_i32(body, &length, (int32_t)pings.generation);
    openrac_net_put_u8(body, &length, id);
    openrac_net_put_u8(body, &length, flags | (local << 3));
    for (int i = 0; i < 3; i++) {
        openrac_net_put_u8(body, &length, point.xyz[i] >> 8);
        openrac_net_put_u8(body, &length, point.xyz[i] & 255);
    }
    if (!ping_rules->send(body, length)) {
        ping_log("drop=link", self, slot, 0);
        return;
    }
    ping_log(flags & PING_CANCEL ? "send-cancel" : "send-add", self, slot, id);
}

void mp_ping_missed(int slot) {
    ping_log("drop=miss", ping_rules->session(), slot, 0);
}

const PingMarker* mp_ping_marks(int local, int* slot) {
    if ((unsigned)local >= PING_LOCALS || !(openrac_online.ping.players & (1u << local))
        || ping_rules->program() != pings.overlay || ping_team() < 0) {
        return NULL;
    }
    *slot = ping_slot(ping_rules->session(), local);
    if (*slot < 0) {
        return NULL;
    }
    ping_expire(ping_rules->now());
    return pings.live;
}

int mp_ping_released(int local) {
    const int choice = openrac_online.ping.release[local];
    openrac_online.ping.release[local] = 0;
    return choice > 0 && choice <= PING_KINDS ? choice : 0;
}
