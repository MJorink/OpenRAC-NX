/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coop_store.h"
#include "rac4_game.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "coop_store:%d: %s\n", __LINE__, #x); exit(1); } } while (0)

uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = GUEST_RAM_SIZE;
gaddr openrac_relocate_low = 0x21E180, openrac_relocate_high = 0x780000;

gaddr openrac_relocate_data(gaddr at) {
    return at + 0x5C00;
}

/* A snapshot includes both the site map and these guest bytes. Put a canary at either end
 * of every allocation, including the records the host module uses internally. */
enum { ARENA = 0x1800000, ROOM = 0x10000, COUNT = 0x10000 };
struct Sites {
    uint64_t key[64];
    gaddr at[64];
    uint32_t size[64], used, end;
};
static struct Sites sites, saved;
static unsigned char checkpoint[ROOM];

gaddr openrac_guest_static_site(uint32_t size, uint64_t key, int* fresh) {
    for (unsigned i = 0; i < sites.used; ++i) {
        if (sites.key[i] == key) {
            CHECK(sites.size[i] == size);
            *fresh = 0;
            return sites.at[i];
        }
    }
    unsigned i = sites.used++;
    CHECK(i < 64);
    sites.key[i] = key;
    sites.size[i] = size;
    sites.at[i] = ARENA + sites.end + 16;
    sites.end += ((size + 15) & ~15u) + 32;
    CHECK(sites.end <= ROOM);
    *fresh = 1;
    return sites.at[i];
}

static void guards(void) {
    for (unsigned i = 0; i < sites.used; ++i) {
        CHECK(GREF(uint8_t, sites.at[i] - 1) == 0xDA);
        CHECK(GREF(uint8_t, sites.at[i] + sites.size[i]) == 0xDA);
    }
}

static void save(void) {
    guards();
    saved = sites;
    memcpy(checkpoint, G(ARENA), ROOM);
}

static void restore(void) {
    guards();
    memset(G(ARENA), 0xDA, ROOM);
    sites = saved;
    memcpy(G(ARENA), checkpoint, ROOM);
    guards();
}

static void start(int n) {
    memset(&sites, 0, sizeof sites);
    memset(G(ARENA), 0xDA, ROOM);
    GREF(gaddr, 0x21DDA4) = COUNT;
    GREF(int, COUNT) = n;
    RAC4_HERE(int, MULTIPLAYER) = 0;
    RAC4_HERE(int, COOPERATIVE) = n > 1;
    game_coop_prepare();
    CHECK(sites.used == (n > 2 ? 11u : 0u));
}

/* Check every byte in each row, the unused seat and the two neighboring objects. */
typedef gaddr (*Lookup)(gaddr, int);
static void rows(int n, Lookup lookup, gaddr base, unsigned stride) {
    unsigned char disc[0x540];
    const unsigned size = 2 * stride;
    CHECK(size <= sizeof disc);
    memset(G(base - 1), 0xBC, size + 2);
    for (int i = 0; i < n; ++i) {
        const gaddr at = lookup(base, i);
        if (i < 2) {
            CHECK(at == base + (unsigned)i * stride);
        } else {
            CHECK(at >= ARENA && at < ARENA + ROOM);
        }
        memset(G(at), 1 + i, stride);
    }
    memcpy(disc, G(base), size);
    save();
    for (int i = 0; i < n; ++i) {
        memset(G(lookup(base, i)), 0, stride);
    }
    for (int i = 0; i < n; ++i) {
        CHECK(GREF(uint8_t, lookup(base, i)) == 0);
    }
    memcpy(G(base), disc, size);
    restore();
    for (int i = 0; i < n; ++i) {
        for (unsigned j = 0; j < stride; ++j) {
            CHECK(GREF(uint8_t, lookup(base, i) + j) == 1 + i);
        }
    }
    CHECK(GREF(uint8_t, base - 1) == 0xBC && GREF(uint8_t, base + size) == 0xBC);
    if (n == 1) CHECK(GREF(uint8_t, base + stride) == 0xBC);
    if (n == 3) CHECK(GREF(uint8_t, lookup(base, 2) + stride) == 0);
    if (n > 2) CHECK(!lookup(base, n) && !lookup(base, -1));
}

