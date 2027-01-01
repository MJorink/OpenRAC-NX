/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See mp_match_look.h. Places, colours and texts are those of the disc: GAME SCORE as level 0's
 * 0x0073CE78 fills it, its list and KEYBOARD pop-ups, and the HUD's score panel. All in its 512 by
 * 416 pixels. */
#include "mp_match_look.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../../common/lib/mp_card.h"
#include "../../common/lib/mp_match_draw.h"
#include "../../common/lib/mp_text.h"
#include "coop_look.h"
#include "menu_backdrop.h"
#include "mp_chat.h"
#include "mp_front.h"
#include "mp_front_parts.h"
#include "mp_net.h"
#include "mp_steel.h"
#include "mp_wide.h"
#include "mpui/badges.h"
#include "openrac/frame.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "rac4_game.h"
#include "views.h"

/* The rules of the match, and in them what a kill of each kind is worth in Conquest. */
#define RULES 0x0021DFF0u
#define RULES_KILL 0x44u
/* The match: its limit in ms (-1 for none), and when it began on the network's clock. */
#define MATCH_LIMIT 0x00354630u
#define MATCH_BEGAN 0x00354634u
#define MATCH_NOW 0x00172378u

/* A hero who waits to come back, and his frames until he may. */
#define STATE_WAITS 0x99
#define HERO_RESPAWN 0x3B2u
#define HERO_TEAM 0x2F14u
#define RESPAWN_FORMAT OPENRAC_DATA(0x00220D48u)

/* The disc's texts. */
#define TEXT_GAME_SCORE 0x240D
#define TEXT_PLAYER 0x1332
#define TEXT_KILLS 0x1336
#define TEXT_DEATHS 0x1337
#define TEXT_TIME 0x8D7
#define TEXT_COME_BACK 0x12A5
#define TEXT_RESPAWN 0x25FB
#define TEXT_SELECT 0x23C6
#define TEXT_BACK 0x23C1
#define TEXT_MESSAGES 0xFD3
#define TEXT_KEYBOARD 0xFDF

/* The pad's buttons in the game's font. */
#define L1_R1 "\x14 \x15"

#define TEXT_SIZE 1.1f
#define HUD_STEEL 0x80959595u
#define HUD_GLASS 0x40000000u
#define LINE 0x80000000u
#define DIM 0x40D6CBBEu

uint32_t func_00498918(int team, int part);
gaddr func_0045E038(int id);
int func_0011D920(gaddr buffer, gaddr format, ...);

typedef struct {
    const MpView* v;
    float origin[2];
    openrac_steel_pen pen;
} Page;

static void open_page(Page* p, const MpView* v) {
    p->v = v;
    p->origin[0] = v->at.corner_x;
    p->origin[1] = v->at.corner_y;
    p->pen = rac4_steel_pen_at(p->origin, 1.0f);
}

static void quad(const Page* p, const float x[4], const float y[4], uint32_t top, uint32_t bottom) {
    const uint32_t ink[4] = {top, top, bottom, bottom};

    p->pen.quad(p->pen.user, x, y, ink);
}

static void shade(const Page* p, openrac_steel_box b, uint32_t top, uint32_t bottom) {
    quad(
        p,
        (const float[4]){b.left, b.right, b.left, b.right},
        (const float[4]){b.top, b.top, b.bottom, b.bottom},
        top,
        bottom
    );
}

static void fill(const Page* p, float l, float t, float r, float b, uint32_t ink) {
    shade(p, (openrac_steel_box){l, t, r, b}, ink, ink);
}

/* A strip of the disc's score screen, or its red alone. */
static void art(const Page* p, int number, openrac_steel_box b, const float cell[4]) {
    const float rect[4] = {
        b.left + p->origin[0], b.top + p->origin[1], b.right + p->origin[0], b.bottom + p->origin[1]
    };

    if (!rac4_match_picture(number, rect, cell, 0x80808080u)) {
        shade(p, b, 0x80100A3Cu, 0x80060418u);
    }
}

static const char* disc(const Page* p, int id, const char* fallback) {
    return mp_hud_caption(p->v->game, id, fallback);
}

static float text(const Page* p, const char* s, float x, float y, float limit, float size) {
    return mp_draw_label(p->v, s, x, y, limit, size, OPENRAC_STEEL_TEXT, 0);
}

static void middle(const Page* p, const char* s, float x, float y, float limit, float size) {
    mp_draw_label(p->v, s, x, y, limit, size, OPENRAC_STEEL_TEXT, 1);
}

/* A line that ends at `right`. Returns how wide it is. */
static float ending(const Page* p, const char* s, float right, float y, float limit, float size) {
    GFRAME(copy, 256);
    const size_t length = strlen(s);

    if (length < 256) {
        memcpy(G(copy), s, length + 1);

        const float wide = fminf((float)p->v->game->width((int)copy, (int)length, size), limit);

        text(p, s, right - wide, y, limit, size);

        return wide;
    }

    return 0;
}

/* ---- GAME SCORE ---- */

enum {
    COLUMNS = 4
};

typedef struct {
    const char* head;
    int clock; /* seconds, as minutes and seconds */
} Column;

