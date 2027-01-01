/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The match HUD of the port (common/lib/mp_match_hud.c) in Deadlocked's style: its fonts, the box and
 * the colours of the message at the end of a match (0x005412A0), its team names and its scores. It is
 * drawn with each view's reticles, before the game's interface. The game's own lines about kills and
 * departures move to the HUD's side with it. Its screens are drawn by mp_match_look.c. Up Your Arsenal's is rac3-pal/host/mp_chat_hud.c and mp_score_hud.c. */
#include <float.h>
#include <math.h>
#include <string.h>

#include "../../common/lib/mp_talk.h"
#include "../../common/lib/mp_text.h"
#include "../../common/lib/ui_state.h"
#include "coop_look.h"
#include "draw_state.h"
#include "mp_chat.h"
#include "mp_front_parts.h"
#include "mp_match_look.h"
#include "mp_net.h"
#include "mp_wide.h"
#include "mpui/badges.h"
#include "mpui/words.h"
#include "openrac/game_host.h"
#include "openrac/social.h"
#include "rac4_game.h"
#include "views.h"

/* The rules of the match. */
#define RULES 0x0021DFF0u
#define RULES_TEAMS 0x22u
#define NAME_BYTES 16

/* The record of the match (0x00354630): what each slot has done. */
#define MATCH 0x00354630u
#define MATCH_LINES (MATCH + 0x1Cu) /* kill lines shown */
#define MATCH_OVER (MATCH + 0x64u)  /* the time it ended, 0 before */
/* The lines about players who left. */
#define DEPARTURES 0x00222060u

/* The messages' box of each player's page and of the one over all (0x0049DB18): how much of its way it has
 * still to go, then the way and the place of its middle and size in parts of the page, and how much of it
 * shows. */
#define BOXES 0x003072A8u
#define BOX_OVER_ALL 0x003070A8u
#define BOX_BYTES 0x200u
#define BOX_SHOWN 0x28u
#define BOX_BORDER 0.0145f

/* The levels' word for a match that goes on without its link (level 0's L00_006E8DC8 reads it). */
#define PLAYS_ALONE 0x0021E734u

/* The font that is current, and a player's pad. */
#define CURRENT_FONT 0x0021DEC4u
#define PAD_HELD 0x1A0u
#define PAD_TRIANGLE 0x10

/* The disc's one box in a match, and its text's colour. */
#define BOX_ALPHA 0x33
#define BOX_RGB 0x33423E39
#define INK 0x80D6CBBEu

/* The menus' sounds (options.c). */
#define SOUND_MOVE 0x00
#define SOUND_CHOOSE 0x10

/* The kill lines stand here with one player, a line each 15 down; with two the last of them ends
 * where the lower half's messages begin. */
#define LINES_TOP 360.0f
/* The height of one of two views, which the lines are laid out for. */
#define HALF_VIEW 208.0f
/* The height the player card is laid out in where two views share the picture. */
#define CARD_IN_SPLIT 300.0f
#define WHOLE_VIEW 416.0f
/* The same for two views and for more, how far apart lines are, and how high one is. */
#define LINES_TOP_TWO 156.0f
#define LINES_TOP_MORE 168.0f
#define LINE_HIGH 14.0f
/* What stays free over a message's box, and under the last line. */
#define OVER_BOX 6.0f
#define UNDER_LINES 2.0f

void func_00454350(int font);
int func_00454780(gaddr text, int length, float scale);
gaddr func_0045E038(int text);
void func_00449E98(int y0, int y1, int x0, int x1, unsigned long long colour);
void func_00454A70(
    float x,
    float y,
    float scale_x,
    float scale_y,
    unsigned long long colour,
    gaddr text,
    int length,
    int align,
    int shadow,
    unsigned long long shadow_colour,
    float shadow_x,
    float shadow_y
);
void func_0044ABC0(int top, int bottom, int left, int right, int alpha, int rgb);
void func_00497980(int sound);
long long func_00496E38(int local); /* the map where he chooses his place is open */
void func_L00_0059EEB0(gaddr marker, float x, float y);
void func_L00_0061E508(gaddr text, int frames);