static void history(int n) {
    const gaddr base = OPENRAC_DATA(0x242080);
    rows(n, game_coop_history, base, 0x110);
    for (int i = 0; i < n; ++i) {
        CHECK(rac4_coop_history(i) == game_coop_history(base, i));
    }
    game_coop_prepare();
    CHECK(sites.used == (n > 2 ? 11u : 0u));
    CHECK(GREF(uint8_t, rac4_coop_history(n - 1)) == n);
    game_coop_level();
    if (n > 2) CHECK(GREF(int, rac4_coop_history(n - 1) + 0x104) == 0);
    CHECK(GREF(uint8_t, base + 0x220) == 0xBC);
}

static void hud_rows(int n) {
    rows(n, game_coop_pad_row, OPENRAC_DATA(0x3092A0), 0x64);
    rows(n, game_coop_bolt_row, OPENRAC_DATA(0x3091A0), 0x50);
}

static void weapons(int n) {
    const gaddr words = 0x220690, starts = PROGRESS + 0x27;
    rows(n, game_coop_weapon, words, 4);
    rows(n, game_coop_start, starts, 1);
    const uint8_t unlocks[] = {3, 4, 5, 6};
    memcpy(G(starts + 2), unlocks, sizeof unlocks);
    for (int i = 0; i < n; ++i) {
        GREF(int, game_coop_weapon(words, i)) = 3 + i;
        GREF(uint8_t, game_coop_start(starts, i)) = 3 + i;
    }
    CHECK(game_coop_limit(10) == (n > 2 ? n : 10));
    save();
    CHECK(game_coop_forget(words, starts, n + 2) == (n > 2));
    if (n > 2) {
        CHECK(GREF(int, game_coop_weapon(words, n - 1)) == 2);
        CHECK(GREF(uint8_t, game_coop_start(starts, n - 1)) == 2);
    }
    game_coop_progress();
    if (n > 2) CHECK(!GREF(int, game_coop_weapon(words, 2)) && !GREF(uint8_t, game_coop_start(starts, 2)));
    CHECK(!memcmp(G(starts + 2), unlocks, sizeof unlocks));
    restore();
    CHECK(GREF(int, game_coop_weapon(words, n - 1)) == n + 2);
    CHECK(GREF(uint8_t, game_coop_start(starts, n - 1)) == n + 2);
}

static void stats(int n) {
    const gaddr base = 0x20B480;
    rows(n, game_coop_stats, base, 0x2A0);
    CHECK(game_coop_stat_slot(n - 1));
    CHECK(!game_coop_stat_slot(4));
    if (n > 2) CHECK(!game_coop_stat_slot(-1) && !game_coop_stat_slot(n));
    game_coop_compare();
    CHECK(!game_coop_changed(0, 0));
    save();
    if (n > 2) {
        const gaddr last = game_coop_stats(base, n - 1);
        GREF(int, last + 0xB4)++;
        GREF(int, last + 0x218)++;
        CHECK(game_coop_changed(0xB4, 0xB4));
        CHECK(game_coop_changed(0x21C, 0x218));
        CHECK(!game_coop_changed(0x218, 0x21C));
        CHECK(!game_coop_changed(0, 0));
        game_coop_compare();
        CHECK(!game_coop_changed(0xB4, 0xB4));
    }
    restore();
    CHECK(!game_coop_changed(0xB4, 0xB4));
    for (int i = 0; i < n; ++i) GREF(int, game_coop_stats(base, i) + 0xBC) = i;
    const int sum = n == 4 ? 5 : n == 3 ? 2 : 0;
    CHECK(game_coop_sum(base + 0xBC) == sum);
    game_coop_backup(0);
    game_coop_progress();
    CHECK(game_coop_sum(base + 0xBC) == 0);
    game_coop_backup(1);
    CHECK(game_coop_sum(base + 0xBC) == sum);
    CHECK(GREF(uint8_t, base + 0x540) == 0xBC);
    CHECK(GREF(uint8_t, game_coop_start(PROGRESS + 0x27, n - 1)) == n + 2);
}

