/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A player's look and camera options in a match, and what he changes in its pause menu kept.
 *
 * The disc has them in an online profile, picked on level 0's screens (0x001DFAB0 the eight in use).
 * Its start of a match (0x0075C2C8) gives a player's to his place among the local ones, and the camera
 * mode to his slot in the room; the end (0x0045CC28) takes them back. The port has no profiles, so a
 * player starts with the campaign's options, and once he changes one in a match his online ones are
 * remembered between runs. rac3-pal's is mp_fixes.c (fix_mp_camera_profile). */
#include "mp_controls.h"

#include <stdint.h>

#include "mp_net.h"
#include "mp_protocol.h"
#include "mp_wide.h"
#include "openrac/game_host.h"
#include "rac4_game.h"

/* Words [option][camera mode][local player]: up/down, left/right, turn speed. */
#define OPTIONS 0x00171D50u
#define OPTION_MODES 0x00171DE0u     /* u8 [slot in the room]: the camera mode */
#define OPTION_VIBRATION 0x00171DECu /* u8 [pad place], the first player's 0 */
/* The profiles in use, eight wide, with the same rows. */
#define PROFILES 0x001DFAB0u
#define PROFILE_MODES (PROFILES + 0x120u)
#define PROFILE_VIBRATION (PROFILES + 0x128u)
#define PROFILE_OF_LOCAL (PROFILES + 0x130u) /* words, -1 for none */
#define NET_CLIENT (NET_STATE + 0x10u)

#define KINDS 3 /* up/down, left/right, speed */
#define MODES 3
#define FASTEST 64

static const char* const KEYS[MP_LOCAL_MAX] = {"online_controls_1", "online_controls_2"};

static struct {
    int filled; /* the profiles have the players' options */
    int32_t given[MP_LOCAL_MAX];
} controls;

void func_0045CC28__game(void);

static gaddr option(int kind, int mode, int local) {
    return OPTIONS + 0x30u * (gaddr)kind + 0x10u * (gaddr)mode + 4u * (gaddr)local;
}

static gaddr profile(int kind, int mode, int number) {
    return PROFILES + 0x60u * (gaddr)kind + 0x20u * (gaddr)mode + 4u * (gaddr)number;
}

/* A profile in one number: six switches, three speeds of seven bits, the mode, the vibration. */
static int32_t packed(int number) {
    uint32_t all = 0;

    for (int m = 0; m < MODES; m++) {
        const int32_t speed = GREF(int32_t, profile(2, m, number));

        all |= (uint32_t)(GREF(int32_t, profile(0, m, number)) != 0) << m;
        all |= (uint32_t)(GREF(int32_t, profile(1, m, number)) != 0) << (3 + m);
        all |= (uint32_t)(speed < 0 ? 0 : speed > FASTEST ? FASTEST : speed) << (6 + 7 * m);
    }

    all |= (uint32_t)(GREF(uint8_t, PROFILE_MODES + (gaddr)number) % MODES) << 27;
    all |= (uint32_t)(GREF(uint8_t, PROFILE_VIBRATION + (gaddr)number) != 0) << 29;

    return (int32_t)all;
}

static void unpack(int number, int32_t all) {
    for (int m = 0; m < MODES; m++) {
        const int32_t speed = all >> (6 + 7 * m) & 0x7F;

        GREF(int32_t, profile(0, m, number)) = all >> m & 1;
        GREF(int32_t, profile(1, m, number)) = all >> (3 + m) & 1;
        GREF(int32_t, profile(2, m, number)) = speed > FASTEST ? FASTEST : speed;
    }

    GREF(uint8_t, PROFILE_MODES + (gaddr)number) = (uint8_t)((all >> 27 & 3) % MODES);
    GREF(uint8_t, PROFILE_VIBRATION + (gaddr)number) = (uint8_t)(all >> 29 & 1);
}

/* A run's first match: the options kept from an earlier one, or the campaign's. */
static void fill(int number) {
    const int kept = openrac_game_option(KEYS[number], -1);

    if (kept >= 0) {
        unpack(number, kept);
        return;
    }

    for (int kind = 0; kind < KINDS; kind++) {
        for (int m = 0; m < MODES; m++) {
            GREF(int32_t, profile(kind, m, number)) = GREF(int32_t, option(kind, m, number));
        }
    }

    GREF(uint8_t, PROFILE_MODES + (gaddr)number) = GREF(uint8_t, OPTION_MODES + (gaddr)number);
    GREF(uint8_t, PROFILE_VIBRATION + (gaddr)number) =
        GREF(uint8_t, OPTION_VIBRATION + (gaddr)number);
}

/* The slot in the room of local player `local`, -1 for none. */
static int slot_of(int local) {
    const gaddr settings = GREF(gaddr, NET_SETTINGS);

    for (int slot = 0; settings != 0 && slot < mp_wide_slots(); slot++) {
        if (GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, slot)) == GREF(int32_t, NET_CLIENT)
            && local-- == 0) {
            return slot;
        }
    }

    return -1;
}

void rac4_mp_controls_start(int locals) {
    if (!controls.filled) {
        controls.filled = 1;
        fill(0);
        fill(1);
    }

    for (int i = 0; i < 4; i++) {
        GREF(int32_t, PROFILE_OF_LOCAL + 4u * (gaddr)i) = i < locals && i < MP_LOCAL_MAX ? i : -1;
    }

    for (int i = 0; i < locals && i < MP_LOCAL_MAX; i++) {
        const int slot = slot_of(i);

        for (int kind = 0; kind < KINDS; kind++) {
            for (int m = 0; m < MODES; m++) {
                GREF(int32_t, option(kind, m, i)) = GREF(int32_t, profile(kind, m, i));
            }
        }

        GREF(uint8_t, OPTION_VIBRATION + (gaddr)i) = GREF(uint8_t, PROFILE_VIBRATION + (gaddr)i);

        if (slot >= 0) {
            const uint8_t mode = GREF(uint8_t, PROFILE_MODES + (gaddr)i);

            GREF(uint8_t, mp_wide_at(WIDE_CAMERA_MODES, slot)) = mode;
            GREF(int32_t, mp_wide_at(WIDE_CHOSEN_MODES, slot)) = mode;
        }

        controls.given[i] = packed(i);
    }
}

/* The end of a match on this console: the disc takes the options back, and changed ones are kept. */
void func_0045CC28(void) {
    func_0045CC28__game();

    for (int i = 0; controls.filled && i < MP_LOCAL_MAX; i++) {
        if (GREF(int32_t, PROFILE_OF_LOCAL + 4u * (gaddr)i) != i) {
            continue;
        }

        const int32_t now = packed(i);

        if (now != controls.given[i]) {
            controls.given[i] = now;
            openrac_game_set_option(KEYS[i], now);
        }
    }
}