void func_L00_0059F8E8__game(int view);
int func_00541060__game(void);
int func_005419D0__game(void);
void func_00457648__game(
    unsigned long long colour, gaddr text, int length, float x, float y, float scale
);
void func_L00_006B1190__game(gaddr moby);
int func_004572E0__game(int x, int y, int colour, gaddr text, int length);

static struct {
    int covered[2];          /* the view shows a full page of the port's */
    int lines;               /* the game's own lines are being printed */
    struct name_pass* names; /* the names over the heads in this view */
} h;

/* ---- The game's drawing calls ---- */

static void draw_marker(int record, float x, float y) {
    func_L00_0059EEB0((gaddr)record, x, y);
}

/* The shared code asks for font 1, the lists' of Up Your Arsenal. Deadlocked's font 1 is twice that
 * high, for titles; its HUD and its own lines have font 0. A font to go back to is marked, as it is the
 * game's own. */
#define LIST_FONT 0
#define OWN_FONT 0x100

static int set_font(int font) {
    func_00454350((font & OWN_FONT) != 0 ? font & ~OWN_FONT : LIST_FONT);
    return 0;
}

static int font_now(void) {
    return RAC4_HERE(int32_t, CURRENT_FONT) | OWN_FONT;
}

static int text_width(int text, int length, float scale) {
    return func_00454780((gaddr)text, length, scale);
}

static int disc_text(int id) {
    return (int)func_0045E038(id);
}

static int team_ink(int team) {
    return (int)mpui_team_ink(team);
}

static void print(
    float x,
    float y,
    float scale_x,
    float scale_y,
    int colour,
    int text,
    int length,
    int align,
    int shadow,
    unsigned long long shadow_colour,
    float shadow_x,
    float shadow_y
) {
    func_00454A70(
        x,
        y,
        scale_x,
        scale_y,
        (uint32_t)colour,
        (gaddr)text,
        length,
        align,
        shadow,
        shadow_colour,
        shadow_x,
        shadow_y
    );
}

const MpHud rac4_hud_calls = {
    .marker = draw_marker,
    .font = set_font,
    .print = print,
    .width = text_width,
    .text = disc_text,
    .team = team_ink,
    .box = func_00449E98,
    .font_now = font_now,
    .plain_marks = 1,
};

/* ---- What the shared HUD asks ---- */

static int measure(mp_hud_view* v) {
    int width, height;
    rac4_view_canvas canvas;

    rac4_screen_size(&width, &height);
    *v = (mp_hud_view){
        .w = (float)width,
        .h = (float)height,
        .side = (float)openrac_game_hud_side(),
        .middle_x = (float)width / 2,
        .middle_y = (float)height / 2,
        .shrink = 1,
        .screen_w = (float)width,
        .screen_h = (float)height,
        .scale = 1,
        .panel_h = (float)height,
        .views = 1,
    };

    if (rac4_split_canvas(&canvas)) {
        /* A view's canvas covers all of the view: nothing goes further out. */
        v->w = canvas.width;
        v->h = canvas.height;
        v->side = 0;
        v->corner_x = canvas.left;
        v->corner_y = canvas.top;
        v->middle_x = canvas.middle_x;
        v->middle_y = canvas.middle_y;
        v->scale = 0.75f;
        /* The player card's title and three rows, a line each in the smaller letters. */
        v->panel_h = CARD_IN_SPLIT;
        v->views = 2;
        v->beside = canvas.beside;
    }

    v->beside_match = v->side;

    return v->w >= 128 && v->h >= 96;
}

static void panel(const MpHud* hud, int top, int bottom, int left, int right) {
    (void)hud;
    func_0044ABC0(top, bottom, left, right, BOX_ALPHA, BOX_RGB);
}

