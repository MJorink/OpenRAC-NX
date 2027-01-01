/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See mp_log.h. */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "mp_log.h"
#include "mp_match.h"
#include "mp_net.h"
#include "openrac/game_host.h"

struct seen {
    int link, session, reason; /* why the link ended */
    int room, count, host, me;
    int match;
    unsigned dropped; /* messages that were refused */
};

void rac4_mp_log(const char* format, ...) {
    char text[256] = "rac4: online: ";
    const size_t used = strlen(text);
    va_list args;

    va_start(args, format);
    vsnprintf(text + used, sizeof text - used, format, args);
    va_end(args);
    openrac_game_note(text);
}

static const char* link_name(int phase) {
    static const char* const names[] =
        {[MP_CLOSED] = "closed",
         [MP_GREETING] = "greeting",
         [MP_OFFER] = "greeted",
         [MP_CHALLENGE] = "logging in",
         [MP_PROOF] = "logging in",
         [MP_RESUMING] = "asking for its place back",
         [MP_READY] = "ready"};

    return phase >= 0 && phase < (int)(sizeof names / sizeof *names) ? names[phase] : "none";
}

static const char* match_name(int phase) {
    static const char* const names[] =
        {[MATCH_NONE] = "none",
         [MATCH_ENTERING] = "entering a room",
         [MATCH_SETTINGS] = "waiting for its settings",
         [MATCH_ASKING] = "asking for a slot",
         [MATCH_STAGING] = "staging",
         [MATCH_STARTING] = "starting",
         [MATCH_PLAYING] = "playing"};

    return phase >= 0 && phase < (int)(sizeof names / sizeof *names) ? names[phase] : "?";
}

void rac4_mp_log_changes(void) {
    static struct seen last = {.link = -1};
    const struct mp_client* c = rac4_mp_client();
    struct seen now = {.link = -1, .reason = rac4_mp_ended(), .match = rac4_mp_match_phase()};

    if (c) {
        now.link = c->phase;
        now.session = c->session;
        now.room = c->room.in;
        now.count = c->room.in ? c->room.count : 0;
        now.host = c->room.in ? mp_client_host(c) : -1;
        now.me = c->room.in ? mp_client_index(c) : -1;
        now.dropped = c->dropped;
    }

    if (now.link != last.link || now.session != last.session || now.reason != last.reason) {
        rac4_mp_log("link %s, session %d, reason %d", link_name(now.link), now.session, now.reason);
    }

    if (now.room != last.room || now.count != last.count || now.host != last.host
        || now.me != last.me) {
        if (now.room) {
            rac4_mp_log(
                "in a room of %d consoles, client %d, host %d", now.count, now.me, now.host
            );
        } else if (last.room) {
            rac4_mp_log("out of the room");
        }
    }

    if (now.match != last.match) {
        rac4_mp_log("match: %s", match_name(now.match));

        /* Told once a match: a broken console would fill the file with them. */
        if (last.match == MATCH_PLAYING && now.dropped) {
            rac4_mp_log("%u messages refused so far", now.dropped);
        }
    }

    last = now;
}
