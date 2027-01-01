/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See mp_probe.h. The variable is one of
 *
 *   host ADDRESS NAME PLAYERS MAP MODE [TEAMS]    makes a room and starts once PLAYERS are in it and ready
 *   join ADDRESS NAME                             enters the first room listed
 *
 * With OPENRAC_RAC4_MP_DUEL=KILLS the match ends after that many kills, and every console but the host's
 * puts its hero right beside the host's, facing him, every two seconds: a script only has to fire.
 *
 * It writes to stderr each change of the link and the match, and twice a second in a match where this
 * console sees every player: "mp-probe see t=MS slot=N client=N state=N x y z hp=N", with the health
 * this console sees. */
#include "mp_probe.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mp_front.h"
#include "mp_front_live.h"
#include "mp_layout.h"
#include "mp_match.h"
#include "mp_net.h"
#include "mp_results.h"
#include "mp_wide.h"
#include "openrac/game_host.h"
#include "openrac/host_env.h"
#include "rac4_game.h"

#define TICKS 0x0021DDB8u /* the game's, 59.94 a second */
#define IN_MATCH 0x0021E6B4u
#define HEROES_HERE 0x0021DDA4u /* the number of them on this console */
#define PICTURE_RATE 0x0021DF60u
#define FIELDS 0x0021E054u /* the vertical blanks */
#define ROOM_CLOCK 0x00172378u
#define TRAFFIC_MS 5000
#define LOOK_MS 50  /* game_checks/rac4/online.py measures from these */
#define ASK_MS 1500 /* between two lists, or two tries */
#define DUEL_MS 2000
#define DUEL_DISTANCE 3.0f
#define DUEL_LIFT 0.2f

/* hero_teleport: the place, the rotation, and what starts again there. */
void func_0051FDC0(gaddr hero, gaddr place, gaddr rotation, int, int, int, int, int);

static struct {
    int asked, playing; /* the variable was read, and is set */
    int host, players, map, mode, teams;
    char address[262], name[17];
    int opened, ready, phase, match, count, played;
    int duel; /* the kills it lasts, 0 without one */
    int64_t next, look, move;
    int64_t traffic; /* when the link's bytes are told next */
} probe;

static int accept_all(void* user, const char* key, const char* policy) {
    (void)user, (void)key, (void)policy;
    return 1;
}

static int read_variable(void) {
    const char* text = openrac_env_string("OPENRAC_RAC4_MP_PLAY");
    char role[8] = "";

    if (!text) {
        return 0;
    }

    probe.players = 2;
    probe.map = 44;
    probe.mode = MODE_DEATHMATCH;
    probe.teams = -1;

    const int n = sscanf(
        text,
        "%7s %261s %16s %d %d %d %d",
        role,
        probe.address,
        probe.name,
        &probe.players,
        &probe.map,
        &probe.mode,
        &probe.teams
    );

    const char* duel = openrac_env_string("OPENRAC_RAC4_MP_DUEL");

    probe.duel = duel ? atoi(duel) : 0;
    probe.host = strcmp(role, "host") == 0;
    rac4_mp_rules(accept_all, NULL);

    return n >= 3;
}

static void make_room(void) {
    const struct mp_match_player player = {.skin = 0, .team = -1};
    struct mp_advert game = {
        .mode = probe.mode,
        .level = probe.map,
        .players = 1,
        .capacity = MP_ROOM_LIMIT,
        .name = "Probe",
    };

    rac4_mp_match_rules(probe.mode, game.rules);

    if (probe.teams >= 0) {
        game.rules[RULE_TEAMS] = (uint8_t)(probe.teams != 0);
    }

    if (probe.duel) {
        game.rules[RULE_KILLS] = (uint8_t)probe.duel;
    }

    rac4_mp_probe_rules(game.rules);
    fprintf(stderr, "mp-probe create %d\n", rac4_mp_match_create(&game, &player));
}

static void enter_room(struct mp_client* c) {
    const struct mp_match_player player = {.skin = 1, .team = -1};

    if (c->game_count) {
        fprintf(stderr, "mp-probe join %s\n", c->games[0].code);
        rac4_mp_match_join(c->games[0].code, &player);
    } else {
        mp_client_list(c);
    }
}

