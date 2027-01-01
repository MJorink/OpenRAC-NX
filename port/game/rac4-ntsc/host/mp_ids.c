/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See mp_ids.h. */
#include "mp_ids.h"
#include "mp_protocol.h"

#define UID_HIGH 0x00800000u
#define UID_CREATOR 0xF0000000u
#define SHOT_SLOT 2
#define PUSH_SLOT 13
#define PUSH_WHOLE_SLOT 15

int mp_uid_creator(uint32_t uid, int capacity) {
    const int low = (int)(uid >> 28);

    if (uid == 0xFFFFFFFFu) {
        return MP_NOBODY;
    }

    if (capacity <= MP_NARROW) {
        /* The map's own ids are made by -1, cut to 4 bits. */
        return low == 15 && capacity < MP_NARROW ? MP_NOBODY : low;
    }

    const int creator = low | (uid & UID_HIGH ? 16 : 0);

    return creator == 31 ? MP_NOBODY : creator;
}

uint32_t mp_uid_make(uint32_t uid, int creator, int capacity) {
    const uint32_t who = (uint32_t)creator;

    uid = (uid & ~UID_CREATOR) | who << 28;

    if (capacity <= MP_NARROW) {
        return uid;
    }

    return (uid & ~UID_HIGH) | (who & 16 ? UID_HIGH : 0);
}

void mp_push_write(uint8_t body[16], int slot, int kick, int capacity) {
    body[PUSH_SLOT] = (uint8_t)((slot & 15) | (kick + 1) << 4);

    /* The game leaves this byte as the stack had it. */
    body[PUSH_WHOLE_SLOT] = capacity > MP_NARROW ? (uint8_t)slot : 0;
}

int mp_push_slot(const uint8_t body[16], int capacity) {
    const int low = body[PUSH_SLOT] & 15;

    if (capacity <= MP_NARROW) {
        return low;
    }

    return (body[PUSH_WHOLE_SLOT] & 15) == low ? body[PUSH_WHOLE_SLOT] : MP_NOBODY;
}

int mp_shot_slot(const uint8_t* body, int capacity) {
    return body[SHOT_SLOT] & (capacity > MP_NARROW ? 31 : 15);
}

/* The word is no id, the map's or a player's of this room. */
static int uid_valid(const uint8_t* p, int capacity) {
    const uint32_t uid = p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;

    return mp_uid_creator(uid, capacity) < capacity;
}

int mp_ids_valid(int channel, const uint8_t* body, int capacity) {
    switch (channel) {
        case CHANNEL_DAMAGE_EVENT:
            /* A mine's event has flags where a shot has its shooter, and a player in 16 bits. */
            return body[MINE_KIND] == KIND_MINE
                       ? uid_valid(body + MINE_GUBER, capacity)
                       : uid_valid(body + 0x0C, capacity) && uid_valid(body + 0x10, capacity)
                             && uid_valid(body + 0x14, capacity);
        case CHANNEL_VEHICLE_UPDATE:
            return uid_valid(body + 4, capacity);
        case CHANNEL_PLAYER_KILLED:
        case CHANNEL_GUBER_EVENT:
            return uid_valid(body + 8, capacity);
        case CHANNEL_WEAPON_FIRE:
            return uid_valid(body + 8, capacity) && mp_shot_slot(body, capacity) < capacity;
        case CHANNEL_KNOCKBACK: {
            const int slot = mp_push_slot(body, capacity);

            return slot >= 0 && slot < capacity;
        }
        default:
            return 1;
    }
}