/* The disc's columns after PLAYER, by the mode. Returns how many. */
static int columns(const Page* p, int mode, Column out[COLUMNS]) {
    out[0] = (Column){disc(p, TEXT_KILLS, "KILLS"), 0};
    out[1] = (Column){disc(p, TEXT_DEATHS, "DEATHS"), 0};

    switch (mode) {
        case MODE_CONQUEST:
            out[2] = (Column){disc(p, 0xF37, "NODES"), 0};
            out[3] = (Column){disc(p, 0x2ED9, "BOLTS"), 0};
            return 4;
        case MODE_CAPTURE_THE_FLAG:
            out[2] = (Column){disc(p, 0x11C3, "CAPS"), 0};
            out[3] = (Column){disc(p, 0x1765, "SAVES"), 0};
            return 4;
        case MODE_KING_OF_THE_HILL:
            out[2] = (Column){disc(p, 0x2EDA, "H TIME"), 1};
            return 3;
        case MODE_JUGGERNAUT:
            out[2] = (Column){disc(p, 0x2EDB, "J TIME"), 1};
            return 3;
        default:
            return 2;
    }
}

#define HALF(name, slot) ((int)GREF(int16_t, mp_wide_at(WIDE_SCORE_##name, slot)))
#define BYTE(name, slot) ((int)GREF(uint8_t, mp_wide_at(WIDE_SCORE_##name, slot)))

/* What the disc's BOLTS column adds up (level 0's 0x00764198): his kills, each kind at its worth. */
static int bolts(int slot) {
    const gaddr worth = GREF(gaddr, RULES) + RULES_KILL;

    const int kinds[5] = {
        HALF(HALF_11, slot),
        BYTE(BYTE_2, slot),
        HALF(HALF_10, slot),
        BYTE(BYTE_1, slot),
        HALF(HALF_5, slot),
    };
    int others = HALF(KILLS, slot), sum = 0;

    for (int k = 0; k < 5; k++) {
        others -= kinds[k];
        sum += kinds[k] * GREF(uint8_t, worth + 1u + (gaddr)k);
    }

    return sum + others * GREF(uint8_t, worth);
}

static void read_columns(int mode, int slot, int out[COLUMNS]) {
    out[0] = HALF(KILLS, slot) - HALF(SUICIDES, slot);
    out[1] = HALF(DEATHS, slot);
    out[2] = out[3] = 0;

    switch (mode) {
        case MODE_CONQUEST:
            out[2] = BYTE(BYTE_0, slot);
            out[3] = bolts(slot);
            break;
        case MODE_CAPTURE_THE_FLAG:
            out[2] = BYTE(CAPTURES, slot);
            out[3] = BYTE(BYTE_5, slot);
            break;
        case MODE_KING_OF_THE_HILL:
            out[2] = (int)GREF(float, mp_wide_at(WIDE_SCORE_HILL, slot));
            break;
        case MODE_JUGGERNAUT:
            out[2] = (int)GREF(float, mp_wide_at(WIDE_SCORE_REAL, slot));
            break;
        default:
            break;
    }
}

static void number(char out[16], int value, int clock) {
    if (clock) {
        snprintf(out, 16, "%d:%02d", value / 60, value % 60);
    } else {
        snprintf(out, 16, "%d", value);
    }
}

static int match_seconds(void) {
    const int limit = RAC4_HERE(int32_t, MATCH_LIMIT);
    const int ms = RAC4_HERE(int32_t, MATCH_NOW) - RAC4_HERE(int32_t, MATCH_BEGAN);

    return (limit > 0 && ms > limit ? limit : ms < 0 ? 0 : ms) / 1000;
}

/* The game's headset: bright while he talks, dark without a voice, red when he is muted here. */
static void headset(const Page* p, float x, float y, float size, uint32_t ink) {
    const float left = x - size / 2 + p->origin[0], top = y - size / 2 + p->origin[1];

    rac4_match_picture(
        MATCH_ICON_HEADSET,
        (const float[4]){left, top, left + size, top + size},
        (const float[4]){0, 0, 16, 16},
        ink
    );
}

static uint32_t voice_ink(const struct openrac_chat_member* member) {
    switch (mp_draw_voice(member)) {
        case MPUI_TALKING:
            return 0x80FFFFFFu;
        case MPUI_SOUND:
            return 0x60808080u;
        case MPUI_QUIET:
            return 0x601F1CA3u;
        default:
            return 0x18808080u;
    }
}

/* A line let into the plate: dark, with the light on its far side. */
static void groove(const Page* p, float l, float t, float r, float b) {
    const int upright = b - t > r - l;

    fill(p, l, t, r, b, LINE);
    fill(
        p,
        l + (float)upright,
        t + (float)!upright,
        r + (float)upright,
        b + (float)!upright,
        0x30808080u
    );
}

/* What the disc orders the players by (0x00546BC0). */
static int rank(int mode, int slot) {
    if (mode == MODE_CONQUEST) {
        return HALF(LAST_2, slot);
    }

    const int kills = mode == MODE_KING_OF_THE_HILL ? 0 : HALF(KILLS, slot) - HALF(SUICIDES, slot);

    return kills + 10 * BYTE(CAPTURES, slot) + (int)GREF(float, mp_wide_at(WIDE_SCORE_HILL, slot));
}

