/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See coop_room.h. The menu says what the player wants; here is where it stands. The game goes on
 * at the main menu while the room waits, so that the player can look at the options meanwhile, but
 * not into a level: the match begins at the main menu. */
#include "coop_room.h"

#include <rac5_version.h>
#include <stdio.h>
#include <string.h>

#include "coop.h"
#include "coop_start.h"
#include "openrac/coop_link.h"
#include "openrac/game_host.h"
#include "openrac/match_room.h"

static struct {
    int wanted; /* the player asked for a room, and has not left it */
    int first;  /* he opened it */
    char why[160];
    enum openrac_match_room_reason reason; /* what `why` is about */
} s;

struct coop_party rac5_coop_party(const char* server, const char* code) {
    return (struct coop_party){.server = server,
                               .code = code,
                               .family = RAC5_COOP_FAMILY,
                               .name = code != NULL ? "Player 2" : "Player 1",
                               .build = rac5_coop_build()};
}

/* Why no room can be opened now, NULL when one can, and in `*obstacle` what that is about. */
static const char* cannot_open(enum openrac_match_room_reason* obstacle) {
    /* A mod changes the game at one computer only. */
    if (openrac_game_online_mod(0).id != NULL) {
        *obstacle = OPENRAC_MATCH_ROOM_MODS;
        return "Turn the mods off to play with another computer.";
    }

    /* The match begins there. */
    if (!rac5_coop_at_title()) {
        *obstacle = OPENRAC_MATCH_ROOM_ELSEWHERE;
        return "Go to the title menu to play with another computer.";
    }

    /* The thread that was on its way to a server ends soon. */
    if (coop_link_party_state() == COOP_PARTY_ENDING) {
        *obstacle = OPENRAC_MATCH_ROOM_CLOSING;
        return "The last room is being closed.";
    }

    *obstacle = OPENRAC_MATCH_ROOM_NO_REASON;

    return NULL;
}

/* Whether the other player is in the room or in the match. */
static int other_is_here(void) {
    const struct coop_link* link = coop_link_party_link();
    const unsigned here = link != NULL ? link->here() : 0;

    /* A bit for each of the two. */
    return (here & (here - 1)) != 0;
}

/* Where the player stands, by the match first and then by the way to it. */
static enum openrac_match_room_state state_now(void) {
    /* The match, once there is one. */
    switch (rac5_coop_phase()) {
        case RAC5_COOP_STARTING:
            return OPENRAC_MATCH_ROOM_STARTING;
        case RAC5_COOP_PLAYING:
            return OPENRAC_MATCH_ROOM_PLAYING;
        case RAC5_COOP_ALONE:
            return OPENRAC_MATCH_ROOM_ALONE;
        default:
            break;
    }

    /* No room. */
    if (!s.wanted) {
        return OPENRAC_MATCH_ROOM_NONE;
    }

    return coop_link_party_state() == COOP_PARTY_OPEN ? OPENRAC_MATCH_ROOM_WAITING
                                                      : OPENRAC_MATCH_ROOM_OPENING;
}

static void look(struct openrac_match_room_view* out) {
    memset(out, 0, sizeof *out);
    out->state = state_now();
    out->first = rac5_coop_phase() != RAC5_COOP_OFF ? rac5_coop_own() == 0 : s.first;
    out->other = other_is_here();
    out->delay_ms = rac5_coop_delay_ms();
    snprintf(out->code, sizeof out->code, "%s", coop_link_party_code());
    snprintf(out->why, sizeof out->why, "%s", s.why[0] != 0 ? s.why : rac5_coop_ended());
    out->reason = s.why[0] != 0 ? s.reason : rac5_coop_ended_by();
    out->cannot = cannot_open(&out->obstacle);
}

static void leave(void) {
    s.wanted = 0;

    /* In a match, or on the way to one. */
    if (rac5_coop_phase() != RAC5_COOP_OFF) {
        rac5_coop_leave(OPENRAC_MATCH_ROOM_NO_REASON, NULL);
        return;
    }

    coop_link_party_close();
}

static void open_room(const char* server, const char* code) {
    enum openrac_match_room_reason obstacle;

    /* One at a time, and only from where it can begin. */
    if (state_now() != OPENRAC_MATCH_ROOM_NONE || cannot_open(&obstacle) != NULL) {
        return;
    }

    const struct coop_party party = rac5_coop_party(server, code);

    s.why[0] = 0;
    s.first = code == NULL;
    s.wanted = coop_link_party_begin(&party);
}

/* The room is over before the match, and the player is told why. */
static void close_room(enum openrac_match_room_reason reason, const char* why) {
    snprintf(s.why, sizeof s.why, "%s", why);
    s.reason = reason;
    s.wanted = 0;
    rac5_coop_leave(OPENRAC_MATCH_ROOM_NO_REASON, NULL);
    coop_link_party_close();
}

void rac5_coop_room_tick(void) {
    /* No room, or a match that has begun: coop.c has it. */
    if (!s.wanted || rac5_coop_on()) {
        return;
    }

    /* A level is loaded over the front end: there is no coming back to a match from there. */
    if (!rac5_coop_in_front_end()) {
        close_room(OPENRAC_MATCH_ROOM_ELSEWHERE, "you left the title menu");
        return;
    }

    /* As far as the thread and the server have brought it. */
    switch (coop_link_party_state()) {
        case COOP_PARTY_FAILED:
            close_room(coop_link_party_reason(), coop_link_party_trouble());
            break;
        case COOP_PARTY_OPEN: {
            const struct coop_link* link = coop_link_party_link();

            /* The server closed it, or the other player did. */
            if (link->here() == 0) {
                close_room(coop_link_party_reason(), coop_link_party_trouble());
            } else if (rac5_coop_phase() == RAC5_COOP_OFF) {
                rac5_coop_meet(link, s.first ? 0 : 1);
            }

            break;
        }
        case COOP_PARTY_OFF:
        case COOP_PARTY_ENDING:
            /* The match is over, and has closed the link: its own reason stands. */
            s.wanted = 0;
            break;
        default:
            break; /* on its way */
    }
}

void rac5_coop_room_install(void) {
    static const struct openrac_match_room ROOM = {look, open_room, leave};

    openrac_game_match_room = &ROOM;
}
