/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The statistics and the rankings a hub, or a game server on its own, counts from signed results
 * (openrac/mp_hub.h, the Server's docs/stats.md). Up Your Arsenal's mp_front_records.c shows the
 * same and its own game's ladder beside it. */
#include <stdio.h>
#include <string.h>

#include "mp_text.h"
#include "mpui/words.h"
#include "openrac/game_host.h"
#include "openrac/mp_hub.h"
#include "openrac/net_wire.h"
#include "openrac/player_login.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof(a)[0]))
#define FRESH_MS 30000
#define ANSWER_MS 4500
#define ASK_EVERY_MS 550
#define PAGE 32
#define RANKS 4096 /* of a ladder: more are not listed */
#define VALUES 100
#define FACTS 16

typedef openrac_net_reader reader;

/* The columns of a row. */
enum column { POINTS, FINISHED, WINS, KILLS, DEATHS, SUICIDES, NET_KILLS, PARTIALS, SECONDS, COLUMNS };

/* A board's id is its place here and one more. */
static const struct {
    const char* name;
    enum column column;
} boards[] = {{"POINTS", POINTS}, {"WINS", WINS}, {"KILLS", KILLS}, {"GAMES PLAYED", FINISHED}};

typedef struct {
    int count, total;
    int loaded, wanted; /* wanted: the first place of the page to ask for, 0 for none */
    int64_t fetched;
} list;

static openrac_front_rank ranks[COUNT(boards)][RANKS];

static struct {
    openrac_ladder_source source;
    int selected; /* the launcher asks a ladder of the player's choice */
    int board, viewing;
    list lists[COUNT(boards)];

    int read, position; /* due */
    int started;
    int64_t requested;

    int asked, asked_board; /* the operation on its way, 0 for none */
    int64_t asked_at;

    int known, rank;
    int32_t row[COLUMNS];
    openrac_front_fact facts[FACTS];
    int fact_count, dirty, language;
} ladder;

/* ---- Answers ---- */

static int read_values(reader* r, int32_t values[COLUMNS]) {
    const int count = openrac_net_read_u8(r);

    if ((count != COLUMNS && count != VALUES) || r->n < (size_t)count * 4) {
        return 0;
    }

    for (int n = 0; n < count; n++) {
        const int32_t value = openrac_net_read_i32(r);

        if (n < COLUMNS) {
            values[n] = value;

            /* Only the kills less the suicides can be below zero. */
            if (value < 0 && n != NET_KILLS) {
                return 0;
            }
        }
    }

    return values[WINS] <= values[FINISHED];
}

static int read_rank(reader* r, enum column column, openrac_front_rank* out) {
    char name[33], clean[129], wins[12], games[12];
    int32_t values[COLUMNS];

    if (r->n < 12) {
        return 0;
    }

    out->place = openrac_net_read_i32(r);
    out->key = openrac_net_read_u64(r);

    if (out->place < 1 || out->key == 0 || !openrac_net_read_field(r, name, sizeof name)
        || !mp_text_clean(
            clean, (const uint8_t*)name, strlen(name), openrac_game_option("game_chat_filter", 1)
        )
        || strlen(clean) >= sizeof out->name || !read_values(r, values)) {
        return 0;
    }

    mp_text_label(out->name, sizeof out->name, clean);
    snprintf(wins, sizeof wins, "%d", values[WINS]);
    snprintf(games, sizeof games, "%d", values[FINISHED]);
    snprintf(out->score, sizeof out->score, "%d", values[column]);
    /* Draws are not told apart, so games are shown rather than losses. */
    openrac_say_with(
        out->record, sizeof out->record, "{0}W/{1}G", (const char* const[]){wins, games, NULL}
    );
    out->flags = out->key == (uint64_t)ladder.source.account ? OPENRAC_FRONT_SELF : 0;

    return 1;
}

/* A page is taken whole or not at all. */
static void on_page(reader* r) {
    openrac_front_rank rows[PAGE] = {0};
    list* l = &ladder.lists[ladder.asked_board];
    const int start = l->wanted - 1;

    l->wanted = 0;
    l->loaded = 1;
    l->fetched = openrac_net_ms();
    l->total = l->count; /* a page that fails ends the list */

    if (r == NULL || r->n < 5 || start < 0 || start > l->count) {
        return;
    }

    const int total = openrac_net_read_i32(r);
    const int count = openrac_net_read_u8(r);

    if (total < 0 || count > PAGE || start + count > RANKS || (count && start + count > total)) {
        return;
    }

    for (int n = 0; n < count; n++) {
        if (!read_rank(r, boards[ladder.asked_board].column, &rows[n]) || rows[n].place > total
            || (n > 0 && rows[n].place < rows[n - 1].place)) {
            return;
        }
    }

    if (r->n) {
        return;
    }

    memcpy(ranks[ladder.asked_board] + start, rows, (size_t)count * sizeof rows[0]);
    l->count = start + count;
    l->total = count ? total : l->count;
}

/* The answer to what is on its way; NULL for none. */
static void answered(int operation, reader* r) {
    if (operation != ladder.asked) {
        return;
    }

    ladder.asked = 0;

    if (operation == STATS_LADDER_PAGE) {
        on_page(r);
        return;
    }

    if (r == NULL) {
        return;
    }

    if (operation == STATS_LADDER_POSITION && r->n == 8) {
        const int place = openrac_net_read_i32(r);
        const int total = openrac_net_read_i32(r);

        if (place >= 0 && place <= total) {
            ladder.rank = place;

            if (!ladder.lists[0].loaded) {
                ladder.lists[0].total = total;
            }
        }
    } else if (operation == STATS_LADDER_READ && r->n >= 5 && openrac_net_read_i32(r) == 0) {
        int32_t values[COLUMNS];

        /* No values: this player has no signed game yet. */
        if (r->n == 1 && r->p[0] == 0) {
            ladder.known = 0;
            ladder.dirty = 1;
        } else if (read_values(r, values) && r->n == 0) {
            memcpy(ladder.row, values, sizeof values);
            ladder.known = ladder.dirty = 1;
        }
    }
}

void openrac_ladder_packet(reader r) {
    const int operation = r.n ? openrac_net_read_u8(&r) : -1;

    /* What is about an account begins with it. */
    if (operation == STATS_LADDER_READ || operation == STATS_LADDER_POSITION) {
        if (r.n < 8 || openrac_net_read_u64(&r) != (uint64_t)ladder.source.account) {
            return;
        }
    }

    answered(operation, &r);
}

void openrac_ladder_refused(void) {
    answered(ladder.asked, NULL);
}

/* ---- Questions ---- */

/* The launcher asks the ladder the player chose, over a connection of its own, and answers with the
 * packet's bytes as hexadecimal digits. */
static void ask_launcher(int operation, int column, int first, int size) {
    static const char digits[] = "0123456789abcdef";
    char command[128], answer[8001];
    uint8_t bytes[4000];

    snprintf(
        command,
        sizeof command,
        "rank2 %d %d %d 1 %d %d",
        operation,
        operation == STATS_LADDER_PAGE ? 0 : ladder.source.account,
        column,
        first,
        size
    );

    const size_t length =
        openrac_player_social(command, answer, sizeof answer) ? strlen(answer) : 0;

    if (length < 10 || length % 2 != 0 || strspn(answer, digits) != length) {
        answered(operation, NULL);
        return;
    }

    for (size_t n = 0; n < length; n += 2) {
        bytes[n / 2] = (uint8_t)(16 * (strchr(digits, answer[n]) - digits)
                                 + (strchr(digits, answer[n + 1]) - digits));
    }

    reader r = {bytes, length / 2};

    answered(operation, &r);
}

static void ask(int operation, enum column column, int first) {
    const int left = RANKS - first + 1;
    const int size = left < PAGE ? left : PAGE;
    uint8_t body[96];
    size_t n = 0;

    ladder.asked = operation;
    ladder.asked_at = openrac_net_ms();

    if (ladder.selected) {
        ask_launcher(operation, column, first, size);
        return;
    }

    openrac_net_put_u8(body, &n, operation);
    openrac_net_put_text(body, &n, ladder.source.family);

    if (operation != STATS_LADDER_PAGE) {
        openrac_net_put_i32(body, &n, 0);
        openrac_net_put_i32(body, &n, ladder.source.account);
    }

    openrac_net_put_i32(body, &n, 0); /* the players' ladder */

    if (operation != STATS_LADDER_READ) {
        openrac_net_put_u8(body, &n, column);
        openrac_net_put_u8(body, &n, 1); /* the highest first */
    }

    if (operation == STATS_LADDER_PAGE) {
        openrac_net_put_i32(body, &n, first);
        openrac_net_put_u8(body, &n, size);
    }

    if (!ladder.source.send(PACKET_STATS, body, n)) {
        ladder.asked = 0;
    }
}

/* One question at a time, and no faster than a hub takes them. */
static void ask_due(void) {
    const int64_t now = openrac_net_ms();
    list* l = &ladder.lists[ladder.board];

    if (ladder.asked && now - ladder.asked_at > ANSWER_MS) {
        answered(ladder.asked, NULL);
    }

    if (ladder.asked || (ladder.asked_at && now - ladder.asked_at < ASK_EVERY_MS)) {
        return;
    }

    if (ladder.read) {
        ladder.read = 0;
        ask(STATS_LADDER_READ, POINTS, 1);
    } else if (ladder.position) {
        ladder.position = 0;
        ask(STATS_LADDER_POSITION, POINTS, 1);
    } else if (l->wanted) {
        ladder.asked_board = ladder.board;
        ask(STATS_LADDER_PAGE, boards[ladder.board].column, l->wanted);
    }
}

static void ask_personal(int again) {
    const int64_t now = openrac_net_ms();

    if (ladder.started && !again && now - ladder.requested < FRESH_MS) {
        return;
    }

    ladder.started = 1;
    ladder.requested = now;
    ladder.read = ladder.position = 1;
}

void openrac_ladder_use(const openrac_ladder_source* source) {
    const openrac_ladder_source* now = &ladder.source;

    if (now->send == source->send && now->account == source->account) {
        return;
    }

    const int viewing = ladder.viewing;

    memset(&ladder, 0, sizeof ladder);
    ladder.source = *source;
    ladder.viewing = viewing;
    ladder.dirty = 1;

    if (source->send != NULL) {
        char answer[8];

        ladder.selected =
            openrac_player_social("index2", answer, sizeof answer) && strcmp(answer, "1") == 0;
        ladder.lists[0].wanted = viewing;
    }
}

void openrac_ladder_changed(void) {
    for (int n = 0; n < COUNT(boards); n++) {
        ladder.lists[n].loaded = 0;
    }

    if (ladder.source.send != NULL) {
        ask_personal(1);
    }
}

void openrac_ladder_command(const openrac_front_command* command) {
    const int page = command->kind == OPENRAC_FRONT_DO_RANKS;
    const int again = command->kind == OPENRAC_FRONT_DO_REFRESH;

    if (command->kind == OPENRAC_FRONT_DO_OPENED && command->id != OPENRAC_FRONT_STATS) {
        ladder.viewing = 0;
        return;
    }

    if (!page
        && (command->id != OPENRAC_FRONT_STATS
            || (!again && command->kind != OPENRAC_FRONT_DO_OPENED))) {
        return;
    }

    const int first = page ? command->value : 1;

    if (page) {
        if (command->id < 1 || command->id > COUNT(boards) || first < 1 || first > RANKS) {
            return;
        }

        ladder.board = command->id - 1;
    } else {
        ladder.viewing = 1;
        ladder.board = again ? ladder.board : 0;
    }

    if (ladder.source.send == NULL) {
        return;
    }

    if (!page) {
        ask_personal(again);
    }

    list* l = &ladder.lists[ladder.board];

    /* A cursor near the end asks again on every frame until the page is here. */
    if (l->wanted == 0) {
        if (first == 1
            && (again || !l->loaded || openrac_net_ms() - l->fetched >= FRESH_MS)) {
            l->wanted = 1;
        } else if (first == l->count + 1 && l->count < l->total) {
            l->wanted = first;
        }
    }
}

/* ---- What is shown ---- */

static void fact(const char* label, const char* value) {
    if (ladder.fact_count < FACTS) {
        openrac_front_fact* out = &ladder.facts[ladder.fact_count++];

        out->page = 0;
        snprintf(out->label, sizeof out->label, "%s", openrac_say(label));
        snprintf(out->value, sizeof out->value, "%s", value);
    }
}

static void count(const char* label, int value) {
    char text[16];

    snprintf(text, sizeof text, "%d", value);
    fact(label, text);
}

static void build_facts(void) {
    const int32_t* v = ladder.row;
    char text[32];

    ladder.dirty = 0;
    ladder.fact_count = 0;

    if (!ladder.known || (v[FINISHED] == 0 && v[PARTIALS] == 0)) {
        return;
    }

    fact("RANKED GAMES", "");
    count("Games played", v[FINISHED]);
    count("Wins", v[WINS]);
    count("Losses and draws", v[FINISHED] - v[WINS]);
    count("Points", v[POINTS]);
    count("Kills", v[KILLS]);
    count("Deaths", v[DEATHS]);

    if (v[DEATHS] != 0) {
        snprintf(text, sizeof text, "%.2f", (double)v[KILLS] / v[DEATHS]);
        fact("Kill/death ratio", text);
    }

    count("Suicides", v[SUICIDES]);
    count("Kills minus suicides", v[NET_KILLS]);
    count("Unfinished games", v[PARTIALS]);
    snprintf(
        text,
        sizeof text,
        "%d h %02d min %02d s",
        v[SECONDS] / 3600,
        v[SECONDS] / 60 % 60,
        v[SECONDS] % 60
    );
    fact("Time played", text);
}

void openrac_ladder_fill(openrac_front_state* state) {
    static openrac_front_board shown[COUNT(boards)];
    static const char* pages[1];

    if (ladder.source.send != NULL) {
        if (!ladder.started && (ladder.viewing || state->stage == OPENRAC_FRONT_STAGE_MENU)) {
            ask_personal(0);
        }

        ask_due();
    }

    if (ladder.dirty || ladder.language != openrac_game_language) {
        ladder.language = openrac_game_language;
        build_facts();
    }

    pages[0] = openrac_say("OVERVIEW");
    state->me.games = ladder.known ? ladder.row[FINISHED] : -1;
    state->me.wins = ladder.known ? ladder.row[WINS] : -1;
    state->me.rank = ladder.rank;
    state->losses = -1;
    state->facts = ladder.facts;
    state->fact_count = ladder.fact_count;
    state->fact_pages = pages;
    state->fact_page_count = 1;

    if (ladder.source.send == NULL) {
        return;
    }

    for (int n = 0; n < COUNT(boards); n++) {
        shown[n] = (openrac_front_board){.id = n + 1, .name = openrac_say(boards[n].name)};
    }

    state->ranks = ranks[ladder.board];
    state->rank_count = ladder.lists[ladder.board].count;
    state->ladder_size = ladder.lists[ladder.board].total;
    state->boards = shown;
    state->board_count = COUNT(boards);
    state->board = ladder.board;
}
