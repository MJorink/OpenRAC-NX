/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The protected values' further banks (mp_protected.c): the game's own store and read of a value,
 * over guest memory, for eight heroes and for the most a room holds. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>

#include "../game/rac3-pal/host/mp_protected.c"

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "%d: %s\n", __LINE__, #condition);                                     \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)

#define VALUES 24 /* a hero's in one pool, more than any the game was seen to keep */
#define REMOTE 0x1000000u
#define REMOTE_PAST 0x1100000u

uint8_t* openrac_guest_base;
int rac3_mp_wide_banks;
static int slots, warnings;
static gaddr relocation;

gaddr openrac_guest_static(uint32_t bytes) {
    static gaddr next = 0x1800000;
    const gaddr data = next;

    next += (bytes + 15) & ~15u;
    return data;
}

gaddr openrac_relocate_level_data(int from, gaddr address) {
    (void)from;
    return address + relocation;
}

gaddr rac3_mp_wide_remote_heroes(int past) {
    return past ? REMOTE_PAST : REMOTE;
}

int rac3_mp_wide_slots(void) {
    return slots;
}

int rac3_mp_wide_log(void) {
    return 1;
}

void rac3_mp_log(const char* format, ...) {
    (void)format;
    warnings++;
}

/* The game's Set (seen in game code: func_L39_00624658): a new place, the old one the spare. */
static void store(const gaddr pool, uint32_t stride, gaddr h, uint32_t value) {
    const uint32_t word[2] = {h ^ 0x5A5A1234u, value ^ h ^ 0x5A5A1234u};
    uint8_t bytes[8];

    memcpy(bytes, word, sizeof bytes);

    if (GREF(uint8_t, h) == 0) {
        GREF(uint8_t, h) = ++GREF(uint8_t, pool);
    } else {
        const uint8_t old = GREF(uint8_t, h);

        GREF(uint8_t, h) = GREF(uint8_t, pool + 1);
        GREF(uint8_t, pool + 1) = old;
    }

    const uint32_t row = (h - GREF(uint8_t, h)) & 7;
    const uint32_t column = GREF(uint8_t, h) + 1u;

    for (uint32_t i = 0, n = 0; i < 24; i += 3) {
        GREF(uint8_t, pool + column + ((row + i) & 7) * stride) = bytes[n++];
    }
}

/* Its Dec: the bytes in another order of the rows undo the same places. */
static uint32_t load(const gaddr pool, uint32_t stride, gaddr h) {
    const uint32_t row = (h - GREF(uint8_t, h)) & 7;
    const uint32_t column = GREF(uint8_t, h) + 1u;
    uint32_t word[2];
    uint8_t bytes[8];

    for (uint32_t i = 0, n = 0; i < 24; i += 3) {
        bytes[n++] = GREF(uint8_t, pool + column + ((row + i) & 7) * stride);
    }

    memcpy(word, bytes, sizeof word);

    return word[1] ^ word[0];
}

/* Hero `n`: 0-3 are this console's, the rest the remote players by slot. */
static gaddr hero(int n) {
    if (n < 4) {
        return LOCAL_HEROES + (gaddr)n * LOCAL_BYTES;
    }

    n -= 4;

    return n < 8 ? REMOTE + (gaddr)n * REMOTE_BYTES : REMOTE_PAST + (gaddr)(n - 8) * REMOTE_BYTES;
}

/* Every hero's values, stored twice so that the spare place goes round; returns how many read back. */
static int play(int heroes) {
    int right = 0;

    for (int p = 0; p < POOLS; p++) {
        *(uint8_t*)G(pools[p].address) = 0;
        *(uint8_t*)G(pools[p].address + 1) = (uint8_t)pools[p].stride;
    }

    for (int round = 0; round < 2; round++) {
        for (int p = 0; p < POOLS; p++) {
            const int each =
                (int)pools[p].stride / 12 < VALUES ? (int)pools[p].stride / 12 : VALUES;

            for (int n = 0; n < heroes; n++) {
                for (int v = 0; v < each; v++) {
                    const gaddr h = hero(n) + 0x1000u + (gaddr)(p * 0x100 + v * 3);

                    store(pools[p].address, pools[p].stride, h, (uint32_t)(n * 1000 + v + round));
                }
            }
        }
    }

    for (int p = 0; p < POOLS; p++) {
        const int each = (int)pools[p].stride / 12 < VALUES ? (int)pools[p].stride / 12 : VALUES;

        for (int n = 0; n < heroes; n++) {
            for (int v = 0; v < each; v++) {
                const gaddr h = hero(n) + 0x1000u + (gaddr)(p * 0x100 + v * 3);

                right += load(pools[p].address, pools[p].stride, h) == (uint32_t)(n * 1000 + v + 1);
            }
        }
    }

    return right;
}