/* What the disc shows of a team (level 0's 0x0073DA30). */
static int team_score(int mode, int team, const mpui_score* players, int count) {
    int sum = 0;

    if (mode == MODE_CONQUEST) {
        return HALF(TEAM_POINTS, team);
    }

    if (mode == MODE_CAPTURE_THE_FLAG) {
        return BYTE(TEAM_FLAGS, team);
    }

    for (int i = 0; i < count; i++) {
        if (players[i].team == team) {
            const int slot = players[i].slot;

            sum += mode == MODE_KING_OF_THE_HILL
                       ? (int)GREF(float, mp_wide_at(WIDE_SCORE_HILL, slot))
                       : HALF(KILLS, slot) - HALF(SUICIDES, slot);
        }
    }

    return sum;
}

static int comes_first(const MpBoard* b, mpui_score x, mpui_score y) {
    if (b->teams && x.team != y.team) {
        for (int t = 0; t < b->total_count; t++) {
            if (b->totals[t].team == x.team || b->totals[t].team == y.team) {
                return b->totals[t].team == x.team;
            }
        }
    }

    return x.score > y.score || (x.score == y.score && x.deaths < y.deaths);
}

_Static_assert(MP_DISC_SLOTS <= MPUI_PAGE_MOST, "a whole page fits in the board");
_Static_assert(MP_ROOM_MAX <= MPUI_SCORE_LIMIT, "every player can be ranked");

void rac4_match_board(MpBoard* b, int local, int mode, mpui_score* players, int count) {
    count = count > MPUI_SCORE_LIMIT ? MPUI_SCORE_LIMIT : count;

    for (int i = 0; i < count; i++) {
        players[i].score = rank(mode, players[i].slot);
        players[i].deaths = HALF(DEATHS, players[i].slot);
    }

    b->total_count = 0;

    for (int team = 0; b->teams && team < MPUI_TEAM_LIMIT; team++) {
        int here = 0;

        for (int i = 0; i < count; i++) {
            here |= players[i].team == team;
        }

        if (!here) {
            continue;
        }

        const mpui_score total = {0, team, team_score(mode, team, players, count), 0};
        int at = b->total_count++;

        for (; at > 0 && b->totals[at - 1].score < total.score; at--) {
            b->totals[at] = b->totals[at - 1];
        }

        b->totals[at] = total;
    }

    for (int i = 1; i < count; i++) {
        const mpui_score pick = players[i];
        int at = i;

        for (; at > 0 && comes_first(b, pick, players[at - 1]); at--) {
            players[at] = players[at - 1];
        }

        players[at] = pick;
    }

    /* Find the local row after sorting. It takes one of the ten places like any other row. */
    unsigned first = 0;

    for (int i = 0; i < count; i++) {
        if (players[i].slot == b->local_slot) {
            first = (unsigned)i / MP_DISC_SLOTS;
            break;
        }
    }

    b->pages = (unsigned)(count + MP_DISC_SLOTS - 1) / MP_DISC_SLOTS;
    b->page = mp_board_page_from(local, b->pages, first);
    const int start = (int)b->page * MP_DISC_SLOTS;

    b->rows.player_count = 0;

    for (int i = start; i < count && i < start + MP_DISC_SLOTS; i++) {
        b->rows.players[b->rows.player_count++] = players[i];
    }
}

static void score_rows(
    const Page* p,
    const MpBoard* b,
    openrac_steel_box list,
    const float at[COLUMNS + 4],
    int count,
    const Column heads[COLUMNS],
    int mode,
    int fits
) {
    const float pitch = fminf(20.2f, (list.bottom - list.top - 4) / (float)fits);
    const float size = fminf(1.0f, pitch / 17.0f);

    for (int i = 0; i < b->rows.player_count; i++) {
        const mpui_score score = b->rows.players[i];

        const struct openrac_online_seat* seat = &openrac_online.seats[score.slot];
        const struct openrac_chat_member* member = mp_card_player(seat->session);
        const float top = list.top + pitch * (float)i, y = top + pitch * 0.38f;
        const uint32_t plate = func_00498918(b->teams ? score.team : 10, 0);
        const openrac_steel_box name = {list.left + 4, top, at[1] - 2, top + pitch * 0.83f};
        int values[COLUMNS];
        char digits[16];

        /* The row of the player whose view this is, not of the other one at this console. */
        if (score.slot == b->local_slot) {
            const openrac_steel_box row =
                {list.left + 2.6f, top - 0.5f, list.right - 2.6f, top + pitch * 0.83f + 0.5f};
            openrac_steel_selected(&p->pen, &row, 1.0f);
        }

        if (b->teams) {
            shade(p, name, plate, plate);
        }

        const char* source = b->names[i][0] != 0 ? b->names[i]
                             : member != NULL    ? member->name
                                                 : "?";

        mp_draw_words(
            p->v, source, name.left + 4, y, name.right - name.left - 7, size, OPENRAC_STEEL_TEXT, 0
        );
        read_columns(mode, score.slot, values);

        for (int k = 0; k < count; k++) {
            number(digits, values[k], heads[k].clock);
            middle(p, digits, (at[k + 1] + at[k + 2]) / 2, y, at[k + 2] - at[k + 1] - 4, size);
        }

        if (member != NULL && member->ping_ms_plus_one > 0) {
            number(digits, member->ping_ms_plus_one - 1, 0);
        } else {
            snprintf(digits, sizeof digits, "-");
        }

        middle(
            p,
            digits,
            (at[count + 1] + at[count + 2]) / 2,
            y,
            at[count + 2] - at[count + 1] - 4,
            size
        );
        headset(
            p,
            (at[count + 2] + at[count + 3]) / 2,
            y,
            fminf(fminf(16, pitch * 0.95f), at[count + 3] - at[count + 2] - 2),
            voice_ink(member)
        );
    }
}