static void kills(int n) {
    const gaddr base = 0x329B0C, page = 0x3096A8, entry = page + 0x88 + 0x24;
    uint8_t counts[8], results[0x74];
    memset(G(base - 1), 0xAA, 10);
    memset(G(base), 0, 8);
    memset(G(page), 0xBB, 0x170);
    game_coop_clear_kills();
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j <= i; j++) game_coop_credit(base, i);
    }
    if (n > 2) game_coop_credit(base, n);
    CHECK(GREF(int, base) == 1 && GREF(int, base + 4) == (n > 1 ? 2 : 0));
    CHECK(GREF(uint8_t, base - 1) == 0xAA && GREF(uint8_t, base + 8) == 0xAA);
    /* 004FC160 copies the 29 words to page +8. */
    memcpy(G(page + 8), G(base - 0xC), 0x74);
    game_coop_results(page + 8);
    CHECK(GREF(uint8_t, page + 7) == 0xBB && GREF(uint8_t, page + 0x7C) == 0xBB);
    memcpy(counts, G(base), sizeof counts);
    memcpy(results, G(page + 8), sizeof results);
    save();
    memset(G(base), 0, 8);
    game_coop_clear_kills();
    CHECK(game_coop_winner(page + 0x14, n > 1) == n - 1);
    game_coop_results(page + 8);
    CHECK(game_coop_winner(page + 0x14, n > 1) == (n > 1));
    memset(G(page + 8), 0, sizeof results);
    restore();
    memcpy(G(page + 8), results, sizeof results);
    memcpy(G(base), counts, sizeof counts);
    CHECK(game_coop_winner(page + 0x14, n > 1) == n - 1);
    CHECK(GREF(uint8_t, page + 0x13) == 0xAA && GREF(uint8_t, page + 0x1C) == 0xAA);
    CHECK(GREF(uint8_t, page + 7) == 0xBB && GREF(uint8_t, page + 0x7C) == 0xBB);
    game_coop_results(page + 8);
    CHECK(game_coop_winner(page + 0x14, n > 1) == n - 1);
    CHECK(!game_coop_kill_text(entry + 0x48));
    GREF(int, entry) = 1;
    GREF(int, entry + 0x24) = 2;
    CHECK(game_coop_kill_text(entry) == (n > 2));
    CHECK(game_coop_kill_text(entry + 0x24) == (n > 2));
    if (n > 2) {
        CHECK(!strcmp(G(entry + 8), "P1 1  P3 3"));
        CHECK(!strcmp(G(entry + 0x2C), n == 4 ? "P2 2  P4 4" : "P2 2"));
    }
    CHECK(GREF(uint8_t, entry + 0x1C) == 0xBB && GREF(uint8_t, entry + 7) == 0xBB);
    CHECK(GREF(uint8_t, entry + 0x40) == 0xBB && GREF(uint8_t, entry + 0x2B) == 0xBB);
}

static gaddr hero(int i) {
    return OPENRAC_DATA(0x339500) + (unsigned)i * 0x31F0;
}

