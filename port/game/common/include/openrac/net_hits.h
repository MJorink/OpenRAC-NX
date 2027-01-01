/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Direct hits between players on different consoles: the shooter's console says what it hit, the
 * target's console checks that and does the damage. For Up Your Arsenal's and Deadlocked's damage
 * queue, which are alike; Up Your Arsenal still has its own copy (mp_hits.c). Game thread only. */
#ifndef OPENRAC_NET_HITS_H
#define OPENRAC_NET_HITS_H

#include <stddef.h>
#include <stdint.h>

#include "openrac/guest.h"
#include "openrac/net_state.h"

/* A claim's bytes, and the weapon numbers one can have (the game's own, of what hit a player). */
#define OPENRAC_NET_CLAIM 52
#define OPENRAC_NET_WEAPONS 16

/* A weapon whose hits the shooter decides. All 0: the target does. */
struct openrac_net_weapon {
    int burst, rate; /* claims at once, and a second */
    int stream;      /* it hits on every frame */
    int swing;       /* one swing is one hit */
    int pellets;     /* one shot can hit a vehicle more than once */
    float reach;     /* no further than this, 0 for any */
};

struct openrac_net_hits_game {
    /* Fields of a player, then of a vehicle. */
    struct {
        gaddr place, local, attacker, weapon, moby, vehicle, slot;
        gaddr vehicle_moby, driver, gunner;
    } at;

    struct openrac_net_weapon weapon[OPENRAC_NET_WEAPONS];
    uint32_t flags; /* what the hits of these weapons can have in their flags */

    int (*on)(void);                           /* whether every console of the room claims */
    gaddr (*player)(int slot);                 /* the loaded map's player, or 0 */
    int32_t (*member)(gaddr player);           /* the console of a remote player, 0 for none */
    float (*damage)(gaddr player, int weapon); /* the most one hit of his can do */
    int (*attack)(gaddr player, gaddr source); /* fills the player's last attacker */
    void (*queue)(gaddr moby, gaddr record);   /* the game's own damage queue */
    void (*send)(int32_t member, const uint8_t* claim, size_t length);
    /* For the log, or NULL: what became of a claim, `refused` NULL when it counts. */
    void (*told)(int shooter, int target, int weapon, float damage, int ago, const char* refused);
};

/* The game, before anything else here. */
void openrac_net_hits_game(const struct openrac_net_hits_game* game);

/* Damage of `source` is about to be queued for `moby`. Returns nonzero when the game shall go on
 * with it, or 0 when the shooter's console decides about it. */
int openrac_net_hits_queue(gaddr moby, gaddr record);

/* The same for a hit given in pieces: `push` is a vector. */
int openrac_net_hits_add(gaddr moby, gaddr source, int flags, gaddr push, float damage);

/* Once a frame, before the player's update: remembers where a local player is and does the damage
 * of the claims that came for it. */
void openrac_net_hits_update(gaddr player);

/* The game has just filled the player's last attacker from `source`. */
void openrac_net_hits_credit(gaddr player, gaddr source);

/* A claim from another console. Its sender is checked already. */
void openrac_net_hits_receive(const uint8_t* body, size_t length);

/* Whether a claim is well formed. The first two bytes are the target's slot and the shooter's. */
int openrac_net_hits_valid(const uint8_t* body, size_t length);

/* Forgets everything: another match. */
void openrac_net_hits_reset(void);

#endif