/* The teams' scores where the disc has them, four a column. */
static void team_rows(const Page* p, const MpBoard* b, openrac_steel_box box) {
    const int teams = b->total_count, rows = 4;
    const int across = teams > 0 ? (teams + rows - 1) / rows : 1;
    const float wide = (box.right - box.left) / (float)across;
    const float pitch = (box.bottom - box.top) / (float)rows;

    for (int i = 0; i < teams; i++) {
        const mpui_score total = b->totals[i];
        const float left = box.left + wide * (float)(i / rows);
        const float y = box.top + pitch * ((float)(i % rows) + 0.48f);

        char name[64], digits[16];

        p->v->in->team_name(name, sizeof name, total.team);
        number(digits, total.score, b->clocks & 1u);
        text(p, name, left + 7, y, wide * 0.6f, TEXT_SIZE);
        ending(p, digits, left + wide - 8, y, wide * 0.3f, TEXT_SIZE);
    }

    for (int k = 1; k < across; k++) {
        const float x = box.left + wide * (float)k;

        groove(p, x, box.top + 3, x + 1, box.bottom - 3);
    }
}

/* The match behind the board, darkened over the whole view: the window's sides too, or in a split
 * screen the view's own part of it. */
static void darken(void) {
    float view[4];

    if (rac4_view_covers(view)) {
        openrac_frame_fill(view, RAC4_SCORE_SHADE, OPENRAC_BLEND_MIX);
    } else {
        openrac_frame_fill(NULL, RAC4_SCORE_SHADE, OPENRAC_BLEND_MIX | OPENRAC_PICTURE_WHOLE);
    }
}

/* What the game says to one who waits to come back, in a box where the board stands: how long, and then
 * which button. */
static int waiting(int local, char* line, size_t size) {
    const gaddr hero = rac4_local_hero(local);

    if (hero == 0 || GREF(int32_t, hero + HERO_STATE) != STATE_WAITS) {
        return 0;
    }

    const int left = GREF(int16_t, hero + HERO_RESPAWN);

    if (left < 0) {
        return 0;
    }

    GFRAME(said, 160);
    const gaddr words = func_0045E038(left == 0 ? TEXT_COME_BACK : TEXT_RESPAWN);

    if (words == 0) {
        return 0;
    }

    if (left == 0) {
        snprintf(line, size, "%s", (const char*)G(words));
    } else {
        func_0011D920(said, RESPAWN_FORMAT, words, left / 60, left % 60 * 100 / 60);
        snprintf(line, size, "%s", (const char*)G(said));
    }

    return line[0] != 0;
}

