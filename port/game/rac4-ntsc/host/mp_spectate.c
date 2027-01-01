/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A player who is out of a match for good (no respawns, or none left) watches the others: the living
 * of his team, or anybody when none is left. On the disc his camera stays at his body until the end.
 *
 * The camera of a console's player reads a record his hero writes each tick (0x00513018), so the hero
 * of the player he watches writes it instead: the same camera behind another body. His own pad stays in
 * it, and he can look around. L1 and R1 go through the others. */
#include <stdio.h>
#include <string.h>

#include "mp_chat.h"
#include "mp_front_parts.h"
#include "mp_net.h"
#include "mp_wide.h"
#include "mpui/words.h"
#include "openrac/game_host.h"
#include "rac4_game.h"

#define RULES 0x0021DFF0u
#define RULES_TEAMS 0x22u
#define RULES_RESPAWN 0x24u /* seconds, below 0: nobody comes back */
#define HERO_RESPAWN 0x3B2u /* ticks until he comes back, below 0: he does not */
#define HERO_TEAM 0x2F14u
#define HERO_CAMERA HERO_SEAT /* where he writes what his camera reads */
#define CAMERA_PAD (0x150u + 0x134u)
#define STATE_GONE 0x9B
#define MATCH_OVER (0x00354630u + 0x64u)

#define PAD_PRESSED 0x1A4u
#define PAD_L1 0x4
#define PAD_R1 0x8
#define NAME_BYTES 16

/* The body and the scores first, then the others; and how long a watched player's own end is shown. */
#define FIRST_MS 4000
#define LAST_MS 2000

void func_00513018__game(gaddr hero);
void func_0043D780(int local, int cut);

static struct {
    int64_t out;    /* since when he is out, 0: he is not */
    int64_t fallen; /* since when the watched player is dead */
    int target;     /* slot + 1 of the watched one, 0 for none */
} w[2];

int rac4_out_of_match(gaddr hero) {
    const gaddr rules = GREF(gaddr, RULES);

    return hero != 0 && rules != 0 && !(GREF(float, hero + HERO_HEALTH) > 0)
           && RAC4_HERE(int32_t, MATCH_OVER) == 0
           && (GREF(int16_t, hero + HERO_RESPAWN) < 0 || GREF(int8_t, rules + RULES_RESPAWN) < 0);
}

int rac4_watched(int local) {
    const gaddr own = rac4_local_hero(local);

    if (local >= 0 && local < 2 && w[local].target != 0) {
        return w[local].target - 1;
    }

    return own != 0 ? GREF(int32_t, own + HERO_PLAYER) : -1;
}

static int living(gaddr hero) {
    return hero != 0 && GREF(int32_t, hero + HERO_STATE) != STATE_GONE
           && GREF(float, hero + HERO_HEALTH) > 0;
}

/* The next living player `by` places on from slot `from`, of the team alone if `team` is one. */
static int next_living(gaddr own, int from, int by, int team) {
    const int slots = mp_wide_slots();

    for (int i = 1; i <= slots; i++) {
        const int slot = ((from + by * i) % slots + slots) % slots;
        const gaddr hero = rac4_match_hero(slot);

        if (hero != own && living(hero) && (team < 0 || GREF(int32_t, hero + HERO_TEAM) == team)) {
            return slot;
        }
    }

    return -1;
}

static int choose(gaddr own, int from, int by) {
    const int teams = GREF(uint8_t, GREF(gaddr, RULES) + RULES_TEAMS) != 0;
    const int mate = teams ? next_living(own, from, by, GREF(int32_t, own + HERO_TEAM)) : -1;

    return mate >= 0 ? mate : next_living(own, from, by, -1);
}

/* Turns the camera to a slot, -1 for his own hero, at once. */
static void watch(int local, int slot) {
    if (w[local].target != slot + 1) {
        w[local].target = slot + 1;
        w[local].fallen = 0;
        func_0043D780(local, 1);
    }
}

static void tell(int slot) {
    uint8_t raw[NAME_BYTES + 1] = {0};
    char name[3 * NAME_BYTES + 1], line[129], all[192];

    memcpy(raw, G(mp_wide_at(WIDE_GS_NAMES, slot)), NAME_BYTES);
    rac4_front_utf8(name, sizeof name, raw);
    openrac_say_with(line, sizeof line, "Watching {0}", (const char* const[]){name, NULL});
    snprintf(all, sizeof all, "%s   %s", line, openrac_say("L1 / R1: change player"));
    rac4_match_message(rac4_match_text(all), 5);
}

static void update(int local, int64_t now) {
    const gaddr own = rac4_local_hero(local);

    if (rac4_match_settings() == 0 || !rac4_out_of_match(own)) {
        /* He is back, or the match is over: the game's own camera again. */
        if (own != 0 && w[local].target != 0) {
            watch(local, -1);
        }

        memset(&w[local], 0, sizeof w[local]);
        return;
    }
    if (w[local].out == 0) {
        w[local].out = now;
    }
    if (now - w[local].out < FIRST_MS) {
        return;
    }

    const int at = rac4_watched(local);
    const gaddr pad = GREF(gaddr, own + HERO_PAD);
    const int pressed =
        pad != 0 && !openrac_online.hud.editor[local].open && GREF(int32_t, GAME_MODE) == MODE_PLAY
            ? GREF(int32_t, pad + PAD_PRESSED)
            : 0;
    int next = w[local].target - 1;

    if (next < 0 || (pressed & PAD_R1) != 0) {
        next = choose(own, at, 1);
    } else if ((pressed & PAD_L1) != 0) {
        next = choose(own, at, -1);
    } else if (living(rac4_match_hero(next))) {
        w[local].fallen = 0;
    } else if (w[local].fallen == 0) {
        w[local].fallen = now;
    } else if (now - w[local].fallen > LAST_MS || rac4_match_hero(next) == 0) {
        next = choose(own, at, 1);
    }

    watch(local, next);

    if (next >= 0) {
        tell(next);
    }
}

void rac4_spectate_tick(void) {
    const struct mp_client* c = rac4_mp_client();

    if (c == NULL || !openrac_online.match || !rac4_match_map()) {
        memset(w, 0, sizeof w);
        return;
    }

    for (int local = 0; local < c->locals && local < 2; local++) {
        update(local, openrac_net_ms());
    }
}

/* 0x00513018: a hero writes what his camera reads of him. */
void func_00513018(gaddr hero) {
    const int local = GREF(uint8_t, hero + HERO_LOCAL) != 0 ? GREF(uint8_t, hero + 0x2FEAu) : 2;
    const gaddr other = local < 2 && w[local].target != 0 && rac4_match_map()
                            ? rac4_match_hero(w[local].target - 1)
                            : 0;
    const gaddr camera = GREF(gaddr, hero + HERO_CAMERA);

    if (other == 0 || other == hero || camera == 0) {
        func_00513018__game(hero);
        return;
    }

    const gaddr kept = GREF(gaddr, other + HERO_CAMERA);

    GREF(gaddr, other + HERO_CAMERA) = camera;
    func_00513018__game(other);
    GREF(gaddr, other + HERO_CAMERA) = kept;
    GREF(gaddr, camera + CAMERA_PAD) = GREF(gaddr, hero + HERO_PAD);
}
