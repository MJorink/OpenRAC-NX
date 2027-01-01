/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What the player does online, for the launcher's Discord presence (openrac_game_presence): the
 * stage, and the room's map, mode and players once there is one. */
#include <stdio.h>
#include <string.h>

#include "coop_online.h"
#include "mp_front.h"
#include "mp_front_live.h"
#include "mp_match.h"
#include "mp_net.h"
#include "openrac/game_host.h"
#include "rac4_game.h"

static const char* mode_name(int mode, gaddr rules) {
    switch (mode) {
        case MODE_CONQUEST:
            return "conquest";
        case MODE_CAPTURE_THE_FLAG:
            return "ctf";
        case MODE_DEATHMATCH:
            return rac4_front_teams(mode, G(rules)) ? "team-deathmatch" : "deathmatch";
        case MODE_KING_OF_THE_HILL:
            return "king-of-the-hill";
        case MODE_JUGGERNAUT:
            return "juggernaut";
        default:
            return NULL;
    }
}

static const char* stage_name(const struct mp_client* c) {
    switch (rac4_mp_match_phase()) {
        case MATCH_NONE:
            return c->phase == MP_READY ? "lobby" : "menus";
        case MATCH_STARTING:
        case MATCH_PLAYING:
            return "match";
        default:
            /* Back from a match, until its results were seen. */
            return rac4_mp_match_played(0) ? "results" : "staging";
    }
}

int rac4_mp_presence(char* out, int size) {
    const struct mp_client* c = rac4_mp_client();

    if (!c || c->phase == MP_CLOSED) {
        snprintf(out, (size_t)size, "%s", rac4_front_is_open() ? "multiplayer stage=menus" : "");
        return 1;
    }

    if (c->room.in && c->room.campaign) {
        snprintf(
            out,
            (size_t)size,
            "multiplayer stage=%s mode=campaign players=%d max=%d",
            c->room.started ? "match" : "staging",
            c->room.count,
            c->room.capacity
        );
        return 1;
    }

    int at = snprintf(out, (size_t)size, "multiplayer stage=%s", stage_name(c));

    const gaddr settings = RAC4_HERE(gaddr, NET_SETTINGS);

    const gaddr rules = RAC4_HERE(gaddr, NET_RULES);

    if (!c->room.in || !settings || !rules || at >= size) {
        return 1;
    }

    const char* mode = mode_name(GREF(uint8_t, settings + SETTINGS_MODE), rules);
    const int level = GREF(int16_t, settings + SETTINGS_LEVEL);

    if (rac4_front_map_of(level) >= 0) {
        at += snprintf(out + at, (size_t)(size - at), " map=%d", level);
    }

    if (mode && at < size) {
        at += snprintf(out + at, (size_t)(size - at), " mode=%s", mode);
    }

    if (at < size) {
        snprintf(
            out + at, (size_t)(size - at), " players=%d max=%d", c->room.count, c->room.capacity
        );
    }

    return 1;
}

/* ---- What friends see ---- */

/* A friend's launcher may lack this one's language, and the hub takes plain letters only. */
static int is_plain(const char* text) {
    for (const char* p = text; *p != 0; p++) {
        if (*p < 0x20 || *p > 0x7E) {
            return 0;
        }
    }

    return text[0] != 0;
}

/* "In match", "In match: Conquest, Sarathos", or as much of it as fits. */
static void say_stage(char* out, size_t size, const char* stage, const char* what, const char* at) {
    int length = snprintf(out, size, "%s", stage);

    if (is_plain(what)) {
        length = snprintf(out, size, "%s: %s", stage, what);
    }
    if (is_plain(what) && is_plain(at) && (size_t)length + 2 + strlen(at) < size) {
        snprintf(out + length, size - (size_t)length, ", %s", at);
    }
}

void rac4_mp_status(char* out, size_t size) {
    const struct mp_client* c = rac4_mp_client();
    const struct coop_room* campaign = rac4_coop_room();

    if (c == NULL || !c->room.in) {
        snprintf(out, size, "In lobby");
        return;
    }

    if (c->room.campaign) {
        openrac_front_planet planet = {0};

        if (campaign->in && campaign->known) {
            /* The campaign goes on from the level it began in. */
            const int now = GREF(int32_t, CURRENT_LEVEL);
            const int level =
                campaign->playing && now >= MP_COOP_LEVEL_FIRST && now <= MP_COOP_LEVEL_LAST
                    ? now
                    : campaign->plan.level;

            rac4_front_planet(&planet, level - (MP_COOP_LEVEL_FIRST - 1));
        }
        say_stage(
            out, size, c->room.started ? "Playing" : "In staging", "Campaign", planet.name
        );
        return;
    }

    const gaddr settings = RAC4_HERE(gaddr, NET_SETTINGS);
    const gaddr rules = RAC4_HERE(gaddr, NET_RULES);
    const char* mode = "";
    const char* map = "";

    if (settings != 0 && rules != 0) {
        const int number = GREF(uint8_t, settings + SETTINGS_MODE);

        mode = rac4_front_mode_name(number, rac4_front_teams(number, G(rules)));
        map = rac4_front_map_name(rac4_front_map_of(GREF(int16_t, settings + SETTINGS_LEVEL)));
    }

    say_stage(out, size, openrac_online.match ? "In match" : "In staging", mode, map);
}
