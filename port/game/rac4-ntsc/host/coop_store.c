/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Campaign seats 2 and 3. Like rac3-pal/host/mp_wide.c, leave the original rows in place.
 * The campaign transfers translated statics and their site map on join, but skips ordinary
 * host statics. Resolve the site again even on restore into a different allocator history. */
#include "coop_store.h"

#include <stdio.h>
#include <string.h>

#include "rac4_game.h"

#define STAT_BASE 0x0020B480u
#define STAT_BYTES 0x2A0u

enum {
    HISTORY = 1, WEAPON, START, STATS, COMPARE, BACKUP, KILLS, RESULTS, PAD_ROWS, BOLT_ROWS,
    PREVIOUS, RATIO, TURRETS, BAG, HELD, PICKUP, BANKS,
};

/* These ids and sizes are part of the snapshot. Global pairs precede the per-object pairs. */
static const uint16_t bytes[] = {
    [HISTORY] = 0x220,
    [WEAPON] = 8,
    [START] = 2,
    [STATS] = 2 * STAT_BYTES,
    [COMPARE] = 2 * STAT_BYTES,
    [BACKUP] = 2 * STAT_BYTES + 10,
    [KILLS] = 8,
    [RESULTS] = 12,
    [PAD_ROWS] = 2 * 0x64,
    [BOLT_ROWS] = 2 * 0x50,
    [PREVIOUS] = 8,
    [RATIO] = 8,
    [TURRETS] = 8,
    [BAG] = 0x80,
    [HELD] = 8,
    [PICKUP] = 8,
    [BANKS] = COOP_BANKS * 0x10,
};

static int seats(void) {
    const gaddr count = GREF(gaddr, 0x0021DDA4u);
    if (!count || count > GUEST_RAM_SIZE - 4 || (count & 3)) {
        return 0;
    }
    const int n = GREF(int, count);
    return (n == 3 || n == 4) && !RAC4_HERE(int, MULTIPLAYER) && RAC4_HERE(int, COOPERATIVE) == 1
               ? n
               : 0;
}

/* High word identifies the table. The low word is the guest owner, zero for global tables. */
static gaddr extra(unsigned table, gaddr owner) {
    int fresh;
    const uint64_t key = UINT64_C(0x5243340000000000) | ((uint64_t)table << 32) | owner;
    const gaddr at = openrac_guest_static_site(bytes[table], key, &fresh);
    if (fresh) {
        memset(G(at), 0, bytes[table]);
    }
    return at;
}

static gaddr owned(gaddr base, int slot, unsigned table, gaddr owner) {
    const unsigned stride = bytes[table] / 2;
    const int n = seats();
    if ((unsigned)slot < 2 || !n) {
        return base + (unsigned)slot * stride;
    }
    if ((unsigned)slot >= (unsigned)n) {
        return 0;
    }
    return extra(table, owner) + (unsigned)(slot - 2) * stride;
}

static gaddr row(gaddr base, int slot, unsigned table) {
    return owned(base, slot, table, 0);
}

gaddr game_coop_history(gaddr base, int slot) {
    return row(base, slot, HISTORY);
}

gaddr game_coop_pad_row(gaddr base, int slot) {
    return row(base, slot, PAD_ROWS);
}

gaddr game_coop_bolt_row(gaddr base, int slot) {
    return row(base, slot, BOLT_ROWS);
}

gaddr rac4_coop_history(int slot) {
    return game_coop_history(OPENRAC_DATA(0x00242080u), slot);
}

/* 00464980 runs after the campaign count is latched and before hero construction.
 * Claim all global pairs in order. Existing sites (including restored progress) survive. */
void game_coop_prepare(void) {
    if (!seats()) return;
    for (unsigned table = HISTORY; table <= BOLT_ROWS; ++table) {
        (void)extra(table, 0);
    }
    (void)extra(BANKS, 0);
}

gaddr rac4_coop_banks(void) {
    return extra(BANKS, 0);
}

/* The two checkpoint records are discarded together on level initialization. */
void game_coop_level(void) {
    if (seats()) {
        memset(G(rac4_coop_history(2)), 0, bytes[HISTORY]);
    }
}

int game_coop_limit(int original) {
    const int n = seats();
    return n ? n : original;
}

gaddr game_coop_weapon(gaddr base, int slot) {
    return row(base, slot, WEAPON);
}

gaddr game_coop_start(gaddr base, int slot) {
    return row(base, slot, START);
}

