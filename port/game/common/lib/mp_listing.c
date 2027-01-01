/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See openrac/mp_listing.h. */
#include "openrac/mp_listing.h"

#include <string.h>

#include "mp_filter_rows.h"
#include "openrac/social.h"

#define FLAGS 63
#define ROOM_MOST 24
#define PLATFORMS 31
#define INPUTS 63
#define PING_MOST 2000
#define HIDDEN 255 /* a card its owner keeps private */
#define KEY_LENGTH 64

int openrac_listing_read(openrac_listing* out, openrac_net_reader* r, int admin) {
    openrac_listing row = {.host_platform = -1, .host_input = -1};

    if (r->n < 15) {
        return 0;
    }

    row.revision = openrac_net_read_i32(r);
    row.flags = openrac_net_read_u8(r);
    row.started = openrac_net_read_u8(r);
    row.reserved = openrac_net_read_u8(r);
    row.platforms = openrac_net_read_u8(r);
    row.inputs = openrac_net_read_u8(r);
    row.host_ms = (int16_t)openrac_net_read_u16(r);
    row.ping = (int16_t)openrac_net_read_u16(r);
    row.voice = (row.flags & OPENRAC_LISTING_VOICE) != 0;

    if (!openrac_net_read_field(r, row.host_key, sizeof row.host_key) || row.revision == 0
        || (row.flags & ~FLAGS) || row.started > 1 || row.reserved > ROOM_MOST
        || row.platforms == 0 || row.platforms > PLATFORMS || row.inputs == 0
        || row.inputs > INPUTS || row.host_ms < -1 || row.ping < -1
        || (row.host_key[0] != 0
            && strspn(row.host_key, "0123456789abcdef") != KEY_LENGTH)) {
        return 0;
    }

    if (admin) {
        if (r->n < 7) {
            return 0;
        }

        const int platform = openrac_net_read_u8(r), input = openrac_net_read_u8(r);

        row.most_ping = openrac_net_read_u16(r);
        row.voice = openrac_net_read_u8(r);
        row.removes_idle = openrac_net_read_u8(r);
        row.denial = openrac_net_read_u8(r);

        if (!((platform < 5 && input < 6) || (platform == HIDDEN && input == HIDDEN))
            || row.most_ping > PING_MOST || row.voice > 2 || row.removes_idle > 1
            || (row.voice != 0) != ((row.flags & OPENRAC_LISTING_VOICE) != 0)) {
            return 0;
        }

        row.host_platform = platform == HIDDEN ? -1 : platform;
        row.host_input = input == HIDDEN ? -1 : input;
    }

    *out = row;

    return 1;
}

const char* openrac_listing_denial(const openrac_listing* listing) {
    static const char* const REASONS[] =
        {"",
         "Trusted players only.",
         "Platform not allowed.",
         "Switch input devices.",
         "Measuring ping.",
         "Ping too high.",
         "Different game version.",
         "Too many players for this game version."};
    const int count = (int)(sizeof REASONS / sizeof REASONS[0]);

    if (listing->denial != 0) {
        return REASONS[listing->denial > 0 && listing->denial < count ? listing->denial : 6];
    }

    return listing->flags & OPENRAC_LISTING_FULL ? "Game full."
           : listing->started                    ? "Match already started."
                                                 : "";
}

int openrac_listing_hidden(const openrac_listing* listing) {
    const int platforms = mp_filter_platforms(0);
    const int inputs = mp_filter_inputs(mp_filter_choice(0, MP_FILTER_INPUT));
    const int most = mp_filter_ping(0);

    /* Nothing is known from a server without filters, so nothing is hidden for it. */
    if (listing->revision == 0) {
        return 0;
    }

    /* A private card is never one of the devices asked for. */
    if ((platforms != PLATFORMS
         && (listing->host_platform < 0 || !(platforms & 1 << listing->host_platform)))
        || (inputs != INPUTS && (listing->host_input < 0 || !(inputs & 1 << listing->host_input)))
        || (most != 0 && (listing->ping < 0 || listing->ping > most))) {
        return 1;
    }

    return (mp_filter_choice(0, MP_FILTER_BLOCKS) && openrac_social_blocked(listing->host_key))
           || (mp_filter_choice(0, MP_FILTER_TRUST) && !(listing->flags & OPENRAC_LISTING_TRUSTED))
           || (mp_filter_choice(0, MP_FILTER_VOICE) && !(listing->flags & OPENRAC_LISTING_VOICE))
           || (mp_filter_choice(0, MP_FILTER_AVAILABLE) && openrac_listing_denial(listing)[0] != 0);
}