static void scores(const MpView* v, const MpBoard* b) {
    Page p;
    Column heads[COLUMNS];
    float at[COLUMNS + 4];

    char line[160], said[129];

    darken();
    open_page(&p, v);

    const gaddr settings = rac4_match_settings();
    const int mode = GREF(uint8_t, settings + SETTINGS_MODE);
    const int count = columns(&p, mode, heads);
    /* A low view omits the picture and boxes. Even half a 21:9 picture is under 512 wide. */
    const int low = v->h < 300, narrow = v->w < 512;
    const float wider = fminf(v->at.side, 64.0f);

    const openrac_steel_box plate =
        low || narrow ? (openrac_steel_box){12, 11, v->w - 12, v->h - 12}
                      : (openrac_steel_box){20.5f - wider, 19.5f, 487.5f + wider, 392.5f};
    const float l = plate.left + 4, r = plate.right - 2.5f;
    const float foot = plate.bottom - (low ? 17.0f : 23.5f);
    float y = plate.top + 5;
    char turn[160] = {0};

    if (b->pages > 1) {
        const int input = openrac_online.input;
        const char* keys = L1_R1;

        if (input == 4 || input == 5) {
            keys = mp_draw_say(said, input == 4 ? "PgUp / PgDn" : "Swipe");
        }

        snprintf(turn, sizeof turn, "%s  %u/%u", keys, b->page + 1, b->pages);
    }

    openrac_steel_frame(
        &p.pen, &plate, 1.0f, OPENRAC_STEEL_BACKED | (low || narrow ? 0 : OPENRAC_STEEL_BOLTS)
    );

    if (!low) {
        const openrac_steel_box head = {l, y, r, y + 32};
        const char* map = rac4_front_map_name(rac4_front_map_of(GREF(int32_t, CURRENT_LEVEL)));

        openrac_steel_recess(&p.pen, &head, 0, 1.0f);
        art(&p, MATCH_ART_HEAD, head, (const float[4]){0, 0, 512, 128});
        mp_draw_words(
            v,
            rac4_front_mode_name(mode, b->teams),
            l + 9,
            y + 16,
            (r - l) * 0.5f,
            1.2f,
            OPENRAC_STEEL_TEXT,
            0
        );

        if (!narrow) {
            mp_text_hud(said, sizeof said, map, openrac_online.hud.glyphs);
            ending(&p, said, r - 9, y + 16, (r - l) * 0.42f, 1.0f);
        } else if (b->pages > 1) {
            /* Leave the narrow footer to the respawn prompt. */
            ending(&p, turn, r - 9, y + 16, (r - l) * 0.4f, 0.8f);
        }

        y += 35.5f;
    }

    /* PLAYER takes what the numbers leave. */
    const float share = fminf((r - l) / 460.0f, 1.15f);
    const float voice = fmaxf(24 * fminf(share, 1), 16), ping = 48 * share;
    const float normal = (count == 4 ? 62 : 72) * share;
    /* Keep room for a name beside all four columns in a side-by-side view. */
    const float each = narrow && (b->pages == 1 || normal > 41) ? 41 : normal;

    at[0] = l;
    at[count + 3] = r;
    at[count + 2] = r - voice;
    at[count + 1] = at[count + 2] - ping;

    for (int k = count; k > 0; k--) {
        at[k] = at[k + 1] - each;
    }

    const float band = low ? 14 : 18.6f, head_y = y + band / 2,
                head_size = low || narrow  ? 0.8f
                            : share < 1.1f ? 1.0f
                                           : TEXT_SIZE;
    const openrac_steel_box red = {l, y, r, y + band};

    openrac_steel_band(&p.pen, &red, 0, 1.0f);
    text(&p, disc(&p, TEXT_PLAYER, "PLAYER"), l + 9, head_y, at[1] - l - 12, head_size);

    for (int k = 0; k < count; k++) {
        middle(
            &p,
            heads[k].head,
            (at[k + 1] + at[k + 2]) / 2,
            head_y,
            at[k + 2] - at[k + 1] - 4,
            head_size
        );
    }

    middle(
        &p,
        mp_draw_say(said, "PING"),
        (at[count + 1] + at[count + 2]) / 2,
        head_y,
        ping - 4,
        head_size
    );
    headset(&p, (at[count + 2] + r) / 2, head_y, low || narrow ? 13 : 17, OPENRAC_STEEL_TEXT);

    /* The list, its columns parted as the disc's are. */
    const float lower = low ? foot - 3 : foot - (narrow ? 106.0f : 87.0f);
    const openrac_steel_box list = {l, y + band + 6, r, lower - (low ? 0.0f : 1.0f)};

    for (int k = 1; k < count + 3; k++) {
        groove(&p, at[k], list.top + 1, at[k] + 1, lower - 3);
    }

    /* Every page uses the same pitch, including the last, partly filled one. */
    const int fits =
        low && b->pages == 1 ? (int)fmaxf((float)b->rows.player_count, 6) : MP_DISC_SLOTS;

    score_rows(&p, b, list, at, count, heads, mode, fits);

    if (!low) {
        /* The teams on the left; the time and the page on the right. */
        const float top = lower + 5, bottom = foot - 3, split = narrow ? r : r - 130 * share;

        const openrac_steel_box teams =
            {l + 0.5f, top, split - 3, bottom - (narrow ? 22.0f : 0.0f)};
        const openrac_steel_box time = narrow
                                           ? (openrac_steel_box){l + 0.5f, bottom - 19, r, bottom}
                                           : (openrac_steel_box){split, top, r, top + 53};

        groove(&p, l, lower, r, lower + 1);
        openrac_steel_recess(&p.pen, &teams, OPENRAC_STEEL_RECESS, 1.0f);
        team_rows(&p, b, teams);
        openrac_steel_recess(&p.pen, &time, 0, 1.0f);
        art(&p, MATCH_ART_TIME, time, (const float[4]){0, 0, 256, 128});
        const float time_y = (time.top + time.bottom) / 2 + 2;
        char clock[16];

        number(clock, match_seconds(), 1);
        text(&p, disc(&p, TEXT_TIME, "Time"), time.left + 3, time_y, 60, TEXT_SIZE);
        ending(&p, clock, time.right - 4, time_y, 60, 1.2f);

        if (!narrow) {
            const openrac_steel_box black = {split, time.bottom + 2, r, bottom};

            openrac_steel_recess(&p.pen, &black, LINE, 1.0f);

            if (b->pages > 1) {
                middle(&p, turn, (split + r) / 2, (black.top + black.bottom) / 2, r - split - 8, 1);
            }
        }
    }

    const openrac_steel_box footer = {l, foot, r, plate.bottom - 3.5f};
    const float foot_y = (footer.top + footer.bottom) / 2, foot_size = low || narrow ? 0.8f : 1.0f;

    float end = r - 8;

    openrac_steel_band(&p.pen, &footer, 1, 1.0f);
    text(&p, disc(&p, TEXT_GAME_SCORE, "GAME SCORE"), l + 13, foot_y, 130, foot_size);

    if (low && b->pages > 1) {
        end -= ending(&p, turn, end, foot_y, 150, foot_size) + 12;
    }

    if (waiting(v->local, line, sizeof line)) {
        ending(&p, line, end, foot_y, end - l - (low || narrow ? 84 : 104), foot_size);
    }
}