void game_coop_progress(void) {
    if (seats()) {
        memset(G(extra(STATS, 0)), 0, bytes[STATS]);
        memset(G(extra(WEAPON, 0)), 0, bytes[WEAPON]);
        memset(G(extra(START, 0)), 0, bytes[START]);
    }
}

/* 005271E8 walks four unlocks at +29. Its two moving pointers into +27 and the
 * remembered words must stop before the next fields, even on iteration three. */
int game_coop_forget(gaddr weapons, gaddr starts, int item) {
    const int n = seats();
    for (int i = 0; i < n; ++i) {
        const gaddr word = game_coop_weapon(weapons, i);
        const gaddr byte = game_coop_start(starts, i);
        if (GREF(int, word) == item) GREF(int, word) = 2;
        if (GREF(uint8_t, byte) == item) GREF(uint8_t, byte) = 2;
    }
    return n != 0;
}

gaddr game_coop_stats(gaddr base, int slot) {
    return row(base, slot, STATS);
}

int game_coop_stat_slot(int slot) {
    const int n = seats();
    return n ? (unsigned)slot < (unsigned)n : slot < 2;
}

void game_coop_compare(void) {
    const int n = seats();
    if (n) {
        memcpy(G(extra(COMPARE, 0)), G(game_coop_stats(STAT_BASE, 2)),
               (unsigned)(n - 2) * STAT_BYTES);
    }
}

int game_coop_changed(int before, int now) {
    const int n = seats();
    if ((unsigned)before >= STAT_BYTES || (unsigned)now >= STAT_BYTES || ((before | now) & 3)) {
        return 0;
    }
    for (int i = 2; i < n; ++i) {
        const gaddr old = extra(COMPARE, 0) + (unsigned)(i - 2) * STAT_BYTES;
        if (GREF(int, old + before) != GREF(int, game_coop_stats(STAT_BASE, i) + now)) return 1;
    }
    return 0;
}

int game_coop_sum(gaddr field) {
    const int n = seats();
    unsigned total = 0;
    for (int i = 2; i < n; ++i) {
        total += GREF(unsigned, game_coop_stats(STAT_BASE, i) + (field - STAT_BASE));
    }
    return (int)total;
}

/* The final level temporarily replaces progress with a fresh save. Its original 540-byte
 * stack copy and 3C-byte progress copy stay exactly as they are. */
void game_coop_backup(int restore) {
    const int n = seats();
    if (!n) return;
    const gaddr saved = extra(BACKUP, 0);
    const gaddr live = game_coop_stats(STAT_BASE, 2);
    const gaddr start = game_coop_start(PROGRESS + 0x27, 2);
    const gaddr weapon = game_coop_weapon(0, 2);
    const unsigned size = (unsigned)(n - 2) * STAT_BYTES;
    if (restore) {
        memcpy(G(live), G(saved), size);
        memcpy(G(weapon), G(saved + size), 8);
        memcpy(G(start), G(saved + size + 8), 2);
    } else {
        memcpy(G(saved), G(live), size);
        memcpy(G(saved + size), G(weapon), 8);
        memcpy(G(saved + size + 8), G(start), 2);
    }
}

void game_coop_credit(gaddr base, int slot) {
    const gaddr at = row(base, slot, KILLS);
    if (at) ++GREF(uint32_t, at);
}

void game_coop_clear_kills(void) {
    if (seats()) memset(G(extra(KILLS, 0)), 0, bytes[KILLS]);
}

/* Remember the destination as well, so the shared number formatter can recognize just
 * these two rows. The result words start at page +8, entries at +88, stride 24 hex. */
void game_coop_results(gaddr result) {
    if (seats()) {
        const gaddr copy = extra(RESULTS, 0);
        GREF(gaddr, copy) = result;
        memcpy(G(copy + 4), G(extra(KILLS, 0)), 8);
    }
}

int game_coop_winner(gaddr first, int best) {
    const int n = seats();
    int most = GREF(int, first + 4u * (unsigned)best);
    for (int i = 2; i < n; ++i) {
        const int kills = GREF(int, extra(RESULTS, 0) + 4u * (unsigned)(i - 1));
        if (kills > most) {
            best = i;
            most = kills;
        }
    }
    return best;
}