static void health(int n) {
    const gaddr a = 0x500008, b = 0x500018;
    rows(n, game_coop_vital, a, 4);
    rows(n, game_coop_vital, b, 4);
    for (int i = 0; i < 4; ++i) {
        RAC4_HERE(gaddr, HERO_POINTERS + 4 * i) = i < 2 && i < n ? hero(i) : 0;
        GREF(float, hero(i) + HERO_HEALTH) = 3.0f;
    }
    game_coop_sample(a);
    save();
    GREF(float, hero(n - 1) + HERO_HEALTH) = 0.5f;
    game_coop_sample(b);
    CHECK(!game_coop_damaged(b));
    CHECK(game_coop_damaged(a) == (n > 2));
    game_coop_sample(a);
    CHECK(!game_coop_damaged(a));
    restore();
    CHECK(game_coop_damaged(a) == (n > 2));
    CHECK(GREF(uint8_t, a + 8) == 0xBC && GREF(uint8_t, b + 8) == 0xBC);
}

static void ratios(int n) {
    const gaddr base = 0x510258, other = 0x520258;
    rows(n, game_coop_ratio, base, 4);
    GREF(float, base + 8) = 0.25f;
    for (int i = 0; i < n; ++i) {
        GREF(float, game_coop_ratio(base, i)) = (i + 1) * 0.125f;
        GREF(float, game_coop_ratio(other, i)) = 1.0f;
    }
    save();
    game_coop_clear_ratios(base);
    if (n > 2) CHECK(!GREF(float, game_coop_ratio(base, n - 1)));
    CHECK(GREF(float, game_coop_ratio(other, n - 1)) == 1.0f);
    restore();
    CHECK(GREF(float, game_coop_ratio(base, n - 1)) == n * 0.125f);
    CHECK(GREF(float, base + 8) == 0.25f);
}

static void turrets(int n) {
    const gaddr base = 0x530734;
    rows(n, game_coop_turrets, base, 4);
    memset(G(base), 0, 8);
    game_coop_clear_turrets(base);
    int guns = 0;
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < n && guns < 6; ++i) {
            CHECK(game_coop_candidate(base, i, pass));
            ++GREF(int, game_coop_turrets(base, i));
            ++guns;
            if (n > 2) CHECK(!game_coop_candidate(base, i, pass));
        }
    }
    CHECK(guns == (n < 3 ? n * 2 : 6));
    if (n > 2) CHECK(!game_coop_candidate(base, n, 0));
    save();
    GREF(float, hero(n - 1) + HERO_HEALTH) = 0;
    CHECK(game_coop_lost(hero(n - 1)) == (n > 2));
    game_coop_release(base, n - 1);
    CHECK(GREF(int, game_coop_turrets(base, n - 1)) == (n == 4 ? 0 : 1));
    game_coop_clear_turrets(base);
    if (n > 2) CHECK(!GREF(int, game_coop_turrets(base, 2)));
    restore();
    if (n > 2) CHECK(GREF(int, game_coop_turrets(base, n - 1)) == (n == 4 ? 1 : 2));
    CHECK(GREF(uint8_t, base + 8) == 0xBC);
}

static gaddr held_row(gaddr pair, int i) {
    return game_coop_held(pair - 0x80, i);
}

static gaddr pickup_row(gaddr pair, int i) {
    return game_coop_pickup(pair - 0x88, i);
}

/* L01_004AF358/7E0 take their original path when the import returns zero. */
static void transfer(gaddr vars, int slot, int n, int put_back) {
    const int handled = game_coop_bag(vars, slot, hero(slot), put_back);
    CHECK(handled == (n > 2));
    if (handled) return;
    const gaddr inventory = GREF(gaddr, hero(slot) + HERO_INVENTORY);
    for (int j = 0; j < 32; ++j) {
        const gaddr at = inventory + 0xA32 + j * 0x44;
        const gaddr saved_amount = vars + 0x40 * slot + 2 * j;
        if (put_back) {
            GREF(uint16_t, at) = GREF(uint16_t, saved_amount);
        } else {
            GREF(uint16_t, saved_amount) = GREF(uint16_t, at);
            GREF(uint16_t, at) = 0;
        }
    }
}

