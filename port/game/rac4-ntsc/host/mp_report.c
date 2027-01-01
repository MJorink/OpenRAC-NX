/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The host's report of a match, from which a server makes the result it signs (PACKET_RESULTS). The
 * final one repeats the match's end as the host has just sent it to everybody, which the server
 * compares; the checkpoints tell how it stands, in case the host is lost. */
#include <string.h>

#include "mp_front.h"
#include "mp_match.h"
#include "mp_net.h"
#include "mp_wide.h"
#include "openrac/net_wire.h"
#include "openrac/ps2float.h"
#include "rac4_game.h"

#define CHECKPOINT_MS 20000
#define ID_BYTES 16
#define START_BYTES 29
#define ROW_BYTES 10
#define TEAMS 10

/* CHANNEL_MATCH_STATE. Its columns, and where the running match keeps the same ones. */
#define END_REASON 0x000u
#define END_FINAL 0x00Cu
#define END_TEAM_SCORES 0x00Eu
#define END_TEAM 0x02Cu
#define END_SLOT 0x030u
#define FINAL 0x82

struct column {
    unsigned end; /* in the message, for the first ten slots */
    enum mp_wide_table live;
    int size;
};

static const struct column KILLS = {0x3A8, WIDE_SCORE_KILLS, 2};
static const struct column DEATHS = {0x3BC, WIDE_SCORE_DEATHS, 2};
static const struct column SUICIDES = {0x3D0, WIDE_SCORE_SUICIDES, 2};
static const struct column CAPTURES = {0x448, WIDE_SCORE_CAPTURES, 1};
static const struct column SAVES = {0x452, WIDE_SCORE_BYTE_5, 1};
static const struct column HILL_SECONDS = {0x45C, WIDE_SCORE_HILL, 4};
static const struct column JUGGERNAUT_SECONDS = {0x484, WIDE_SCORE_REAL, 4};
static const struct column CONQUEST_POINTS = {0x4D4, WIDE_SCORE_LAST_2, 2};

static struct {
    uint8_t id[ID_BYTES];
    int32_t epoch, host, sequence;
    int width;
    int64_t next;
} report;

void rac4_mp_report_start(openrac_net_reader r) {
    if (r.n != START_BYTES) {
        return;
    }

    memcpy(report.id, r.p, ID_BYTES);
    r.p += ID_BYTES;
    r.n -= ID_BYTES;
    report.epoch = openrac_net_read_i32(&r);
    report.host = openrac_net_read_i32(&r);
    report.width = openrac_net_read_u8(&r);
    report.sequence = openrac_net_read_i32(&r);
    report.next = 0;

    if (report.host <= 0 || report.sequence < 0 || report.width < TEAMS
        || report.width > MP_ROOM_MAX) {
        report.host = 0;
    }
}

/* This console hosts the match the server asked about. */
static int is_asked(const struct mp_client* c) {
    return c != NULL && c->phase == MP_READY && c->room.in && !c->room.campaign
           && c->room.host == c->session && report.host == c->session
           && report.epoch == c->room.epoch;
}

static int half(const uint8_t* p) {
    int16_t v;

    memcpy(&v, p, sizeof v);
    return v;
}

static int whole_seconds(const uint8_t* p) {
    float v;

    memcpy(&v, p, sizeof v);
    return openrac_ps2_ftoi(v);
}

static int clamped(int v) {
    return v < 0 ? 0 : v > 0xFFFF ? 0xFFFF : v;
}

static void put_u16(uint8_t* out, size_t* at, int v) {
    openrac_net_put_u8(out, at, clamped(v) >> 8);
    openrac_net_put_u8(out, at, clamped(v) & 0xFF);
}

/* A slot's bytes in a column: of the end if there is one, else of the match as it runs. The slots
 * past the message's ten are the port's own, which it has sent just before. */
static const uint8_t* cell(const uint8_t* end, const struct column* of, int slot) {
    return end != NULL && slot < MP_DISC_SLOTS ? end + of->end + slot * of->size
                                               : (const uint8_t*)G(mp_wide_at(of->live, slot));
}

struct row {
    int kills, deaths, suicides, captures, saves, objective;
};

static struct row row_of(const uint8_t* end, int mode, int slot) {
    struct row row =
        {.kills = half(cell(end, &KILLS, slot)),
         .deaths = half(cell(end, &DEATHS, slot)),
         .suicides = half(cell(end, &SUICIDES, slot)),
         .captures = *cell(end, &CAPTURES, slot),
         .saves = *cell(end, &SAVES, slot)};

    row.objective = mode == MODE_CONQUEST           ? half(cell(end, &CONQUEST_POINTS, slot))
                    : mode == MODE_KING_OF_THE_HILL ? whole_seconds(cell(end, &HILL_SECONDS, slot))
                    : mode == MODE_JUGGERNAUT ? whole_seconds(cell(end, &JUGGERNAUT_SECONDS, slot))
                                              : 0;

    return row;
}

