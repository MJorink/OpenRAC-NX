/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The game trusts its messages: it indexes its hero, slot and moby tables with bytes of them
 * (hero_by_player[data[0]], settings[message]), and copies names without an end. Every message of
 * another player is checked here first: its exact size, the ids it indexes with, whether its sender
 * may speak for them, and the numbers that go into positions. */
#include <string.h>

#include "mp_ids.h"
#include "mp_protocol.h"
#include "mp_validate.h"
#include "openrac/net_hits.h"

static const struct rac4_mp_map maps[MP_MAPS] = {
    {41, "Battledome Tower"},
    {42, "Catacrom Graveyard"},
    {44, "Sarathos Swamp"},
    {45, "Dark Cathedral"},
    {46, "Temple of Shaar"},
    {47, "Valix Lighthouse"},
    {48, "Mining Facility"},
    {50, "Torval Ruins"},
    {51, "Tempus Station"},
    {53, "Maraxus Prison"},
    {54, "Ghost Station"},
};

const struct rac4_mp_field rac4_mp_player_fields[PLAYER_FIELDS] = {
    {0x00, 16},
    {0x10, 12},
    {0x1C, 4},
    {0x34, 4},
    {0x38, 4},
    {0x3C, 4},
    {0x40, 4},
    {0x44, 4},
    {0x48, 4},
    {0x4C, 4},
    {0xB8, 2},
    {0x50, 4},
    {0x54, 4},
    {0x58, 12},
    {0x64, 12},
    {0x70, 12},
    {0xBA, 2},
};

/* The split-screen programs' distance from the maps' own. */
#define SPLIT_SCREEN 20

const struct rac4_mp_map* rac4_mp_map(int n) {
    return n >= 0 && n < MP_MAPS ? &maps[n] : NULL;
}

int rac4_mp_level(int level, int locals) {
    if (locals < 1 || locals > MP_LOCAL_MAX) {
        return 0;
    }

    for (int i = 0; i < MP_MAPS; i++) {
        if (maps[i].level == level) {
            return level + (locals > 1 ? SPLIT_SCREEN : 0);
        }
    }

    return 0;
}