static float row_y(int row) {
    return 0.475f + 0.062f * (float)row;
}

static float title_y(void) {
    return 0.405f;
}

static float highlight_y(int row, int views) {
    (void)views;
    return row_y(row);
}

static float highlight_h(int views) {
    return views == 2 ? 0.062f : 0.05f;
}

static void game_hud(int local, int shown) {
    h.covered[local] = !shown;
}

static void sound(int id) {
    func_00497980(id == 4 ? SOUND_CHOOSE : SOUND_MOVE);
}

static int lost_connection(void) {
    const struct mp_client* c = rac4_mp_client();

    return c == NULL || c->phase != MP_READY || GREF(int32_t, OPENRAC_LDATA(0, PLAYS_ALONE)) != 0;
}

/* The top of the message's box `box` on a page `high` pixels high, and how much of the box shows. */
static float box_top(gaddr box, float high, float* shown) {
    const float left = RAC4_HERE(float, box);
    const float y = RAC4_HERE(float, box + 0x18u) - RAC4_HERE(float, box + 0x08u) * left;
    const float size = RAC4_HERE(float, box + 0x20u) - RAC4_HERE(float, box + 0x10u) * left;

    *shown = RAC4_HERE(float, box + BOX_SHOWN);

    return (y - 0.5f * (size + BOX_BORDER)) * high;
}

/* How far what ends at `bottom` in the view that is drawn has to go up to stand over a message's box and on
 * the screen. It goes as fast as the box opens. */
static float lift(float bottom) {
    rac4_view_canvas canvas = {.height = WHOLE_VIEW};
    const int split = rac4_split_canvas(&canvas);
    const gaddr own = BOXES + BOX_BYTES * (gaddr)(split ? canvas.player : 0);
    float up = fmaxf(0, bottom - (canvas.height - UNDER_LINES));

    for (int n = 0; n < 2; n++) {
        float shown;

        const float top = n == 0 ? box_top(own, canvas.height, &shown)
                                 : box_top(BOX_OVER_ALL, WHOLE_VIEW, &shown) - canvas.top;

        /* A box over all views lies in one of them, or between. */
        if (shown > 0 && top > 0.25f * canvas.height && top < canvas.height) {
            up = fmaxf(up, (bottom - top + OVER_BOX) * fminf(1, 4 * shown));
        }
    }

    return up;
}

/* The game's lines: how many there are, and how far they go up. */
static int line_count(void) {
    return RAC4_HERE(int32_t, MATCH_LINES) + RAC4_HERE(int32_t, DEPARTURES);
}

static float lines_lift(void) {
    rac4_view_canvas canvas;
    const int views = rac4_split_canvas(&canvas) ? canvas.views : 1;

    const float first = views == 1   ? LINES_TOP
                        : views == 2 ? LINES_TOP_TWO + canvas.height - HALF_VIEW
                                     : LINES_TOP_MORE + canvas.height - HALF_VIEW;
    const int count = line_count();

    return count > 0 ? lift(first + (float)(count - 1) * (views == 1 ? 15.0f : 12.0f) + LINE_HIGH)
                     : 0;
}

/* Where the feed ends, over the game's lines or in their place. */
static float feed_place(const mp_hud_view* v) {
    const int lines = line_count();

    if (v->views == 2) {
        /* The game's lines start at 156 of a half's 208 and go down. */
        return v->h - (lines > 0 ? 56.0f : 30.0f);
    }

    return lines > 0 || lost_connection() ? LINES_TOP - 6 : LINES_TOP + 24;
}

static float feed_bottom(const mp_hud_view* v) {
    const float place = feed_place(v);

    return place - (line_count() > 0 ? lines_lift() : lift(place));
}