/* This console's own slot, whose team and skin the host gave. */
static void get_ready(const struct mp_client* c) {
    const gaddr s = RAC4_HERE(gaddr, NET_SETTINGS);

    for (int i = 0; s && i < mp_wide_slots(); i++) {
        if (GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, i)) == mp_client_index(c)) {
            fprintf(
                stderr, "mp-probe slot=%d team=%d\n", i, GREF(uint8_t, mp_wide_at(WIDE_GS_TEAMS, i))
            );
            probe.ready |= rac4_mp_match_change(
                i,
                GREF(uint8_t, mp_wide_at(WIDE_GS_TEAMS, i)),
                GREF(uint8_t, mp_wide_at(WIDE_GS_SKINS, i)),
                1
            );
        }
    }
}

static void duel(const struct mp_client* c) {
    static gaddr place;
    const int64_t now = mp_client_time(c);
    gaddr mine = 0, his = 0;

    if (!probe.duel || !rac4_in_level() || mp_client_host(c) == mp_client_index(c)
        || now < probe.move) {
        return;
    }

    probe.move = now + DUEL_MS;

    for (int i = 0; i < mp_wide_slots(); i++) {
        const gaddr hero = mp_hero(i);

        if (hero && GREF(float, hero + HERO_HEALTH) > 0) {
            mine = c->slot_client[i] == mp_client_index(c) ? hero : mine;
            his = c->slot_client[i] == mp_client_host(c) ? hero : his;
        }
    }

    if (!mine || !his) {
        return;
    }

    place = place ? place : openrac_guest_static(32);

    const float yaw = GREF(float, mine + HERO_ROTATION + 8);

    memcpy(G(place), G(his + HERO_POSITION), 16);
    memcpy(G(place + 16), G(mine + HERO_ROTATION), 16);
    GREF(float, place) -= DUEL_DISTANCE * cosf(yaw);
    GREF(float, place + 4) -= DUEL_DISTANCE * sinf(yaw);
    GREF(float, place + 8) += DUEL_LIFT;
    func_0051FDC0(mine, place, place + 16, 0, 1, 1, 0, 1);
}

static void look(const struct mp_client* c) {
    const int64_t now = mp_client_time(c);

    if (!rac4_in_level() || now < probe.look) {
        return;
    }

    probe.look = now + LOOK_MS;

    if (now >= probe.traffic) {
        const struct mp_traffic* t = mp_client_traffic(c);

        probe.traffic = now + TRAFFIC_MS;
        fprintf(
            stderr,
            "mp-probe traffic t=%lld stream %llu %llu datagrams %llu %llu packets %u %u wanted "
            "%08x ticks %d at %lld ms\n",
            (long long)now,
            (unsigned long long)t->stream_out,
            (unsigned long long)t->stream_in,
            (unsigned long long)t->datagrams_out,
            (unsigned long long)t->datagrams_in,
            t->sent,
            t->received,
            c->state.wanted,
            RAC4_HERE(int32_t, TICKS),
            (long long)openrac_net_ms()
        );
    }

    for (int i = 0; i < mp_wide_slots(); i++) {
        const gaddr hero = mp_hero(i);

        if (hero && c->slot_client[i] != 0xFF) {
            const float* place = &GREF(float, hero + 0xA0);

            fprintf(
                stderr,
                "mp-probe see t=%lld slot=%d client=%d state=%d %.2f %.2f %.2f hp=%.0f\n",
                (long long)now,
                i,
                c->slot_client[i],
                GREF(int32_t, hero + HERO_STATE),
                place[0],
                place[1],
                place[2],
                GREF(float, hero + HERO_HEALTH)
            );
        }
    }
}