/* ---- The HUD's brackets, round who talks ---- */

/* One of the HUD's two brackets over `l` to `r`: its bar at `y` and its ends, which point down
 * from the upper one and up from the lower. */
static void bracket(const Page* p, float l, float r, float y, float toward) {
    const float cut = 4.5f, bar = 4.0f * toward, drop = 8.5f * toward;

    quad(
        p,
        (const float[4]){l + cut, r - cut, l + cut + 1, r - cut - 1},
        (const float[4]){y, y, y + bar, y + bar},
        HUD_STEEL,
        HUD_STEEL
    );
    quad(
        p,
        (const float[4]){l, l + cut, l, l + cut + 1},
        (const float[4]){y + bar, y, y + drop, y + bar},
        HUD_STEEL,
        HUD_STEEL
    );
    quad(
        p,
        (const float[4]){r, r - cut, r, r - cut - 1},
        (const float[4]){y + bar, y, y + drop, y + bar},
        HUD_STEEL,
        HUD_STEEL
    );
}

void rac4_match_bracket(const MpView* v, float left, float right, float y, float toward) {
    Page p;

    open_page(&p, v);
    bracket(&p, left, right, y, toward);
}

static void voices(const MpView* v, const MpVoice* rows, int count) {
    const float s = v->scale, pitch = 17 * s, wide = 118 * s;
    const float r = v->w - 14 * s + v->at.beside_match, l = r - wide;
    /* Under the partners of a co-op campaign. */
    const float top = fmaxf(v->h * 0.26f, rac4_coop_panel_foot() + 6 * s);
    const float most = floorf((v->h * 0.66f - top - 14 * s) / pitch);
    Page p;
    char said[129];

    open_page(&p, v);
    count = count > (int)most ? (int)fmaxf(most, 1) : count;

    const float bottom = top + 14 * s + pitch * (float)count;

    fill(&p, l + 0.8f, top + 4, r - 0.8f, bottom - 4, HUD_GLASS);
    bracket(&p, l, r, top, 1);
    bracket(&p, l, r, bottom, -1);

    for (int i = 0; i < count; i++) {
        const float at = top + 7 * s + pitch * (float)i, y = at + pitch / 2;
        const openrac_steel_box plate = {l + 21 * s, at + 1, r - 5 * s, at + pitch - 1};
        const float inside = plate.right - plate.left;

        /* The team's plate as the HUD has it: dark, and bright as far as his voice goes. */
        if (rows[i].team >= 0) {
            const uint32_t ink = func_00498918(rows[i].team, 0);
            const uint32_t dark = 0x80000000u | (ink >> 1 & 0x7F7F7Fu);
            const float loud = sqrtf(fminf(1, fmaxf(0, rows[i].level)));

            shade(&p, plate, dark, dark);
            shade(
                &p,
                (
                    openrac_steel_box
                ){plate.left, plate.top, plate.left + inside * loud, plate.bottom},
                ink,
                ink
            );
        }

        headset(&p, l + 12 * s, y, 15 * s, rows[i].waiting ? DIM : 0x80FFFFFFu);

        if (rows[i].waiting) {
            mp_draw_label(
                v, mp_draw_say(said, "Waiting"), plate.left + 4, y, inside - 7, 0.85f * s, DIM, 0
            );
        } else {
            mp_draw_words(
                v, rows[i].name, plate.left + 4, y, inside - 7, 0.85f * s, OPENRAC_STEEL_TEXT, 0
            );
        }
    }
}

/* ---- Pop-ups ---- */

static void panel(const MpView* v, float l, float t, float r, float b) {
    const openrac_steel_box box = {l, t, r, b};
    Page p;

    open_page(&p, v);
    openrac_steel_message(&p.pen, &box, (b - t) * 0.25f, 0, 1.0f);
}

static void selected(const MpView* v, float l, float t, float r, float b) {
    const openrac_steel_box box = {l, t, r, b};
    Page p;

    open_page(&p, v);
    openrac_steel_selected(&p.pen, &box, 1.0f);
}