static void team_name(char* out, unsigned size, int team) {
    static const uint16_t NAMES[] =
        {0xF1A, 0xF1B, 0xF1C, 0xF1D, 0xF20, 0xF1F, 0x1644, 0xF1E, 0x3526, 0x3525};
    const gaddr text = team >= 0 && team < MP_CHAT_TEAMS ? func_0045E038(NAMES[team]) : 0;

    out[0] = 0;

    if (text != 0 && size != 0) {
        const size_t length = strnlen((const char*)G(text), size - 1);

        memcpy(out, G(text), length);
        out[length] = 0;
    }
}

/* ---- The scores ---- */

static int dead(gaddr hero) {
    return !(GREF(float, hero + HERO_HEALTH) > 0);
}

/* The disc shows a match's scores only after it. The port's board stands before a player who waits to
 * come back, until he opens the map to choose where, and for a moment before one who is out watches
 * the others. */
static int read_scores(int local, MpBoard* board) {
    const gaddr settings = rac4_match_settings(), own = rac4_local_hero(local);
    const gaddr rules = GREF(gaddr, RULES);

    if (settings == 0 || own == 0 || rules == 0 || !dead(own) || RAC4_HERE(int32_t, MATCH_OVER) != 0
        || func_00496E38(local) != 0 || rac4_watched(local) != GREF(int32_t, own + HERO_PLAYER)) {
        return 0;
    }

    const int mode = GREF(uint8_t, settings + SETTINGS_MODE);
    mpui_score players[MPUI_SCORE_LIMIT];
    int count = 0;

    board->local_slot = GREF(int32_t, own + HERO_PLAYER);
    board->teams = GREF(uint8_t, rules + RULES_TEAMS) != 0;
    board->clocks = mode == MODE_KING_OF_THE_HILL ? 1u : 0u;

    for (int slot = 0; slot < mp_wide_slots() && count < MPUI_SCORE_LIMIT; slot++) {
        const gaddr hero = rac4_match_hero(slot);

        if (hero == 0) {
            continue;
        }

        const int team = GREF(int32_t, hero + 0x2F14u);

        /* Only teams with a colour on this disc can score. */
        if (board->teams && (unsigned)team >= MP_CHAT_TEAMS) {
            continue;
        }

        players[count++] = (mpui_score){.slot = slot, .team = team};
    }

    if (count == 0) {
        return 0;
    }

    rac4_match_board(board, local, mode, players, count);

    for (int i = 0; i < board->rows.player_count; i++) {
        const gaddr name = mp_wide_at(WIDE_GS_NAMES, board->rows.players[i].slot);
        uint8_t raw[NAME_BYTES + 1] = {0};
        char utf8[3 * NAME_BYTES + 1];

        memcpy(raw, G(name), NAME_BYTES);
        rac4_front_utf8(utf8, sizeof utf8, raw);
        mp_board_name(board, i, utf8, sizeof utf8);
    }

    return board->rows.player_count != 0;
}

/* ---- A view ---- */

static const mp_hud_game PARTS = {
    .view = measure,
    .normal = INK,
    .selected = 0x80FFFFFFu,
    .disabled = 0x80686460u,
    .focus = 0x50A08468u,
    .kill_ink = 0x90FFFFFFu,   /* the game's own lines have one colour */
    .notice_ink = 0xA0D6CBBEu, /* the port's are the box's */
    .box = panel,
    .row_y = row_y,
    .title_y = title_y,
    .highlight_y = highlight_y,
    .highlight_h = highlight_h,
    .game_hud = game_hud,
    .sound = sound,
    .lost_connection = lost_connection,
    .feed_bottom = feed_bottom,
    .scores = read_scores,
    .team_name = team_name,
    .look = &rac4_match_look,
};

int rac4_hud_page(MpView* v) {
    *v = (MpView){.game = &rac4_hud_calls, .in = &PARTS};

    if (!measure(&v->at)) {
        return 0;
    }

    openrac_ui_room(v->at.side);
    v->w = v->at.w;
    v->h = v->at.h;
    v->scale = v->at.scale;
    v->views = v->at.views;

    return 1;
}