int game_coop_kill_text(gaddr entry) {
    const int n = seats();
    if (!n) return 0;
    const gaddr copy = extra(RESULTS, 0);
    const gaddr offset = entry - GREF(gaddr, copy) - 0x80u;
    if (offset != 0x24 && offset != 0x48) return 0;
    const int first = offset == 0x24 ? 1 : 2;
    const unsigned value = GREF(unsigned, entry);
    if (first + 2 <= n) {
        const unsigned other = GREF(unsigned, copy + 4u * (unsigned)first);
        snprintf(G(entry + 8), 0x14, "P%d %u  P%d %u", first, value, first + 2, other);
    } else {
        snprintf(G(entry + 8), 0x14, "P%d %u", first, value);
    }
    return 1;
}

/* The guest address of the pair distinguishes both the objective and the field
 * (+8 in the hit counters, +18 in the timed conditions). */
gaddr game_coop_vital(gaddr base, int slot) {
    return owned(base, slot, PREVIOUS, base);
}

static gaddr hero_at(int slot) {
    /* 00510BE8 (006658C0 in Station) indexes the records even when the current
     * view of the ten pointers is restricted to a pair. */
    return OPENRAC_DATA(0x00339500u) + 0x31F0u * (unsigned)slot;
}

void game_coop_sample(gaddr base) {
    const int n = seats();
    for (int i = 2; i < n; ++i) {
        const gaddr hero = hero_at(i);
        GREF(float, game_coop_vital(base, i)) = GREF(float, hero + HERO_HEALTH);
    }
}

int game_coop_damaged(gaddr base) {
    const int n = seats();
    for (int i = 2; i < n; ++i) {
        const gaddr hero = hero_at(i);
        if (GREF(float, hero + HERO_HEALTH) < GREF(float, game_coop_vital(base, i))) {
            return 1;
        }
    }
    return 0;
}

gaddr game_coop_ratio(gaddr base, int slot) {
    return owned(base, slot, RATIO, base);
}

void game_coop_clear_ratios(gaddr base) {
    if (seats()) memset(G(extra(RATIO, base)), 0, bytes[RATIO]);
}

gaddr game_coop_turrets(gaddr base, int slot) {
    return owned(base, slot, TURRETS, base);
}

void game_coop_clear_turrets(gaddr base) {
    if (seats()) memset(G(extra(TURRETS, base)), 0, bytes[TURRETS]);
}

void game_coop_release(gaddr base, int slot) {
    const gaddr count = game_coop_turrets(base, slot);
    if (count && GREF(int, count) > 0) --GREF(int, count);
}

int game_coop_candidate(gaddr base, int slot, int pass) {
    const gaddr count = game_coop_turrets(base, slot);
    if (!count) return 0;
    return seats() ? (unsigned)pass < 2 && GREF(int, count) == pass : GREF(int, count) < 2;
}

int game_coop_lost(gaddr hero) {
    return seats() && (!hero || GREF(float, hero + HERO_HEALTH) <= 0.0f);
}

/* Placed object variables: two sets of 32 shorts, then two pairs of words.
 * The +90 flag belongs to the object. Never move it or the callback argument. */
gaddr game_coop_held(gaddr vars, int slot) {
    return owned(vars + 0x80, slot, HELD, vars);
}

gaddr game_coop_pickup(gaddr vars, int slot) {
    return owned(vars + 0x88, slot, PICKUP, vars);
}

int game_coop_other(gaddr vars, int slot, int item) {
    const int n = seats();
    if (!n) return GREF(int, game_coop_pickup(vars, (slot ^ 1) & 1)) == item;
    for (int i = 0; i < n; ++i) {
        if (i != slot && GREF(int, game_coop_pickup(vars, i)) == item) return 1;
    }
    return 0;
}

int game_coop_bag(gaddr vars, int slot, gaddr hero, int restore) {
    const int n = seats();
    if (!n) return 0; /* Use the original loop for each player, even if they share. */
    if ((unsigned)slot >= (unsigned)n || !hero) return 1;
    const gaddr inventory = GREF(gaddr, hero + HERO_INVENTORY);
    for (int i = 0; i < slot; ++i) {
        const gaddr other = hero_at(i);
        if (GREF(gaddr, other + HERO_INVENTORY) == inventory) return 1;
    }
    const gaddr saved = owned(vars, slot, BAG, vars);
    for (unsigned j = 0; j < 32; ++j) {
        const gaddr amount = inventory + 0xA32 + 0x44 * j;
        if (restore) {
            GREF(uint16_t, amount) = GREF(uint16_t, saved + 2 * j);
        } else {
            GREF(uint16_t, saved + 2 * j) = GREF(uint16_t, amount);
            GREF(uint16_t, amount) = 0;
        }
    }
    return 1;
}
