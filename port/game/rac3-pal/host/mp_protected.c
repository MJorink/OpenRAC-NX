/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Up Your Arsenal's protected values in rooms of more than eight players.
 *
 * A hero keeps his state, health, weapon and kills as one-byte handles. The values lie in six pools
 * of 128 to 254 places (rac3-decomp docs/game/protected-values.md), which the game shares out by a
 * one-byte counter: about eight heroes fill them. With more, the counter wraps, two values get one
 * place and the game reads garbage. So past eight players the pools have further banks:
 *
 *   bank 0  the game's own: heroes of slots 0-7 and everything that is no hero
 *   bank 1  heroes of slots 8-15
 *   bank 2  heroes of slots 16-23
 *   bank 3  this console's own players
 *
 * The game always reads or writes a handle before the places it names, so the last hero touched says
 * which bank a pool's byte is in. */
#include "mp_protected.h"

#include <rac3_version.h>
#include <stdint.h>
#include <string.h>

#include "mp_log.h"
#include "mp_wide.h"
#include "openrac/game_host.h"

/* Level 39's addresses; the other programs' come from the same instructions. */
#define POOL_STATE RAC3_LADDR(39, 0x004997E0u)
#define POOL_WEAPON_BITS RAC3_LADDR(39, 0x00483A00u)
#define POOL_WORDS RAC3_LADDR(39, 0x00480760u)
#define POOL_HISTORY RAC3_LADDR(39, 0x004814A8u)
#define POOL_FIRE_FRAME RAC3_LADDR(39, 0x0049AAC0u)
#define POOL_WEAPON_KILLS RAC3_LADDR(39, 0x0049C340u)
#define LOCAL_HEROES RAC3_LADDR(39, 0x002FB000u)

#define LOCAL_COUNT 4u
#define LOCAL_BYTES 0x4500u
#define REMOTE_BYTES 0x4DC0u
#define HEROES_PER_BANK 8u

#define BANKS 3 /* past the game's own */
#define LOCAL_BANK 3
#define POOLS 6

/* The last handle's places end two bytes past the pool's eight rows. */
#define POOL_BYTES(stride) ((stride) * 8u + 2u)

static const struct {
    uint32_t address, stride;
} pools[POOLS] = {
    {POOL_STATE, 255},
    {POOL_WEAPON_BITS, 209},
    {POOL_WORDS, 193},
    {POOL_HISTORY, 193},
    {POOL_FIRE_FRAME, 193},
    {POOL_WEAPON_KILLS, 129},
};

static gaddr pool_at[POOLS];
static gaddr pools_low, pools_high; /* around all six, for a quick answer */
static gaddr bank_copy[BANKS][POOLS];
static gaddr local_heroes, remote_past;
static int placed;     /* rac3_mp_wide_banks when the above was found */
static int bank;       /* of the last handle */
static gaddr handle;   /* the last byte read outside the pools and the stack */
static int checks;     /* the net log is on */
static int mismatches; /* logged this load */

/* Imported classes temporarily use their own map's addresses. The port's
 * extra banks still belong to this match and must keep their contents. */
void rac3_mp_protected_relocate(void) {
    if (!rac3_mp_wide_banks) {
        return;
    }

    pools_low = UINT32_MAX;
    pools_high = 0;

    for (int p = 0; p < POOLS; p++) {
        const uint32_t bytes = POOL_BYTES(pools[p].stride);

        pool_at[p] = OPENRAC_LDATA(39, pools[p].address);

        if (pool_at[p] < pools_low) {
            pools_low = pool_at[p];
        }

        if (pool_at[p] + bytes > pools_high) {
            pools_high = pool_at[p] + bytes;
        }
    }

    local_heroes = OPENRAC_LDATA(39, LOCAL_HEROES);
    bank = 0;
    handle = 0;
}

/* A program was loaded: its addresses, and the banks as the game's data has the pools at the start
 * (no place given out, the spare one the last). */
static void place_banks(void) {
    rac3_mp_protected_relocate();

    for (int p = 0; p < POOLS; p++) {
        const uint32_t bytes = POOL_BYTES(pools[p].stride);

        for (int b = 0; b < BANKS; b++) {
            if (bank_copy[b][p] == 0) {
                bank_copy[b][p] = openrac_guest_static(bytes);
            }

            memset(G(bank_copy[b][p]), 0, bytes);
            *(uint8_t*)G(bank_copy[b][p] + 1) = (uint8_t)pools[p].stride;
        }
    }

    remote_past = rac3_mp_wide_remote_heroes(1);
    mismatches = 0;
    checks = rac3_mp_wide_log();
    placed = rac3_mp_wide_banks;
}

static int bank_of(gaddr address) {
    if (address - local_heroes < LOCAL_COUNT * LOCAL_BYTES) {
        return LOCAL_BANK;
    }
    /* wide_extension allocates both extra groups for the map's lifetime.
     * The lobby may already be back at eight when we first need them. */
    const uint32_t group_bytes = HEROES_PER_BANK * REMOTE_BYTES;

    if (address - remote_past < (LOCAL_BANK - 1) * group_bytes) {
        return 1 + (int)((address - remote_past) / group_bytes);
    }

    return 0;
}

/* The pool an address lies in, or -1. */
static int pool_of(gaddr address) {
    if (address - pools_low >= pools_high - pools_low) {
        return -1;
    }

    for (int p = 0; p < POOLS; p++) {
        if (address - pool_at[p] < POOL_BYTES(pools[p].stride)) {
            return p;
        }
    }

    return -1;
}

/* A place read must be the last handle's: anything else would be another hero's value. */
static void check_place(int pool, uint32_t at) {
    const uint32_t stride = pools[pool].stride;

    if (at < 2 || handle == 0 || mismatches >= 8) {
        return;
    }

    const uint32_t want = (at - 2) % stride + 1;
    const uint32_t have = *(const uint8_t*)G(handle);

    if (want != have) {
        mismatches++;
        rac3_mp_log(
            "[warning] rac3: protected value %u of pool %d after handle 0x%08X (%u), bank %d\n",
            want,
            pool,
            handle,
            have,
            bank
        );
    }
}

gaddr rac3_mp_protected_byte(gaddr address) {
    if (address - GUEST_STACK_BOTTOM < GUEST_STACK_TOP - GUEST_STACK_BOTTOM) {
        return address; /* the value being put together, between two places of the pool */
    }

    if (placed != rac3_mp_wide_banks) {
        place_banks();
    }

    const int pool = pool_of(address);

    if (pool < 0) {
        bank = bank_of(address);
        handle = address;
        return address;
    }

    const uint32_t at = address - pool_at[pool];

    if (checks) {
        check_place(pool, at);
    }

    return bank == 0 ? address : bank_copy[bank - 1][pool] + at;
}

gaddr rac3_mp_protected_of(gaddr of, gaddr address) {
    if (rac3_mp_wide_banks == 0) {
        return address;
    }

    if (placed != rac3_mp_wide_banks) {
        place_banks();
    }

    const int pool = pool_of(address);
    const int b = bank_of(of);

    return pool < 0 || b == 0 ? address : bank_copy[b - 1][pool] + (address - pool_at[pool]);
}