/* Level 0's 0x0059F8E8, the same in every level: the view's reticles. */
void func_L00_0059F8E8(int view) {
    func_L00_0059F8E8__game(view);
    rac4_coop_draw(view);

    if (!openrac_online.active || !openrac_online.match || view < 0 || view >= 2
        || !rac4_match_map()) {
        return;
    }

    rac4_ping_view(view, &rac4_hud_calls);
    mp_match_hud_draw(view, &rac4_hud_calls, &PARTS);
}

int rac4_match_hud_covered(int local) {
    return openrac_online.match && local >= 0 && local < 2 && h.covered[local];
}

/* ---- The game's own lines ---- */

/* Whose view is being drawn. */
static int view_now(void) {
    rac4_view_canvas canvas;

    return rac4_split_canvas(&canvas) ? canvas.player : 0;
}

/* The lines lie where the composer and the scores do. */
static int lines_hidden(void) {
    return rac4_match_hud_covered(view_now());
}

/* 0x00541060: the last kills. */
int func_00541060(void) {
    if (lines_hidden()) {
        return 0;
    }

    h.lines = 1;
    const int result = func_00541060__game();

    h.lines = 0;

    return result;
}

/* 0x005419D0: who left. */
int func_005419D0(void) {
    if (lines_hidden()) {
        return 0;
    }

    h.lines = 1;
    const int result = func_005419D0__game();

    h.lines = 0;

    return result;
}

/* 0x00457648: a line of text with a shadow. */
void func_00457648(
    unsigned long long colour, gaddr text, int length, float x, float y, float scale
) {
    if (h.lines) {
        rac4_view_canvas canvas;

        y -= lines_lift();

        if (rac4_split_canvas(&canvas)) {
            /* A tall view's lines stand as far from its bottom as a low one's. */
            y += canvas.height - HALF_VIEW;
        } else {
            const float side = (float)openrac_game_hud_side();

            x -= side;
            openrac_ui_room(side);
        }
    }

    func_00457648__game(colour, text, length, x, y, scale);
    openrac_ui_room(0);
}

/* ---- The names over the heads ---- */

/* One centred line, including its one-pixel shadow. The game reuses the text for the next
 * player, so keep the name and clan together until all the projections are in. */
struct player_label {
    int x, y, width, font, colour, shadow, length;
    int paired;
    float distance;
    char text[NAME_BYTES * 2];
};

/* The names collected during one view of the level. */
struct name_pass {
    int count;
    struct player_label labels[MP_ROOM_MAX];
};

/* The game can print the name from the settings or a copy with the clan appended. */
static float label_distance(gaddr text, const char* name) {
    /* There is no roster while the room changes. */
    if (rac4_match_settings() == 0) {
        return FLT_MAX;
    }

    /* Include the seats beyond the disc's ten. */
    for (int slot = 0; slot < mp_wide_slots(); slot++) {
        const gaddr at = mp_wide_at(WIDE_GS_NAMES, slot);
        const size_t size = strnlen(G(at), NAME_BYTES);

        /* Ignore only a clan tag. A space may belong to a longer guest name. */
        const int clan = name[size] == '[' || (name[size] == ' ' && name[size + 1] == '[');

        /* The game may have copied the same name into a temporary line. */
        if (at != text
            && (size == 0 || strncmp(name, G(at), size) != 0 || (name[size] != 0 && !clan))) {
            continue;
        }

        const gaddr hero = rac4_match_hero(slot);

        /* A departed player no longer has a position. */
        if (hero != 0) {
            return rac4_match_distance_squared(hero);
        }
    }

    return FLT_MAX;
}

/* A line of the HUD plus a gap for its shadow. */
#define NAME_PITCH 16