static int all(int heroes) {
    int count = 0;

    for (int p = 0; p < POOLS; p++) {
        const int each = (int)pools[p].stride / 12;

        count += heroes * (each < VALUES ? each : VALUES);
    }

    return count;
}

/* The console's memory up to the stack, all zero. Only the pages that are used take memory: no
 * program can hold an array this large. */
static void clear_memory(void) {
    if (openrac_guest_base != NULL) {
        CHECK(munmap(openrac_guest_base, GUEST_STACK_TOP) == 0);
    }

    openrac_guest_base = mmap(
        NULL, GUEST_STACK_TOP, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0
    );
    CHECK(openrac_guest_base != MAP_FAILED);
}

int main(void) {
    clear_memory();
    /* The game's own pools: enough for eight, and not for a full room. */
    slots = 8;
    CHECK(play(8) == all(8));
    clear_memory();
    CHECK(play(28) < all(28));

    /* The banks: every value of every hero, this console's four included. */
    clear_memory();
    slots = 24;
    rac3_mp_wide_banks = 1;
    CHECK(play(28) == all(28));
    CHECK(warnings == 0);

    /* The port's own readers name the handle. */
    const gaddr place = POOL_STATE + 300;

    CHECK(rac3_mp_protected_of(REMOTE, place) == place);
    CHECK(rac3_mp_protected_of(REMOTE_PAST, place) == bank_copy[0][0] + 300);
    CHECK(rac3_mp_protected_of(REMOTE_PAST + 8 * REMOTE_BYTES, place) == bank_copy[1][0] + 300);
    CHECK(rac3_mp_protected_of(LOCAL_HEROES, place) == bank_copy[2][0] + 300);

    /* An imported class temporarily runs at another map's addresses. The
     * local heroes and original pools move together. The banks stay put. */
    relocation = 0x14000;
    memcpy(G(LOCAL_HEROES + relocation), G(LOCAL_HEROES), LOCAL_COUNT * LOCAL_BYTES);
    rac3_mp_protected_relocate();

    for (int p = 0; p < POOLS; p++) {
        const gaddr moved = pools[p].address + relocation;

        CHECK(rac3_mp_protected_of(LOCAL_HEROES + relocation, moved) == bank_copy[2][p]);
        CHECK(rac3_mp_protected_of(REMOTE_PAST, moved) == bank_copy[0][p]);
        CHECK(rac3_mp_protected_of(REMOTE, moved) == moved);
        CHECK(load(moved, pools[p].stride, LOCAL_HEROES + relocation + 0x1000u + p * 0x100u) == 1);
    }

    relocation = 0;
    rac3_mp_protected_relocate();
    CHECK(load(POOL_STATE, 255, LOCAL_HEROES + 0x1000) == 1);
    CHECK(warnings == 0);

    /* A place that is not the last handle's is logged. */
    GREF(uint8_t, REMOTE) = 5;
    (void)GREF(uint8_t, REMOTE);
    (void)GREF(uint8_t, POOL_STATE + 5 + 1);
    CHECK(warnings == 0);
    (void)GREF(uint8_t, POOL_STATE + 9);
    CHECK(warnings == 1);

    /* The next map starts with empty banks. */
    rac3_mp_wide_banks = 2;
    /* Party teardown can restore the lobby width before the first lazy
     * lookup. The map still owns both extra eight-hero arrays. */
    slots = 8;
    CHECK(rac3_mp_protected_of(REMOTE_PAST, place) == bank_copy[0][0] + 300);
    CHECK(
        rac3_mp_protected_of(REMOTE_PAST + 16 * REMOTE_BYTES - 1, place) == bank_copy[1][0] + 300
    );
    CHECK(rac3_mp_protected_of(REMOTE_PAST + 16 * REMOTE_BYTES, place) == place);
    (void)GREF(uint8_t, REMOTE_PAST);
    CHECK(GREF(uint8_t, POOL_STATE) == 0 && GREF(uint8_t, POOL_STATE + 1) == 255);

    return 0;
}
