/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * RAC3 room policy. Only the server's public projection belongs in the browser.
 */
#ifndef OPENRAC_RAC3_MP_FILTERS_H
#define OPENRAC_RAC3_MP_FILTERS_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "../../common/lib/mp_filter_rows.h"

/* Start a bounded background sweep when the city picker opens. */
void mp_city_open(void);
/* Return a connection time in ms by catalog index, or -1 if unavailable. */
int mp_city_ping(int index);
/* Map a row sorted by connection time to its stable catalog index, unknown last. */
int mp_city_sorted(int row);
/* Return nonzero until the current sweep finishes. */
int mp_city_measuring(void);

#define MP_POLICY_VERSION 1
#define MP_LOCKED 1
#define MP_FULL 2
#define MP_VOICE 4
#define MP_HIDDEN 8
#define MP_TRUSTED 16
#define MP_SUITS 32
#define MP_OPEN_MATCH 64 /* Its running match takes this console's players (mp_late.h). */
#define MP_PASSWORD_BYTES 32
#define MP_POLICY_KEYS 64

typedef struct {
    int32_t revision;
    int flags, phase, reserved, platforms, inputs;
    int host_ms, latency_ms;
    char host_key[65];
    int host_platform, host_input; /* -1 for a private or missing card. */
    int max_ping, voice_mode, remove_idle, denial;
    int map, mode; /* The map overlay and game mode from the advert. */
    int custom;    /* The server's number of a custom map, 0 for one of the disc. */
} mp_listing;

/* LIST2 follows the v1 advert with this exact public suffix. Validate lengths
 * before reading any field, including the optional public root key. */
static inline size_t mp_listing_read(mp_listing* out, const uint8_t* data, size_t size) {
    if (size < 15) {
        return 0;
    }

    const int len = data[13] << 8 | data[14];
    const size_t n = len == 0xFFFF ? 0 : (size_t)len;

    if ((n && n != 64) || size < 15 + n || (data[4] & ~127) || data[5] > 1 || data[6] > 24
        || !data[7] || data[7] > 31 || !data[8] || data[8] > 63) {
        return 0;
    }

    for (size_t i = 0; i < n; ++i) {
        const int c = data[15 + i];

        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return 0;
        }
    }

    memset(out, 0, sizeof *out);
    out->host_platform = out->host_input = -1;
    out->voice_mode = !!(data[4] & MP_VOICE);
    out->revision = (int32_t)((uint32_t)data[0] << 24 | data[1] << 16 | data[2] << 8 | data[3]);
    out->flags = data[4];
    out->phase = data[5];
    out->reserved = data[6];
    out->platforms = data[7];
    out->inputs = data[8];
    out->host_ms = (int16_t)(data[9] << 8 | data[10]);
    out->latency_ms = (int16_t)(data[11] << 8 | data[12]);
    memcpy(out->host_key, data + 15, n);
    out->host_key[n] = 0;

    return out->revision && out->host_ms >= -1 && out->latency_ms >= -1 ? 15 + n : 0;
}

/* The seven extra bytes follow the public key only when HELLO acknowledged EXT_ADMIN. */
static inline size_t mp_listing_decode(
    mp_listing* out, const uint8_t* data, size_t size, int admin
) {
    const size_t used = mp_listing_read(out, data, size);

    if (!admin || !used) {
        return used;
    }

    const uint8_t* p = data + used;

    if (size - used < 7 || !((p[0] < 5 && p[1] < 6) || (p[0] == 255 && p[1] == 255))
        || (p[2] << 8 | p[3]) > 2000 || p[4] > 2 || !!p[4] != out->voice_mode || p[5] > 1
        || p[6] > 7) {
        return 0;
    }

    out->host_platform = p[0] == 255 ? -1 : p[0];
    out->host_input = p[1] == 255 ? -1 : p[1];
    out->max_ping = p[2] << 8 | p[3];
    out->voice_mode = p[4];
    out->remove_idle = p[5];
    out->denial = p[6];

    return used + 7;
}

/* A verified account can carry a server-issued space, hash and four hex digits after its name. */
static inline int mp_label_valid(const uint8_t* text, size_t size) {
    if (size >= 7 && size <= 22 && text[size - 6] == ' ' && text[size - 5] == '#') {
        size_t i = size - 4;

        while (i < size
               && ((text[i] >= '0' && text[i] <= '9') || (text[i] >= 'A' && text[i] <= 'F'))) {
            ++i;
        }

        if (i == size) {
            size -= 6;
        }
    }

    if (!size || size > 16 || text[0] == ' ' || text[size - 1] == ' ') {
        return 0;
    }

    for (size_t i = 0; i < size; ++i) {
        if (text[i] < 32 || text[i] > 126) {
            return 0;
        }
    }

    return 1;
}

/* MP_PROTOCOL 4.3.3 packs the map and mode into GenericField3. */
static inline int mp_advert_valid(
    int min, int max, int level, int rules, uint32_t packed, int status, int capacity
) {
    const int map = (packed >> 3) & 31;

    return map >= 1 && map <= 16 && min >= 0 && min <= capacity && min <= max && max > 0
           && max <= 24 && capacity > 0 && capacity <= 24 && level >= 0 && rules >= 0 && rules <= 2
           && ((packed >> 11) & 3) < 3 && status >= 0 && status <= 3;
}

/* Copy an account's private key list from the launcher. Pass zero on account change. */
int mp_filters_profile(const char (*keys)[65], int count);
/* Refresh once on login and after changing the launcher's block list. */
void mp_filters_refresh_blocks(void);
/* Applies the launcher's complete list of blocked keys on the game thread. */
void mp_filters_read_blocks(const char* answer);
/* Resolve a current roster session to its blocked state. */
int mp_filters_blocked(int32_t session);
/* Return a short explanation, empty for an open seat. A password prompt is joinable. */
const char* mp_filter_reason(int32_t world);
/* A listed game can be joined when its server rules and local width allow it. */
int mp_filter_joinable(int32_t world);
/* Return the negotiated server protocol range, or zero for a legacy reply. */
int mp_filter_protocol(int* lower, int* upper);

/* All three disc forms use fixed buffers. A full field must not consume the
 * adjacent spectator password, host type or stack padding. */
static inline void mp_password_read(char out[33], const uint8_t* field) {
    size_t n = 0;

    while (n < MP_PASSWORD_BYTES && field[n]) {
        out[n] = (char)field[n];
        ++n;
    }

    out[n] = 0;
}

int mp_filters_secure(void);
int mp_filters_prompt(void);
unsigned mp_filters_keyboard_begin(void);
void mp_filters_keyboard_end(unsigned generation, const char* password);
void mp_filters_unlock(int32_t session, const char* password);

/* Where the player asked in the launcher to play: a friend's invitation or a server. */
typedef struct {
    unsigned serial; /* another one for each time they asked, 0 for none in the last ten minutes */
    char address[261]; /* "host:port" or "[v6]:port" */
    char code[33];     /* the room's, "" for the server alone */
} mp_opened;

/* Asks the launcher, at most every few seconds. */
const mp_opened* mp_filters_invitation(void);
int32_t mp_filters_code_world(const char* code);
int mp_filters_action(int32_t session, int action);
int mp_filters_kick(int32_t session);
int mp_filters_count(void);
unsigned mp_filters_actions(int32_t session);
const char* mp_filters_label(int32_t session, int action);

#endif
