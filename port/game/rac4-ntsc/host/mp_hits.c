/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The shooter's console decides about direct hits (common/net/hits.c), as in Up Your Arsenal's
 * online mode: the OmniWrench, the Dual Vipers and the Magma Cannon. The Fusion Rifle's own shot says
 * whom it hit, and what explodes stays with the target.
 *
 * Game: func_00474488 queues a hit from a record and func_00474580 one in pieces; func_005185D0 takes
 * it out of the queue in the player's update, and leaves it alone for a player of another console.
 * func_00517BB0 finds whose hit it was and with which weapon. A mod's hook on the first runs after
 * the port has decided. */
#include "mp_net.h"
#include "openrac/net_hits.h"
#include "rac4_game.h"

void func_00474488__hooked(gaddr moby, gaddr record);
void func_00474580__game(
    gaddr moby, int source, int flags, __int128 place, __int128 push, float damage
);
int func_005185D0__hooked(gaddr hero, int apply);
int func_00517BB0__game(gaddr player, gaddr moby, int keep);
float func_00548478(int inventory, int weapon, int part, int level);

#define HERO_INVENTORY 0x26E4u
#define HERO_LEVEL 0x2FB0u
#define HERO_NET 0x2F28u

/* The weapons' numbers (0x003DF150), which are also those of what hit a player. */
enum {
    WRENCH = 1,
    VIPERS = 2,
    MAGMA_CANNON = 3
};

/* The game sets these for the three, with every omega mod (func_L01_003F3928, func_L01_00460530):
 * 1 a hit, 0x20 to 0x400 and 0x800000 the mods, 0x800 and 0x8000 what it may break. */
#define FLAGS 0x0081FDE1u
/* Alpha mods and a hit's own spread, over what the weapon's level gives. */
#define MOST_OVER 3.0f
/* The wrench has no level: a hit takes half of a player's health at most. */
#define WRENCH_MOST 50.0f

static int on(void) {
    const struct mp_client* c = rac4_mp_client();

    return c && c->room.in && c->state.repeats && c->state.match.generation;
}

/* A client's number and one, as 0 is nobody. */
static int32_t member(gaddr hero) {
    const gaddr link = GREF(gaddr, hero + HERO_NET);
    const int client = link ? GREF(int32_t, link) : -1;

    return mp_client_member_at(rac4_mp_client(), client) ? client + 1 : 0;
}

static float damage(gaddr hero, int weapon) {
    if (weapon == WRENCH) {
        return WRENCH_MOST;
    }

    const int inventory = GREF(int32_t, hero + HERO_INVENTORY);

    return inventory
               ? MOST_OVER * func_00548478(inventory, weapon, 0, GREF(int32_t, hero + HERO_LEVEL))
               : 0;
}

static int attack(gaddr hero, gaddr source) {
    return func_00517BB0__game(hero, source, 0);
}

static void send(int32_t to, const uint8_t* claim, size_t size) {
    mp_client_send(rac4_mp_client(), MP_RELIABLE, to - 1, CHANNEL_HIT_CLAIM, claim, size);
}

const struct openrac_net_hits_game mp_hits_game = {
    .at =
        {.place = 0xA0,
         .local = 0x266D,
         .attacker = 0x2E78,
         .weapon = 0x2E7C,
         .moby = 0x2EF0,
         .vehicle = 0x2EF4,
         .slot = 0x2F10,
         .vehicle_moby = 0x2B0,
         .driver = 0x2B8,
         .gunner = 0x2BC},
    .weapon =
        {[WRENCH] = {.burst = 24, .rate = 45, .stream = 1, .swing = 1, .reach = 10},
         [VIPERS] = {.burst = 16, .rate = 24},
         [MAGMA_CANNON] = {.burst = 24, .rate = 24, .pellets = 1}},
    .flags = FLAGS,
    .on = on,
    .player = mp_hero,
    .member = member,
    .damage = damage,
    .attack = attack,
    .queue = func_00474488__hooked,
    .send = send,
};

void func_00474488(gaddr moby, gaddr record) {
    if (openrac_net_hits_queue(moby, record)) {
        func_00474488__hooked(moby, record);
    }
}

void func_00474580(
    gaddr moby, int source, int flags, __int128 place, __int128 push, float strength
) {
    GFRAME(at, 16);
    GREF(__int128, at) = push;

    if (openrac_net_hits_add(moby, (gaddr)source, flags, at, strength)) {
        func_00474580__game(moby, source, flags, place, push, strength);
    }
}

int func_00517BB0(gaddr hero, gaddr moby, int keep) {
    const int result = func_00517BB0__game(hero, moby, keep);

    openrac_net_hits_credit(hero, moby);

    return result;
}

/* A hit on a player who is dead already leaves the kill to whom it was: the message about it goes
 * out ticks later. */
int func_005185D0(gaddr hero, int apply) {
    const int dead = on() && !(GREF(float, hero + HERO_HEALTH) > 0);
    const int32_t attacker = GREF(int32_t, hero + mp_hits_game.at.attacker);
    const int32_t weapon = GREF(int32_t, hero + mp_hits_game.at.weapon);
    const int hit = func_005185D0__hooked(hero, apply);

    if (dead) {
        GREF(int32_t, hero + mp_hits_game.at.attacker) = attacker;
        GREF(int32_t, hero + mp_hits_game.at.weapon) = weapon;
    }

    return hit;
}