static uint32_t le32(const uint8_t* p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* Whether `count` floats at `p` are numbers: an exponent of all ones is infinity or none. */
static int finite(const uint8_t* p, int count) {
    for (int i = 0; i < count; i++) {
        if ((le32(p + 4 * i) & 0x7F800000u) == 0x7F800000u) {
            return 0;
        }
    }

    return 1;
}

static int terminated(const uint8_t* p, size_t size) {
    return memchr(p, 0, size) != NULL;
}

/* Whether the game slot is the sender's. */
static int owns(const struct mp_sender* from, unsigned slot) {
    return slot < (unsigned)mp_slots(from->capacity) && (from->slots >> slot & 1);
}

/* Reads `count` bits, the highest first, as 0x006F7110 does. -1 past the end. */
static int take_bits(const uint8_t* p, size_t size, size_t* at, int count) {
    int value = 0;

    if (*at + (size_t)count > size * 8) {
        return -1;
    }

    while (count--) {
        value = value << 1 | (p[*at / 8] >> (7 - *at % 8) & 1);
        ++*at;
    }

    return value;
}

/* The walk of 0x006F75F0. Each of four button words that changed (a mask in the top four bits of
 * word 0x14) is up to three flips of 5 bits, the fifth saying it is the last, or the whole word in
 * the 19 bits from where the flips began. */
size_t mp_pad_bytes(const uint8_t* body, size_t size) {
    if (size < PLAYER_STREAM_HEAD + 8) {
        return 0;
    }

    const uint8_t* bits = body + PLAYER_STREAM_HEAD + 8;
    const size_t room = size - PLAYER_STREAM_HEAD - 8;
    unsigned mask = le32(body + 0x14) >> 28;
    size_t at = 0;

    /* A part has fewer ticks, and the bits after them tell how many (common/net/playback.c). */
    if ((body[0x17] & 0x0C) == 0x08) {
        mask &= body[0x17] & 0x80 ? 7 : body[0x17] & 0x40 ? 1 : 3;
    }

    for (int word = 0; word < 4; word++) {
        if (!(mask >> word & 1)) {
            continue;
        }

        const size_t start = at;
        int last = 0;

        for (int flip = 0; flip < 3 && !last; flip++) {
            if (take_bits(bits, room, &at, 4) < 0 || (last = take_bits(bits, room, &at, 1)) < 0) {
                return 0;
            }
        }

        if (!last) {
            at = start + 19;
        }

        if (at > room * 8) {
            return 0;
        }
    }

    return 8 + (at + 7) / 8;
}

static int stream_valid(const uint8_t* body, size_t size) {
    const size_t pad = mp_pad_bytes(body, size);
    const size_t tail = pad && (le32(body + 0x14) & 0x01000000u) ? PLAYER_STREAM_EXTENSION : 0;

    return pad && size == PLAYER_STREAM_HEAD + pad + tail;
}

static int hero(const struct mp_world* world, unsigned slot) {
    return slot < MP_ROOM_MAX && (world->heroes >> slot & 1);
}

/* The word names a guber the map can have, or nothing. The slot indexes its category's pool; heroes
 * (0) and vehicles (2) are looked up by the whole id. */
static int guber(const struct mp_world* world, const uint8_t* p) {
    const uint32_t id = le32(p);
    const unsigned category = id >> 24 & 0x0F;

    return id == 0xFFFFFFFFu || category == 0 || category == 2
           || (category < MP_GUBERS && (int)(id & 0xFFF) < world->gubers[category]);
}

static int damage_valid(
    const uint8_t* body, const struct mp_sender* from, const struct mp_world* world
) {
    const unsigned kind = body[MINE_KIND];

    if (kind == KIND_MINE) {
        return guber(world, body + MINE_GUBER)
               && (le32(body + MINE_NUMBER) >> 16) < (unsigned)mp_slots(from->capacity);
    }

    /* 0x006F6A68 does nothing with a kind below 6. */
    return (kind & 0x7F) >= 6 && guber(world, body + 0x0C) && guber(world, body + 0x10);
}

/* The kill feed draws a weapon's icon, a text and says a line by these. */
#define KILL_VARIANTS 26
#define KILL_TEXT_FIRST 0x2C49
#define KILL_TEXT_LAST 0x2C58
#define KILL_VOICE_FIRST 0x58E
#define KILL_VOICE_LAST 0x59F

static int between(int value, int first, int last) {
    return value == -1 || (value >= first && value <= last);
}

static int kill_valid(
    const uint8_t* body, const struct mp_sender* from, const struct mp_world* world
) {
    return (body[0] == 0xFF || hero(world, body[0])) && owns(from, body[2]) && hero(world, body[2])
           && body[4] < KILL_VARIANTS && guber(world, body + 8)
           && between((int16_t)(body[0x10] | body[0x11] << 8), KILL_TEXT_FIRST, KILL_TEXT_LAST)
           && between((int16_t)(body[0x12] | body[0x13] << 8), KILL_VOICE_FIRST, KILL_VOICE_LAST)
           && world->kills_free > 0;
}

static int join_request_valid(const uint8_t* body, const struct mp_sender* from) {
    const uint32_t players = le32(body);

    /* 0x00160068 adds the two counts and writes a kept place for each of the second. */
    return !from->host && players >= 1 && players <= MP_LOCAL_MAX
           && le32(body + 0x0C) <= (unsigned)mp_slots(from->capacity) - players
           && terminated(body + 0x30, 16) && terminated(body + 0x40, 16)
           && terminated(body + 0x50, 5);
}

static int slot_update_valid(const uint8_t* body, const struct mp_sender* from) {
    /* The host tells another console about its slot; anybody else speaks for a slot of their own. */
    return le32(body) < (unsigned)mp_slots(from->capacity) && (from->host || owns(from, le32(body)))
           && body[6] <= SLOT_LOADED && terminated(body + 7, 16) && terminated(body + 0x17, 5);
}

static int join_answer_valid(const uint8_t* body, const struct mp_sender* from) {
    const uint32_t answer = le32(body);

    if (!from->host || answer < JOIN_ACCEPTED || answer > JOIN_REFUSED_ACCOUNT
        || body[4] >= mp_slots(from->capacity)) {
        return 0;
    }

    for (int i = 0; i < MP_DISC_SLOTS; i++) {
        if (!terminated(body + 5 + i * 16, 16) || !terminated(body + 0xA5 + i * 8, 8)) {
            return 0;
        }
    }

    return 1;
}

/* The game cuts the byte to 4 bits in a room of its own ids. */
static int slot_or_nobody(unsigned byte, const struct mp_sender* from) {
    return byte == 0xFF
           || (from->capacity > MP_NARROW ? byte : byte & 0x0F)
                  < (unsigned)mp_slots(from->capacity);
}

static int body_valid(
    int channel,
    const uint8_t* body,
    size_t size,
    const struct mp_sender* from,
    const struct mp_world* world
) {
    switch (channel) {
        case CHANNEL_PLAYER_STATE_CHANGE:
            return size == 0x1C && owns(from, body[0]);
        case CHANNEL_DAMAGE_EVENT:
            return size == 0x1C && damage_valid(body, from, world);
        case CHANNEL_PROXIMITY_TRIGGER:
            return size == 3;
        case CHANNEL_VEHICLE_UPDATE:
            /* Another type of guber than the vehicles' is no vehicle's state. */
            return size >= 8 && size == (body[0] & 4 ? 0x12u : 0x18u) && (body[7] & 0x0F) == 2;
        case CHANNEL_PLAYER_KILLED:
            return size == 0x18 && kill_valid(body, from, world);
        case CHANNEL_MATCH_STATE:
            return size == MATCH_STATE_BYTES && from->host;
        case CHANNEL_PLAYER_STATE_STREAM:
            return stream_valid(body, size);
        case CHANNEL_PLAYER_SPAWN:
            return size == 0x20 && owns(from, body[0]);
        case CHANNEL_OBJECT_LINK:
            return size == 8 && world->mobys > 0 && le32(body) < (uint32_t)world->mobys;
        case CHANNEL_GUBER_EVENT:
            /* Without a free node the game writes the event to address zero. */
            return size >= 12 && size == 12 + (le32(body) >> 4 & 0x3F) && guber(world, body + 8)
                   && world->events_free > 1;
        case CHANNEL_HIT_CLAIM:
            return size == OPENRAC_NET_CLAIM && owns(from, body[1])
                   && openrac_net_hits_valid(body, size);
        case CHANNEL_WEAPON_FIRE:
            return size == 0x28 && owns(from, (unsigned)mp_shot_slot(body, from->capacity))
                   && guber(world, body + 8);
        case CHANNEL_KNOCKBACK:
            /* It names who is pushed, who need not be the sender's. */
            return size == 0x10 && hero(world, (unsigned)mp_push_slot(body, from->capacity))
                   && finite(body, 3);
        case CHANNEL_JUGGERNAUT:
            return size == 1 && slot_or_nobody(body[0], from);
        case CHANNEL_PLAY_ON_ALONE:
            return size == 1 && from->host && slot_or_nobody(body[0], from);
        case CHANNEL_ROOM_JOIN_REQUEST:
            return size == 0x58 && join_request_valid(body, from);
        case CHANNEL_SLOT_UPDATE:
            return size == 0x20 && slot_update_valid(body, from);
        case CHANNEL_ROOM_JOIN_ANSWER:
            return size == 0xF8 && join_answer_valid(body, from);
        case CHANNEL_TALKING_FLAG:
            return size == 4 && le32(body) <= 1;
        case CHANNEL_MATCH_RULES:
            return size == 0x58 && from->host;
        default:
            return 0;
    }
}

int mp_message_valid(
    int channel,
    const uint8_t* body,
    size_t size,
    const struct mp_sender* from,
    const struct mp_world* world
) {
    if (from->client < 0 || from->client >= mp_slots(from->capacity) || size == 0
        || (!world && channel < CHANNEL_ROOM_JOIN_REQUEST)) {
        return 0;
    }

    return body_valid(channel, body, size, from, world)
           && mp_ids_valid(channel, body, from->capacity);
}

/* A slot's bytes in the settings: its client, team, skin and state. */
static int slot_valid(unsigned client, unsigned team, unsigned skin, unsigned state, int slots) {
    return (client == 0xFF || client < (unsigned)slots) && (team == 0xFF || team < (unsigned)slots)
           && (skin == 0xFF || skin < MP_SKINS) && state <= SLOT_LOADED;
}

static int settings_valid(const uint8_t* data, int slots) {
    for (int i = 0; i < MP_DISC_SLOTS; i++) {
        if (!terminated(data + SETTINGS_NAMES + i * 16, 16)
            || !terminated(data + SETTINGS_CLANS + i * 8, 8)
            || !slot_valid(
                data[SETTINGS_CLIENTS + i],
                data[SETTINGS_TEAMS + i],
                data[SETTINGS_SKINS + i],
                data[SETTINGS_STATES + i],
                slots
            )) {
            return 0;
        }
    }

    return data[SETTINGS_PLAYERS] <= slots
           && rac4_mp_level(data[SETTINGS_LEVEL] | data[SETTINGS_LEVEL + 1] << 8, 1)
           && data[SETTINGS_MODE] < MP_MODES && finite(data + SETTINGS_RANKS, 2 * MP_DISC_SLOTS);
}

int mp_settings_wide_valid(const uint8_t rows[MP_SETTINGS_WIDE], const struct mp_sender* from) {
    enum {
        ROWS = MP_ROOM_MAX - MP_DISC_SLOTS
    };

    const int slots = mp_slots(from->capacity);

    for (int i = 0; i < ROWS; i++) {
        const unsigned client = rows[ROWS * WIDE_CLIENTS_AT + i];

        /* The room ends before some of the rows. */
        if (!terminated(rows + ROWS * WIDE_NAMES_AT + i * 16, 16)
            || !terminated(rows + ROWS * WIDE_CLANS_AT + i * 8, 8)
            || (client != 0xFF && i + MP_DISC_SLOTS >= slots)
            || !slot_valid(
                client,
                rows[ROWS * WIDE_TEAMS_AT + i],
                rows[ROWS * WIDE_SKINS_AT + i],
                rows[ROWS * WIDE_STATES_AT + i],
                slots
            )) {
            return 0;
        }
    }

    return from->host && slots > MP_DISC_SLOTS && finite(rows + ROWS * WIDE_RANKS_AT, 2 * ROWS);
}

int mp_object_valid(int type, const uint8_t* data, size_t size, const struct mp_sender* from) {
    if (type == OBJECT_GAME_SETTINGS) {
        return size == GAME_SETTINGS_BYTES && from->host
               && settings_valid(data, mp_slots(from->capacity));
    }

    return type == OBJECT_PLAYER_DATA && size == PLAYER_DATA_BYTES
           && owns(from, le32(data + PLAYER_SLOT));
}