/* Checks the ink and shadow against all the nearer players in this view. */
static int label_fits(const struct name_pass* pass, int index, int x, int y) {
    const struct player_label* label = &pass->labels[index];

    /* Both lines are centred, with one pixel to spare at either end. */
    for (int n = 0; n < index; n++) {
        const struct player_label* other = &pass->labels[n];
        const int apart = (label->width + other->width) / 2 + 2;

        /* Stagger only lines whose ink could touch. */
        if (other->x - apart < x && x < other->x + apart && other->y - NAME_PITCH < y
            && y < other->y + NAME_PITCH) {
            return 0;
        }
    }

    return 1;
}

/* Keeps each name over its head if possible, trying one line above, then below, and so on. */
static void place_label(struct name_pass* pass, int index, const rac4_view_canvas* view) {
    struct player_label* label = &pass->labels[index];
    const int half = label->width / 2 + 1; /* include the shadow */
    const int left = (int)view->left + half;
    const int right = (int)(view->left + view->width) - half;
    const int columns[] = {label->x, left, right};

    /* In a low split view the column above the group can fill up. Try the sides too. */
    for (int column = 0; column < 3; column++) {
        const int x = columns[column];

        /* Try both directions before moving another line away. */
        for (int step = 0; step <= 2 * index; step++) {
            const int lines = step % 2 ? -(step + 1) / 2 : step / 2;
            const int y = label->y + NAME_PITCH * lines;

            /* Any move must stay inside this view. */
            if ((step || column) && (y < view->top || y + NAME_PITCH > view->top + view->height)) {
                continue;
            }

            /* Keep the game's projection if even the sides are full. */
            if (label_fits(pass, index, x, y)) {
                label->x = x;
                label->y = y;
                return;
            }
        }
    }
}

/* Reserves space nearest first, then paints the nearest last if the view is completely full. */
static void draw_labels(struct name_pass* pass) {
    const int font = font_now();

    int width, height;
    rac4_view_canvas canvas;

    GFRAME(text, sizeof pass->labels[0].text);

    rac4_screen_size(&width, &height);
    const float side = (float)width / 2 * (openrac_game_picture_wider() - 1);

    /* A single view includes both wings of the wide picture. */
    if (!rac4_split_canvas(&canvas)) {
        canvas = (rac4_view_canvas){.left = -side, .width = width + 2 * side, .height = height};
    }

    /* Players without a hero come after those we could place in the world. */
    for (int n = 1; n < pass->count; n++) {
        const struct player_label label = pass->labels[n];
        int at = n;

        /* Leave equal distances in the order the game submitted them. */
        while (at > 0 && label.distance < pass->labels[at - 1].distance) {
            pass->labels[at] = pass->labels[at - 1];
            at--;
        }

        pass->labels[at] = label;
    }

    /* A farther name must give way to every nearer one. */
    for (int n = 0; n < pass->count; n++) {
        place_label(pass, n, &canvas);
    }

    openrac_ui_room(side);

    /* Keep every name the game chose to show, including all teammates. */
    for (int n = pass->count - 1; n >= 0; n--) {
        const struct player_label* label = &pass->labels[n];
        memcpy(G(text), label->text, sizeof label->text);
        set_font(label->font);

        /* The game prints the shadow first, one pixel down and to the right. */
        if (label->paired) {
            func_004572E0__game(label->x + 1, label->y + 1, label->shadow, text, label->length);
        }

        func_004572E0__game(label->x, label->y, label->colour, text, label->length);
    }

    openrac_ui_room(0);
    set_font(font);
}

/* Level 0's 0x006B1190, the same in every level: the names of the players in sight. */
void func_L00_006B1190(gaddr moby) {
    /* The roster and camera here are those of a network match. */
    if (!openrac_online.active || !openrac_online.match) {
        func_L00_006B1190__game(moby);
        return;
    }

    struct name_pass pass = {0};
    h.names = &pass;
    func_L00_006B1190__game(moby);
    h.names = NULL;
    draw_labels(&pass);
}