static void tell_results(void) {
    struct mp_results r;

    /* The results screen still needs them after this. */
    static int told;
    const int before = told;

    told = rac4_mp_match_played(0);

    if (!told || before) {
        return;
    }

    const int count = rac4_mp_results(&r);

    fprintf(
        stderr,
        "mp-probe results players=%d mode=%d seconds=%d %s=%d\n",
        count,
        r.mode,
        r.seconds,
        r.teams ? "team" : "slot",
        r.teams ? r.winning_team : r.winning_slot
    );

    for (int i = 0; i < count; i++) {
        const struct mp_result_player* p = &r.player[i];

        fprintf(
            stderr,
            "mp-probe result slot=%d %s kills=%d deaths=%d team=%d won=%d score=%d suicides=%d "
            "captures=%d "
            "hill=%d\n",
            p->slot,
            p->name,
            p->kills,
            p->deaths,
            p->team,
            p->won,
            p->score,
            p->suicides,
            p->captures,
            p->seconds
        );
    }
}

/* A console in the room has asked for its slot a moment later. */
static int slots(void) {
    const gaddr settings = GREF(gaddr, OPENRAC_DATA(0x0021DFE8u));

    return settings ? GREF(uint8_t, settings + SETTINGS_PLAYERS) : 0;
}

void rac4_mp_probe(void) {
    const int64_t now = openrac_net_ms();

    if (!probe.asked) {
        probe.asked = 1;
        probe.playing = read_variable();
    }

    if (!probe.playing) {
        return;
    }

    struct mp_client* c = rac4_mp_client();
    const int phase = c ? (int)c->phase : -1, match = (int)rac4_mp_match_phase();
    const int count = c ? c->room.count : 0;

    if (phase != probe.phase || match != probe.match || count != probe.count) {
        fprintf(
            stderr,
            "mp-probe link=%d ended=%d match=%d trouble=%d reason=%d members=%d me=%d host=%d\n",
            phase,
            rac4_mp_ended(),
            match,
            rac4_mp_match_trouble(),
            rac4_mp_match_reason(),
            count,
            c ? mp_client_index(c) : -1,
            c ? mp_client_host(c) : -1
        );
        probe.ready &= match == MATCH_STAGING;
        probe.phase = phase;
        probe.match = match;
        probe.count = count;
    }

    if (match == MATCH_PLAYING && c) {
        duel(c);
        look(c);
        rac4_mp_probe_script();
    }

    tell_results();

    const int by_hand = rac4_mp_probe_by_hand(rac4_mp_match_played(0));

    if (now < probe.next) {
        return;
    }

    probe.next = now + ASK_MS;
    probe.played |= match == MATCH_PLAYING;

    /* Somebody may have left since the first match. */
    const int wanted = probe.played ? count : probe.players;

    if (!probe.opened) {
        rac4_front_link_opening(); /* the menus' part of the link: the pings among it */
        probe.opened = rac4_mp_open(probe.address, probe.name, 1);
        fprintf(stderr, "mp-probe open %s: %d\n", probe.address, probe.opened);
    } else if (phase == MP_READY && match == MATCH_NONE) {
        probe.ready = 0;

        if (probe.host) {
            make_room();
        } else {
            enter_room(c);
        }
    } else if (match == MATCH_STAGING && !probe.ready && !by_hand) {
        get_ready(c);
    } else if (match == MATCH_STAGING && probe.host && count >= wanted && slots() >= wanted) {
        fprintf(stderr, "mp-probe start %d\n", rac4_mp_match_start());
    }
}

void rac4_probe_steps(void) {
    static int64_t next;
    const char* wanted = openrac_env_string("OPENRAC_RAC4_STEPS");
    const int64_t now = openrac_net_ms();

    if (!wanted || now < next) {
        return;
    }

    next = now + 1000;
    fprintf(
        stderr,
        "rac4-steps level %d mode %d match %d heroes %d rate %d steps %d fields %d clock %d at %lld ms\n",
        RAC4_HERE(int32_t, CURRENT_LEVEL),
        RAC4_HERE(int32_t, GAME_MODE),
        RAC4_HERE(int32_t, IN_MATCH),
        G(RAC4_HERE(gaddr, HEROES_HERE)) ? GREF(int32_t, RAC4_HERE(gaddr, HEROES_HERE)) : 0,
        RAC4_HERE(int32_t, PICTURE_RATE),
        RAC4_HERE(int32_t, TICKS),
        RAC4_HERE(int32_t, FIELDS),
        RAC4_HERE(int32_t, ROOM_CLOCK),
        (long long)now
    );
}