/* A slot's team, or -1. One who left keeps his name and team, and what he did counts on (0x00544548). */
static int team_of(int slot) {
    if (GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, slot)) != 0xFF) {
        return GREF(uint8_t, mp_wide_at(WIDE_GS_TEAMS, slot));
    }

    return GREF(uint8_t, mp_wide_at(WIDE_NET_SAVED_NAMES, slot)) != 0
               ? GREF(uint8_t, mp_wide_at(WIDE_NET_SAVED_TEAMS, slot))
               : -1;
}

/* What the game chooses the winning team by when the time is up (0x00544548): Conquest's points, a
 * team's own count of captures, or what its players have together. */
static int team_score(const uint8_t* end, int mode, int team, int slots) {
    int score = 0;

    if (mode == MODE_CONQUEST) {
        return half(end + END_TEAM_SCORES + 2 * team);
    }

    if (mode == MODE_CAPTURE_THE_FLAG) {
        return GREF(uint8_t, mp_wide_at(WIDE_SCORE_TEAM_FLAGS, team));
    }

    for (int slot = 0; slot < slots; slot++) {
        if (team_of(slot) == team) {
            const struct row row = row_of(end, mode, slot);

            score += mode == MODE_KING_OF_THE_HILL ? row.objective : row.kills - row.suicides;
        }
    }

    return score;
}

/* Sends a checkpoint or, when `end` holds the final match state, the result. */
static void send_report(struct mp_client* c, const uint8_t* end) {
    const gaddr s = RAC4_HERE(gaddr, NET_SETTINGS);

    /* A late arrival cannot make a solo start count, and a departure cannot erase a result. */
    if (!s || GREF(uint8_t, s + kStartingPlayers) <= 1) {
        return;
    }

    const int mode = GREF(uint8_t, s + SETTINGS_MODE);
    struct row rows[MP_ROOM_MAX] = {0};
    const int slots = report.width < mp_wide_slots() ? report.width : mp_wide_slots();
    int scores[TEAMS] = {0}, winner = -1;
    uint8_t body[1 + ID_BYTES + 8 + 26 + ROW_BYTES * MP_ROOM_MAX];
    size_t at = 0;

    /* A free slot's row is empty, whatever the game left there. */
    for (int slot = 0; slot < slots; slot++) {
        if (GREF(uint8_t, mp_wide_at(WIDE_GS_CLIENTS, slot)) != 0xFF) {
            rows[slot] = row_of(end, mode, slot);
        }
    }

    if (end != NULL) {
        const int alone = !rac4_front_teams(mode, G(RAC4_HERE(gaddr, NET_RULES)));

        memcpy(&winner, end + (alone ? END_SLOT : END_TEAM), sizeof winner);

        for (int team = 0; !alone && team < TEAMS; team++) {
            scores[team] = team_score(end, mode, team, slots);
        }
    }

    openrac_net_put_u8(body, &at, end != NULL ? RESULTS_FINAL : RESULTS_CHECKPOINT);
    openrac_net_put_bytes(body, &at, report.id, ID_BYTES);
    openrac_net_put_i32(body, &at, report.epoch);
    openrac_net_put_i32(body, &at, ++report.sequence);
    openrac_net_put_u8(body, &at, report.width);
    openrac_net_put_u8(body, &at, end != NULL ? end[END_REASON] : 0);
    openrac_net_put_i32(body, &at, winner);

    for (int team = 0; team < TEAMS; team++) {
        put_u16(body, &at, scores[team]);
    }

    for (int slot = 0; slot < report.width; slot++) {
        put_u16(body, &at, rows[slot].kills);
        put_u16(body, &at, rows[slot].deaths);
        put_u16(body, &at, rows[slot].suicides);
        openrac_net_put_u8(body, &at, rows[slot].captures);
        openrac_net_put_u8(body, &at, rows[slot].saves);
        put_u16(body, &at, rows[slot].objective);
    }

    mp_client_packet(c, PACKET_RESULTS, body, at);
}

void rac4_mp_report_sent(int flags, int to, int channel, const uint8_t* body, size_t size) {
    struct mp_client* c = rac4_mp_client();

    if (channel != CHANNEL_MATCH_STATE || size != MATCH_STATE_BYTES || !(flags & MP_RELIABLE)
        || (to != -1 && to != 0xFFFE) || body[END_FINAL] != FINAL || !is_asked(c)) {
        return;
    }

    send_report(c, body);
    report.host = 0; /* a match has one end */
}

void rac4_mp_report_tick(void) {
    struct mp_client* c = rac4_mp_client();
    const int64_t now = openrac_net_ms();

    if (!is_asked(c) || !c->room.started || GREF(int32_t, CURRENT_LEVEL) == 0 || !rac4_in_level()
        || now < report.next) {
        return;
    }

    /* The first comes after a while: at the start there is nothing to tell. */
    if (report.next != 0) {
        send_report(c, NULL);
    }

    report.next = now + CHECKPOINT_MS;
}
