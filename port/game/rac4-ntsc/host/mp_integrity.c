/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The server's check that everybody in a match plays with the same rules, weapons and mods
 * (PACKET_INTEGRITY): each console sends a digest of them, made with a number the server draws for
 * each check, and the server compares. Then whether a player of this console has touched his pad
 * lately, for servers that ask. Neither changes anything in the game. */
#include <string.h>

#include "mp_match.h"
#include "mp_net.h"
#include "mp_wide.h"
#include "openrac/net_blake2b.h"
#include "openrac/net_wire.h"
#include "rac4_game.h"
#include "rac4_version.h"

/* What follows PACKET_INTEGRITY. */
enum {
    CHECK_FIRST = 0,
    CHECK_AGAIN = 1,
    CHECK_ANSWER = 2,
    CHECK_DONE = 3,
    FAIR_MATCH = 4,
    FAIR_ACTIVITY = 6
};

/* A check: the manifest's number, a sample's, the match, the round, 32 random bytes. */
#define CHECK_BYTES 42
#define CHECK_ROUND 2
#define CHECK_ROUND_BYTES 8
#define CHECK_KEY 10
#define SAMPLES 5
#define MANIFEST 1
#define DIGEST_BYTES 16

/* The items' records (weapon_def_get) and the mods' (func_00549AE8, func_00549B00, func_00549B18).
 * They are the same on both discs, but for one address in an item's. */
#define ITEMS 0x003DF150u
#define ITEM_COUNT 20
#define ITEM_BYTES 0xB0
#define ITEM_CODE 0xA0 /* the disc's own: a function's address */
/* A player's state, not a rule: 0x00516C30 writes 32 here when a local player takes the item. */
#define ITEM_TAKEN 0x40
#define ITEM_AFTER_TAKEN 0x42
#define ALPHA_MODS 0x003E52B8u
#define ALPHA_BYTES (9 * 0x38)
#define OMEGA_MODS 0x003E54B0u
#define OMEGA_BYTES (9 * 0x38)
#define SPECIAL_MODS 0x003E56A8u
#define SPECIAL_BYTES (7 * 0x28)
#define RULES_SIZE 0x58

#define ACTIVITY_MS 5000
#define PAD_HELD 0x1A0u
#define PAD_STICKS 0x100u /* four floats, past their dead zone */

static struct {
    uint8_t check[CHECK_BYTES];
    int pending;
    uint32_t match; /* 0: no observations are wanted */
    int activity;

    struct {
        int64_t next;
        int active;
    } player[MP_LOCAL_MAX];
} integrity;

void rac4_mp_integrity_reset(void) {
    memset(&integrity, 0, sizeof integrity);
    rac4_mp_fairplay_start(0);
}

static void add(uint8_t* data, size_t* n, const void* from, size_t size) {
    memcpy(data + *n, from, size);
    *n += size;
}

/* Two digests: of what both discs share, and of the disc's own. The level is the map's with one
 * player here, as consoles with one and with two players play the same match. */
static void make_digests(uint8_t out[2 * DIGEST_BYTES], const uint8_t check[CHECK_BYTES]) {
    static uint8_t data
        [CHECK_KEY + 4 + RULES_SIZE + ITEM_COUNT * ITEM_BYTES + ALPHA_BYTES + OMEGA_BYTES
         + SPECIAL_BYTES];
    const gaddr settings = RAC4_HERE(gaddr, NET_SETTINGS);
    size_t n = 0;

    add(data, &n, check, CHECK_KEY);
    add(data, &n, G(settings + SETTINGS_LEVEL), 2);
    add(data, &n, G(settings + SETTINGS_MODE), 1);
    add(data, &n, G(RAC4_HERE(gaddr, NET_RULES)), RULES_SIZE);

    for (gaddr i = 0; i < ITEM_COUNT; i++) {
        const gaddr item = OPENRAC_DATA(ITEMS) + i * ITEM_BYTES;

        add(data, &n, G(item), ITEM_TAKEN);
        add(data, &n, G(item + ITEM_AFTER_TAKEN), ITEM_CODE - ITEM_AFTER_TAKEN);
        add(data, &n, G(item + ITEM_CODE + 4), ITEM_BYTES - ITEM_CODE - 4);
    }

    add(data, &n, G(OPENRAC_DATA(ALPHA_MODS)), ALPHA_BYTES);
    add(data, &n, G(OPENRAC_DATA(OMEGA_MODS)), OMEGA_BYTES);
    add(data, &n, G(OPENRAC_DATA(SPECIAL_MODS)), SPECIAL_BYTES);
    openrac_net_blake2b(out, check + CHECK_KEY, data, n);

    n = CHECK_KEY;
    data[n++] = RAC4_DISC;

    for (gaddr i = 0; i < ITEM_COUNT; i++) {
        add(data, &n, G(OPENRAC_DATA(ITEMS) + i * ITEM_BYTES + ITEM_CODE), 4);
    }

    openrac_net_blake2b(out + DIGEST_BYTES, check + CHECK_KEY, data, n);
}