static void challenge(int n) {
    const gaddr vars = 0x540000;
    uint8_t local[0x90];
    rows(n, held_row, vars + 0x80, 4);
    rows(n, pickup_row, vars + 0x88, 4);
    memset(G(vars - 1), 0xAB, 0x92);
    for (int i = 0; i < n; ++i) {
        const gaddr inventory = 0x560000 + i * 0x2000;
        GREF(gaddr, hero(i) + HERO_INVENTORY) = inventory;
        memset(G(inventory), 0xCC, 0x2000);
        for (int j = 0; j < 32; ++j) GREF(uint16_t, inventory + 0xA32 + j * 0x44) = i * 40 + j + 1;
        GREF(int, game_coop_held(vars, i)) = i + 2;
        GREF(int, game_coop_pickup(vars, i)) = i + 7;
        transfer(vars, i, n, 0);
        for (int j = 0; j < 32; ++j) CHECK(!GREF(uint16_t, inventory + 0xA32 + j * 0x44));
    }
    CHECK(game_coop_other(vars, 0, n + 6) == (n > 1));
    memcpy(local, G(vars), sizeof local);
    save();
    for (int i = 0; i < n; ++i) {
        GREF(int, game_coop_pickup(vars, i)) = -1;
        GREF(int, game_coop_held(vars, i)) = 0;
        transfer(vars, i, n, 0); /* Replace every saved halfword with zero. */
    }
    memset(G(vars), 0, sizeof local);
    restore();
    memcpy(G(vars), local, sizeof local);
    for (int i = 0; i < n; ++i) {
        const gaddr inventory = GREF(gaddr, hero(i) + HERO_INVENTORY);
        CHECK(GREF(int, game_coop_held(vars, i)) == i + 2);
        CHECK(GREF(int, game_coop_pickup(vars, i)) == i + 7);
        transfer(vars, i, n, 1);
        for (int j = 0; j < 32; ++j) {
            const gaddr at = inventory + 0xA32 + j * 0x44;
            CHECK(GREF(uint16_t, at) == i * 40 + j + 1);
            CHECK(GREF(uint8_t, at - 1) == 0xCC && GREF(uint8_t, at + 2) == 0xCC);
        }
    }
    if (n > 2) {
        for (int i = 0; i < n; ++i) {
            /* Only the last two share. P3 is missing from the visible pointer list. */
            if (i == n - 1) {
                GREF(gaddr, hero(i) + HERO_INVENTORY) = GREF(gaddr, hero(i - 1) + HERO_INVENTORY);
            }
            transfer(vars, i, n, 0);
        }
        CHECK(!GREF(uint16_t, 0x560A32));
        for (int i = 0; i < n; ++i) transfer(vars, i, n, 1);
        CHECK(GREF(uint16_t, 0x560A32 + (n - 2) * 0x2000) == (n - 2) * 40 + 1);
        for (int i = 0; i < n; ++i) {
            GREF(gaddr, hero(i) + HERO_INVENTORY) = 0x560000;
            transfer(vars, i, n, 0);
        }
        for (int i = 0; i < n; ++i) transfer(vars, i, n, 1);
        CHECK(GREF(uint16_t, 0x560A32) == 1);
    }
    CHECK(GREF(uint8_t, vars - 1) == 0xAB && GREF(uint8_t, vars + 0x90) == 0xAB);
}

int main(void) {
    openrac_guest_base = calloc(1, GUEST_RAM_SIZE);
    CHECK(openrac_guest_base);
    for (int n = 1; n <= 4; ++n) {
        start(n);
        history(n);
        hud_rows(n);
        weapons(n);
        stats(n);
        kills(n);
        health(n);
        ratios(n);
        turrets(n);
        challenge(n);
        guards();
        if (n <= 2) CHECK(!sites.used);
        RAC4_HERE(int, MULTIPLAYER) = 1;
        CHECK(game_coop_history(0x4000, 3) == 0x4330);
    }
    free(openrac_guest_base);
    puts("rac4 coop store ok");
    return 0;
}