/* The disc's list pop-up with the eight phrases, at the side so that the player sees his way. */
static void phrases(const MpView* v) {
    /* The game's own arrows, from up round to the right. */
    static const char* const ARROWS[8] =
        {"\x1C", "\x1C\x1A", "\x1A", "\x1D\x1A", "\x1D", "\x1B\x1D", "\x1B", "\x1B\x1C"};
    const struct openrac_chat_editor* c = v->edit;
    const float s = v->scale, head = 20 * s, pitch = 19 * s, wide = fminf(250 * s, v->w - 16);
    const float high = 2 * head + 8 * pitch + 6, l = fmaxf(24 * s - v->at.side, 8 - v->at.side);
    const float top = v->h < 300 ? (v->h - high) / 2 : v->h * 0.33f, mid = l + wide / 2;
    const openrac_steel_box box = {l, top, l + wide, top + high};

    char direction[129], line[160];
    Page p;

    open_page(&p, v);
    openrac_steel_message(&p.pen, &box, head, head, 1.0f);
    middle(
        &p,
        disc(&p, TEXT_MESSAGES, "Message List"),
        mid,
        top + 2.5f + head / 2,
        wide - 12,
        TEXT_SIZE * s
    );

    for (int i = 0; i < 8; i++) {
        const char* phrase = mp_draw_phrase(v, i, direction);
        const float at = top + 3 + head + pitch * (float)i, y = at + pitch / 2;

        fill(&p, l + 3, at + pitch - 1, l + wide - 3, at + pitch, 0x80C8C8C8u);

        if (phrase == NULL) {
            continue;
        }

        mp_draw_hit(v, i, mid, y, wide - 6, pitch);

        if (c->choice == i) {
            selected(v, l + 5, at + 1.5f, l + wide - 5, at + pitch - 2.5f);
        }

        /* On black, as a pad's buttons are. */
        fill(&p, l + 5 * s, at + 2, l + 36 * s, at + pitch - 3, 0x60000000u);
        mp_draw_label(v, ARROWS[i], l + 20 * s, y, 26 * s, 0.9f * s, 0x80FFFFFFu, 1);
        mp_draw_words(v, phrase, l + 38 * s, y, wide - 46 * s, 0.95f * s, OPENRAC_STEEL_TEXT, 0);
    }

    const float foot = box.bottom - 3.5f - head / 2;
    const int input = openrac_online.input;

    if (input == 4 || input == 5) {
        text(&p, input == 4 ? "1-8" : "", l + 11, foot, 60 * s, s);
        snprintf(line, sizeof line, "%s%s", input == 4 ? "Esc  " : "", disc(&p, 0x1398, "CANCEL"));
    } else {
        text(&p, disc(&p, TEXT_SELECT, "\x10 SELECT"), l + 9, foot, wide * 0.45f, s);
        snprintf(line, sizeof line, "%s", disc(&p, TEXT_BACK, "\x12 BACK"));
    }

    ending(&p, line, l + wide - 10, foot, wide * 0.45f, s);
    mp_draw_hit(v, OPENRAC_CHAT_CANCEL, l + wide * 0.75f, foot, wide * 0.5f, head);
}

/* A key: a panel let into the steel. `ink` is its word's. */
static void key(
    const Page* p,
    int action,
    const char* name,
    float l,
    float r,
    float y,
    float high,
    int on,
    uint32_t ink
) {
    const MpView* v = p->v;
    const openrac_steel_box box = {l + 1, y + 1, r - 2, y + high - 2};
    const float mid = (l + r) / 2, at = y + high / 2;

    mp_draw_hit(v, action, mid, at, r - l, high);
    openrac_steel_recess(&p->pen, &box, OPENRAC_STEEL_RECESS, 1.0f);

    if (on) {
        selected(v, box.left + 1, box.top + 1, box.right - 1, box.bottom - 1);
    }

    /* The words of the wide keys share one size. */
    const int word = action >= OPENRAC_CHAT_SHIFT;

    mp_draw_label(
        v, name, mid, at, r - l - 6, fminf((word ? 0.9f : TEXT_SIZE) * v->scale, high / 20), ink, 1
    );
}

/* The disc's KEYBOARD pop-up, the lines of the chat over it. Its wide keys are the port's: who hears
 * it and PLAYERS on the left, DEL, the message list, DONE and SPACE on the right. */