void rac4_mp_integrity_receive(openrac_net_reader r) {
    const struct mp_client* c = rac4_mp_client();

    if (!r.n) {
        return;
    }

    const int kind = openrac_net_read_u8(&r);

    /* It can come before the room does, as it is of the same link. */
    if (kind == FAIR_MATCH && (r.n == 4 || (r.n == 5 && r.p[4] <= 1))) {
        integrity.match = (uint32_t)openrac_net_read_i32(&r);
        integrity.activity = integrity.match && r.n && openrac_net_read_u8(&r);
        memset(integrity.player, 0, sizeof integrity.player);
        rac4_mp_fairplay_start(integrity.match);
        return;
    }

    if (!c || !c->room.in || c->room.campaign) {
        return;
    }

    if (kind == CHECK_DONE && r.n == CHECK_ROUND_BYTES
        && !memcmp(r.p, integrity.check + CHECK_ROUND, CHECK_ROUND_BYTES)) {
        integrity.pending = 0;
    } else if (
        (kind == CHECK_FIRST || kind == CHECK_AGAIN) && r.n == CHECK_BYTES && r.p[0] == MANIFEST
        && r.p[1] < SAMPLES
    ) {
        /* The first comes while the map loads. */
        memcpy(integrity.check, r.p, CHECK_BYTES);
        integrity.pending = 1;
    }
}

static void answer(struct mp_client* c) {
    uint8_t body[1 + CHECK_ROUND_BYTES + 2 * DIGEST_BYTES];

    body[0] = CHECK_ANSWER;
    memcpy(body + 1, integrity.check + CHECK_ROUND, CHECK_ROUND_BYTES);
    make_digests(body + 1 + CHECK_ROUND_BYTES, integrity.check);

    if (mp_client_packet(c, PACKET_INTEGRITY, body, sizeof body)) {
        integrity.pending = 0;
    }
}

/* Held buttons and sticks count as one bit; which ones is never told. A player who is out waits. */
static void tell_activity(struct mp_client* c, int local, gaddr hero, int slot) {
    const gaddr pad = GREF(gaddr, hero + HERO_PAD);
    const int64_t now = openrac_net_ms();

    if (!pad || !(GREF(float, hero + HERO_HEALTH) > 0) || GREF(int16_t, hero + HERO_STUNNED) > 0) {
        integrity.player[local].active = 1;
        return;
    }

    integrity.player[local].active |= GREF(uint32_t, pad + PAD_HELD) != 0;

    for (gaddr i = 0; i < 4; i++) {
        integrity.player[local].active |= GREF(float, pad + PAD_STICKS + 4 * i) != 0;
    }

    if (now < integrity.player[local].next) {
        return;
    }

    uint8_t body[7];
    size_t n = 0;

    openrac_net_put_u8(body, &n, FAIR_ACTIVITY);
    openrac_net_put_i32(body, &n, (int32_t)integrity.match);
    openrac_net_put_u8(body, &n, slot);
    openrac_net_put_u8(body, &n, integrity.player[local].active);

    if (mp_client_packet(c, PACKET_INTEGRITY, body, n)) {
        integrity.player[local].active = 0;
        integrity.player[local].next = now + ACTIVITY_MS;
    }
}

void rac4_mp_integrity_tick(void) {
    struct mp_client* c = rac4_mp_client();

    if ((!integrity.pending && !integrity.activity) || !c || c->phase != MP_READY || !c->room.in
        || c->room.campaign || !c->room.started || GREF(int32_t, CURRENT_LEVEL) == 0
        || !rac4_in_level() || !RAC4_HERE(gaddr, NET_SETTINGS) || !RAC4_HERE(gaddr, NET_RULES)) {
        return;
    }

    if (integrity.pending) {
        answer(c);
    }

    for (int slot = 0, local = 0;
         integrity.activity && slot < mp_wide_slots() && local < MP_LOCAL_MAX;
         slot++) {
        const gaddr hero = mp_hero(slot);

        if (hero && GREF(uint8_t, hero + HERO_LOCAL)) {
            tell_activity(c, local++, hero, slot);
        }
    }
}