/* 0x004572E0: a line about its middle. A name is printed twice, its shadow first. */
int func_004572E0(int x, int y, int colour, gaddr text, int length) {
    struct name_pass* pass = h.names;

    /* Other centred text goes straight to the game. */
    if (pass != NULL) {
        const int width = func_00454780(text, length, 1.0f);

        struct player_label* last = pass->count ? &pass->labels[pass->count - 1] : NULL;

        const size_t limit = sizeof pass->labels[0].text;

        /* A bounded line need not end in a zero. */
        const size_t end = length >= 0 && (size_t)length < limit ? (size_t)length : limit;
        const size_t size = strnlen(G(text), end);

        /* Both halves of a name must move together. */
        if (last != NULL && !last->paired && last->x == x + 1 && last->y == y + 1
            && last->length == length && strlen(last->text) == size
            && memcmp(last->text, G(text), size) == 0) {
            last->paired = 1;
            last->shadow = last->colour;
            last->colour = colour;
            last->x = x;
            last->y = y;
            return x - width / 2;
        }

        /* A longer line or an extra call is not a player's name. */
        if (pass->count < MP_ROOM_MAX && size < limit) {
            struct player_label* label = &pass->labels[pass->count++];
            label->x = x;
            label->y = y;
            label->colour = colour;
            label->font = font_now();
            label->width = width;
            label->length = length;
            memcpy(label->text, G(text), size);
            label->distance = label_distance(text, label->text);
            return x - width / 2;
        }
    }

    const int result = func_004572E0__game(x, y, colour, text, length);

    openrac_ui_room(0);

    return result;
}

/* ---- Each frame ---- */

gaddr rac4_match_text(const char* utf8) {
    static gaddr text;
    char bytes[129];

    if (text == 0) {
        text = openrac_guest_static(sizeof bytes);
    }

    mp_text_hud(bytes, sizeof bytes, utf8, openrac_online.hud.glyphs);
    memcpy(G(text), bytes, sizeof bytes);

    return text;
}

void rac4_match_message(gaddr text, int frames) {
    func_L00_0061E508(text, frames);
}

/* The player walks and shoots: his directional pad is the port's, for quick chat and marks. The game
 * uses it on the map where he chooses his place, and with the quick select open. */
static int plain_play(int local, gaddr hero) {
    if (hero == 0 || dead(hero) || GREF(int32_t, GAME_MODE) != MODE_PLAY
        || RAC4_HERE(int32_t, MATCH_OVER) != 0 || func_00496E38(local) != 0) {
        return 0;
    }

    const gaddr pad = GREF(gaddr, hero + HERO_PAD);

    return pad != 0 && (GREF(int32_t, pad + PAD_HELD) & PAD_TRIANGLE) == 0;
}

void rac4_match_hud_tick(void) {
    const struct mp_client* c = rac4_mp_client();
    unsigned free = 0;
    int watching = 0;

    if (!openrac_online.match || !rac4_match_map()) {
        openrac_online.dpad = 0;
        memset(h.covered, 0, sizeof h.covered);
        return;
    }

    /* Both views share the message box. A spectator's caption fills it every frame. */
    for (int local = 0; c != NULL && local < c->locals && local < MP_LOCAL_MAX; local++) {
        const gaddr hero = rac4_local_hero(local);

        free |= (unsigned)plain_play(local, hero) << local;
        watching |= rac4_out_of_match(hero);
    }

    openrac_online.dpad = free;

    /* Keep a pending refusal until the reconnect message or spectator caption has gone. */
    if (c != NULL && c->phase != MP_READY && c->resume.until != 0) {
        rac4_match_message(
            rac4_match_text(openrac_say("The connection was lost. Trying to come back...")), 5
        );
    } else if (!watching && openrac_social_take_outcome() == OPENRAC_SOCIAL_REFUSED) {
        /* The match has no menu notice. Leave the refusal up for three seconds at 60 Hz. */
        rac4_match_message(
            rac4_match_text(openrac_say("It was not taken. Try again in a moment.")), 3 * 60
        );
    }
}