static void keyboard(const MpView* v) {
    static const int COUNTS[4] = {12, 12, 11, 10};

    const struct openrac_chat_editor* c = v->edit;
    const float s = v->scale, pitch = fminf(24.9f * s, v->h * 0.088f), wide = fminf(460, v->w - 16);
    const float l = v->w / 2 - wide / 2, r = l + wide, band = fminf(20.5f * s, pitch);
    const float bottom = v->h - (v->h < 300 ? 8.0f : 22.0f);
    const float keys = bottom - band - 4 * pitch - 2, field = keys - pitch, top = field - band - 1;
    const openrac_steel_box plate = {l, top, r, bottom};
    const openrac_steel_box head = {l, top, r, top + band}, foot = {l, bottom - band, r, bottom};
    const int chosen = c->choice;
    /* A pad's buttons are the disc's: L1 and R1 turn the lines, square rubs out, triangle leaves. */
    const int pad = openrac_online.input != 4 && openrac_online.input != 5;

    char draft[129], name[160], said[129], erase[64];
    Page p;
    int k = 0;

    open_page(&p, v);
    openrac_steel_frame(&p.pen, &plate, 1.0f, OPENRAC_STEEL_BACKED);
    openrac_steel_band(&p.pen, &head, 2, 1.0f);
    openrac_steel_band(&p.pen, &foot, 1, 1.0f);
    middle(
        &p,
        disc(&p, TEXT_KEYBOARD, "KEYBOARD"),
        v->w / 2,
        top + band / 2,
        wide * 0.4f,
        TEXT_SIZE * s
    );

    for (int side = -1; side <= 1; side += 2) {
        const int action = side < 0 ? OPENRAC_CHAT_OLDER : OPENRAC_CHAT_NEWER;
        const float x = v->w / 2 + (float)side * wide * 0.36f;

        mp_draw_hit(v, action, x, top + band / 2, wide * 0.12f, band);
        middle(
            &p,
            side < 0 ? (pad ? "\x14" : "<<")
            : pad    ? "\x15"
                     : ">>",
            x,
            top + band / 2,
            wide * 0.1f,
            s
        );
    }

    /* The message, dark on the disc's light field. */
    fill(&p, l + 2, field + 1, r - 2, field + pitch - 2, 0x80808080u);
    mp_text_hud(draft, sizeof draft, c->text, openrac_online.hud.glyphs);
    const float line_y = field + pitch / 2, limit = wide - 20, size = TEXT_SIZE * s;

    if (c->rejected) {
        middle(&p, disc(&p, 0x184F, "Message Send Failed"), v->w / 2, line_y, limit, size);
    } else {
        mp_draw_caret(v, draft, v->w / 2, line_y, limit, pitch - 4, size);
        mp_draw_words(v, c->text, v->w / 2, line_y, limit, size, 0x80FFFFFFu, 1);
    }

    /* A letter's key is 24.6 wide; the first keys of the rows begin as the disc's do. */
    const float unit = wide / 460, one = 24.6f * unit;
    static const float FIRST[4] = {61, 80, 85, 95};

    static const int LEFT[4] =
        {OPENRAC_CHAT_CHANNEL, OPENRAC_CHAT_PLAYERS, OPENRAC_CHAT_CAPS, OPENRAC_CHAT_SHIFT};
    static const int RIGHT[4] =
        {OPENRAC_CHAT_DELETE, OPENRAC_CHAT_SWITCH, OPENRAC_CHAT_DONE, OPENRAC_CHAT_SPACE};
    snprintf(erase, sizeof erase, pad ? "%s \x13" : "%s", disc(&p, 0x1396, "DEL"));
    const char* const lefts[4] =
        {c->team ? disc(&p, 0x1631, "TEAM") : disc(&p, 0x1178, "ALL"),
         disc(&p, 0x1005, "PLAYERS"),
         disc(&p, 0x11C3, "CAPS"),
         disc(&p, 0x11C4, "SHIFT")};
    const char* const rights[4] =
        {erase, disc(&p, 0x3419, "MESSAGES"), disc(&p, 0x1397, "DONE"), disc(&p, 0x11C2, "SPACE")};
    const int offered[4] = {1, openrac_online.count > 0, 1, 1};
    const int list = openrac_online.extended && !openrac_game_option("game_quick_only", 0);

    /* TEAM is in the team's colour, as its lines in the chat: the red plate is the cursor's alone. */
    const gaddr hero = rac4_local_hero(v->local);

    const uint32_t heard = c->team && hero != 0
                               ? mp_draw_team_text(v, GREF(int32_t, hero + HERO_TEAM))
                               : OPENRAC_STEEL_TEXT;

    for (int row = 0; row < 4; row++) {
        const float y = keys + pitch * (float)row;
        float x = l + FIRST[row] * unit;

        if (offered[row]) {
            key(&p,
                LEFT[row],
                lefts[row],
                l + 1,
                x,
                y,
                pitch,
                chosen == LEFT[row],
                row ? OPENRAC_STEEL_TEXT : heard);
        }

        for (int i = 0; i < COUNTS[row]; i++, k++, x += one) {
            mp_text_hud(
                name, sizeof name, openrac_online.hud.keys[c->page][k], openrac_online.hud.glyphs
            );
            key(&p, k, name, x, x + one, y, pitch, chosen == k, OPENRAC_STEEL_TEXT);
        }

        if (row != 1 || list) {
            key(&p,
                RIGHT[row],
                rights[row],
                x,
                r,
                y,
                pitch,
                chosen == RIGHT[row],
                OPENRAC_STEEL_TEXT);
        }
    }

    const float foot_y = bottom - band / 2;

    const char* help = pad ? disc(&p, TEXT_SELECT, "\x10 SELECT")
                       : openrac_online.input == 4
                           ? mp_draw_say(said, "Enter Send    F2 Players    Esc Close")
                           : "";

    text(&p, help, l + 10, foot_y, wide * 0.68f, pad ? s : 0.85f * s);
    mp_draw_hit(v, OPENRAC_CHAT_CANCEL, r - wide * 0.12f, foot_y, wide * 0.22f, band);

    if (chosen == OPENRAC_CHAT_CANCEL) {
        selected(v, r - wide * 0.22f, foot.top + 3, r - 8, foot.bottom - 3);
    }

    snprintf(name, sizeof name, pad ? "\x12 %s" : "%s", disc(&p, 0x1398, "CANCEL"));
    ending(&p, name, r - 12, foot_y, wide * 0.22f, s);
    mp_draw_feed(v, top - 6, v->h * 0.12f);
}

static void composer(const MpView* v) {
    if (v->edit->quick) {
        phrases(v);
    } else {
        keyboard(v);
    }
}

const mp_match_look rac4_match_look = {
    .scores = scores,
    .voices = voices,
    .composer = composer,
    .panel = panel,
    .selected = selected,
    .plain_names = 1,
};
