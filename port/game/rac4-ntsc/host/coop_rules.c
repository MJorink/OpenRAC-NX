/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Three and four heroes in the campaign (coop_heroes.h): what the levels' code asks about the first and the
 * second hero, for the others. Called from the game's code as port/trespasser/translator/csource/rac4_campaign.py edits it. With
 * two heroes each gives the answer that leaves the disc's as it is. */
#include "coop_heroes.h"
#include "rac4_game.h"

/* The game's tick counter of the level. */
#define LEVEL_TICKS 0x0021DDB8u

/* A moby's place. */
#define MOBY_POSITION 0x10u

/* Control Level's boss: the two heroes he goes for, and their mobys. */
#define BOSS_FIRST 0x280u
#define BOSS_SECOND 0x284u
#define BOSS_FIRST_MOBY 0x1C4u
#define BOSS_SECOND_MOBY 0x1C8u

/* Whether the third or the fourth hero has health: then a fight is not lost with the first two. */
int game_coop_extra_up(void) {
    for (int slot = 2; rac4_coop_wide() && slot < rac4_coop_heroes(); slot++) {
        if (GREF(float, rac4_coop_hero(slot) + HERO_HEALTH) > 0.0f) {
            return 1;
        }
    }

    return 0;
}

/* The third or fourth hero whose moby this is, 1 for any other. */
int game_coop_slot_of(gaddr moby) {
    for (int slot = 2; rac4_coop_wide() && slot < rac4_coop_heroes(); slot++) {
        if (GREF(gaddr, rac4_coop_hero(slot) + HERO_MOBY) == moby) {
            return slot;
        }
    }

    return 1;
}

/* The first hero whose bit in `mask` is `bit`. The caller has seen that there is one. */
int game_coop_slot_in(int mask, int bit) {
    int slot = 0;

    while (slot < COOP_HEROES_MOST - 1 && (mask >> slot & 1) != bit) {
        slot++;
    }

    return slot;
}

/* The hero an enemy hunts when not the first: the second, or in turn, two seconds each, one who is up. */
int game_coop_hunted(void) {
    const int others = rac4_coop_heroes() - 1;

    if (!rac4_coop_wide()) {
        return 1;
    }

    const int turn = (int)(RAC4_HERE(uint32_t, LEVEL_TICKS) / 120u % (uint32_t)others);

    for (int i = 0; i < others; i++) {
        const int slot = 1 + (turn + i) % others;

        if (rac4_coop_up(rac4_coop_hero(slot))) {
            return slot;
        }
    }

    return 1;
}

/* The hero nearest to `moby` on the ground, of those who are up; of two as near the later, as the disc. */
int game_coop_nearest(gaddr moby) {
    int nearest = 0;
    float least = 0.0f;

    for (int slot = 0, found = 0; slot < rac4_coop_heroes(); slot++) {
        const gaddr hero = rac4_coop_hero(slot), at = GREF(gaddr, hero + HERO_MOBY) + MOBY_POSITION;
        const float x = GREF(float, at) - GREF(float, moby + MOBY_POSITION);
        const float y = GREF(float, at + 4u) - GREF(float, moby + MOBY_POSITION + 4u);
        const float far = x * x + y * y;

        if (rac4_coop_up(hero) && (!found || far <= least)) {
            found = 1;
            least = far;
            nearest = slot;
        }
    }

    return nearest;
}

/* Control Level's boss picks whom he goes for: the disc changes the two about at each call. Of more it is
 * the next one up after the last, and the next after him. Returns 0 with two, whom the disc's code picks. */
int game_coop_boss(gaddr vars) {
    const int heroes = rac4_coop_heroes();

    if (!rac4_coop_wide()) {
        return 0;
    }

    const gaddr last = GREF(gaddr, vars + BOSS_FIRST);
    gaddr picked[2] = {0, 0};
    int from = heroes - 1, count = 0;

    for (int slot = 0; slot < heroes; slot++) {
        if (rac4_coop_hero(slot) == last) {
            from = slot;
        }
    }

    for (int i = 1; i <= heroes && count < 2; i++) {
        const gaddr hero = rac4_coop_hero((from + i) % heroes);

        if (rac4_coop_up(hero)) {
            picked[count++] = hero;
        }
    }

    if (count == 0) {
        picked[0] = rac4_coop_hero(0);
    }

    GREF(gaddr, vars + BOSS_FIRST) = picked[0];
    GREF(gaddr, vars + BOSS_SECOND) = picked[1];
    GREF(gaddr, vars + BOSS_FIRST_MOBY) = GREF(gaddr, picked[0] + HERO_MOBY);
    GREF(gaddr, vars + BOSS_SECOND_MOBY) = picked[1] != 0 ? GREF(gaddr, picked[1] + HERO_MOBY) : 0;
    return 1;
}
