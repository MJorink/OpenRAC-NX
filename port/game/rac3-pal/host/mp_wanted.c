/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Whose movement this console wants 60 times a second (openrac/net_state.h). In a large room most
 * players are far away or behind: theirs may come 15 times a second. */
#include "mp_net_internal.h"

#define PLAYER_PLACE 0xA0u
#define PLAYER_YAW 0xB8u
#define PLAYER_IS_LOCAL 0x1A14u
#define PLAYER_FLAG 0x251Cu /* the flag it carries, or 0 */
#define PLAYER_NET 0x2558u  /* its console's client number is the first word there */
#define VIEW 0.5f           /* the cosine of how far to the side a player still shows */

void mp_net_fought(int client) {
    if (client >= 0 && client < ROOM_MAX) {
        dme.fought |= 1u << client;
    }
}

/* What the player `other` is to this console's player `own`: how far, and whether in front. */
static void look_at(gaddr own, gaddr other, struct openrac_net_interest* of) {
    const float* a = &GREF(float, own + PLAYER_PLACE);
    const float* b = &GREF(float, other + PLAYER_PLACE);
    const float x = b[0] - a[0], y = b[1] - a[1], z = b[2] - a[2];
    const float flat = x * x + y * y, far = sqrtf(flat + z * z);
    const float yaw = GREF(float, own + PLAYER_YAW);

    of->seen |= x * cosf(yaw) + y * sinf(yaw) > VIEW * sqrtf(flat);

    if (!(far >= of->distance)) {
        of->distance = far;
    }
}

/* Select the remote consoles to hear at full rate for both local views. */
uint32_t mp_net_wanted(void) {
    struct openrac_net_interest of[ROOM_MAX] = {0};
    gaddr player[ROOM_MAX], local[ROOM_MAX];
    int players = 0, locals = 0;

    /* Count all players, including both local heroes in split screen. */
    for (int slot = 0; slot < ROOM_MAX; slot++) {
        player[slot] = mp_net_map_player(slot);
        players += player[slot] != 0;

        /* Find the local views once for all remote players. */
        if (player[slot] && GREF(uint8_t, player[slot] + PLAYER_IS_LOCAL)) {
            local[locals++] = player[slot];
            player[slot] = 0;
        }
    }

    /* One remote client can own two heroes. */
    for (int slot = 0; slot < ROOM_MAX; slot++) {
        const gaddr net = player[slot] ? GREF(gaddr, player[slot] + PLAYER_NET) : 0;
        const int client = net ? GREF(int32_t, net) : -1;

        /* Skip local slots and heroes without a client yet. */
        if (client < 0 || client >= ROOM_MAX) {
            continue;
        }

        struct openrac_net_interest* o = &of[client];

        /* A console with two players is as near as the nearer one. */
        o->distance = o->there ? o->distance : INFINITY;
        o->there = 1;
        o->urgent |= GREF(gaddr, player[slot] + PLAYER_FLAG) || dme.fought >> client & 1;

        /* Either view may need the player. */
        for (int own = 0; own < locals; own++) {
            look_at(local[own], player[slot], o);
        }
    }

    dme.fought = 0;

    return openrac_net_wanted_update(&dme.wanted, of, ROOM_MAX, players, mp_net_host_ms());
}
