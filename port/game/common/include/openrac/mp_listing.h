/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What a server says of an open game beside its advert: the suffix of a LIST2 row (the Server's
 * docs/protocol.md). Up Your Arsenal reads it in mp_filters.h. */
#ifndef OPENRAC_MP_LISTING_H
#define OPENRAC_MP_LISTING_H

#include "openrac/net_frame.h"

enum {
    OPENRAC_LISTING_LOCKED = 1,
    OPENRAC_LISTING_FULL = 2,
    OPENRAC_LISTING_VOICE = 4,
    OPENRAC_LISTING_HIDDEN = 8,
    OPENRAC_LISTING_TRUSTED = 16,
    OPENRAC_LISTING_SUITS = 32 /* the server would choose it for this player */
};

typedef struct {
    int32_t revision; /* 0: nothing is known */
    int flags, started, reserved;
    int platforms, inputs;   /* who may enter, a bit for each number of a card */
    int host_ms, ping;       /* the host's, and an estimate for this player; -1 unknown */
    char host_key[65];
    int host_platform, host_input; /* -1 hidden */
    int most_ping, voice, removes_idle;
    int denial; /* why this player may not enter, 0 for nothing the server knows of */
} openrac_listing;

/* Reads a suffix; `admin`: the server took EXT_ADMIN. Returns 0 for a broken one. */
int openrac_listing_read(openrac_listing* out, openrac_net_reader* r, int admin);

/* Why this player cannot enter, in English, "" when they can. */
const char* openrac_listing_denial(const openrac_listing* listing);

/* Whether the player's filters (mp_filter_rows.h) hide it. */
int openrac_listing_hidden(const openrac_listing* listing);

#endif
