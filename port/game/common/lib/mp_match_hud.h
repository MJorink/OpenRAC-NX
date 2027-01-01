/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What a player sees over an online match besides the game's own HUD: the chat and its composer,
 * the Players panel, who is talking, the voice warnings and the scoreboard. One text for every
 * game with online play: each gives its view's measures, its panels and its scores (mp_hud_game)
 * and the drawing calls of the program that is loaded (MpHud). */
#ifndef OPENRAC_MP_MATCH_HUD_H
#define OPENRAC_MP_MATCH_HUD_H

#include <stdint.h>

#include "mpui/scoreboard.h"

/* The drawing calls, borrowed for one pass over one view. All take the game's addresses. */
typedef void (*mp_ping_marker)(int, float, float);
typedef int (*mp_ping_font)(int);
typedef void (*mp_ping_print)(
    float, float, float, float, int, int, int, int, int, unsigned long long, float, float
);

typedef struct {
    mp_ping_marker marker;                               /* a reticle record, drawn at a place */
    mp_ping_font font;                                   /* makes a font the current one */
    mp_ping_print print;                                 /* FontPrint */
    int (*width)(int, int, float);                       /* a text's width in the current font */
    int (*text)(int);                                    /* the disc's text of an id */
    int (*team)(int);                                    /* a team's colour */
    void (*box)(int, int, int, int, unsigned long long); /* top, bottom, left, right, colour */
    int (*font_now)(void);                               /* the font that is current */
    int plain_marks; /* marks without the port's team badges, their hint in letters of full size */
} MpHud;

/* A player's view: the canvas the HUD is laid out on and where it lies in the picture. */
typedef struct {
    float w, h;
    float side;         /* how far the HUD's sides lie outside the canvas */
    float beside_match; /* where the lists at the right start: the side, or by the match's HUD */
    float corner_x, corner_y; /* the canvas's top left in the picture */
    float middle_x, middle_y; /* its middle there */
    float shrink;             /* how many of the picture's pixels one of its own takes */
    float screen_w, screen_h; /* the picture's size */
    float scale;              /* the size of the texts, 1 in a view of the whole picture */
    float panel_h;            /* the height the game's own panels are laid out in, in the middle */
    int views, beside;        /* how many views share the picture, and whether side by side */
} mp_hud_view;

enum {
    MP_PANEL_ROWS = 3
};

/* The live scores as a page of the board. */
typedef struct {
    mpui_score_page rows;
    int teams;            /* the players stand under their teams */
    int flags;            /* captures and returns, not points and deaths */
    const char* heads[2]; /* the two columns' headings in English, NULL for the usual ones */
    unsigned clocks;      /* bit 0 or 1: that column counts seconds */
    unsigned page, pages;
    int local_slot; /* The player whose page opens in this view. */
    char names[MPUI_PAGE_MOST][17];
    mpui_score totals[MPUI_TEAM_LIMIT]; /* every team, the best first; for a look of its own */
    int total_count;
} MpBoard;

struct MpView; /* mp_match_draw.h */

/* A player who talks, or this one while his voice cannot go out yet. */
typedef struct {
    const char* name; /* in UTF-8 */
    int team;         /* -1 without one */
    int waiting;
    float level; /* 0 to 1 */
} MpVoice;

enum {
    MP_VOICE_ROWS = 6
};

/* A game's own look, from its own panels. A part left NULL is drawn as the shared HUD does. */
typedef struct mp_match_look {
    void (*scores)(const struct MpView* v, const MpBoard* board);
    void (*voices)(const struct MpView* v, const MpVoice* rows, int count);
    void (*composer)(const struct MpView* v); /* writing, and quick chat */
    /* The frame of the Players panel and its selected row, by their edges. */
    void (*panel)(const struct MpView* v, float left, float top, float right, float bottom);
    void (*selected)(const struct MpView* v, float left, float top, float right, float bottom);
    int plain_names; /* a sender is his name alone, without the port's pictures */
} mp_match_look;

/* What the match HUD asks of a game. */
typedef struct {
    int (*view)(mp_hud_view* view);             /* measures the view being drawn; 0: draw nothing */
    uint32_t normal, selected, disabled, focus; /* the colours of a panel's rows */
    uint32_t kill_ink, notice_ink; /* of the game's kill lines and its departure lines */

    /* The game's panel: its chamfered body and its frame. */
    void (*box)(const MpHud* hud, int top, int bottom, int left, int right);
    /* The Players panel out of the game's own menu: a title and three rows. Returns 0 when the menu
     * cannot be reached, and may be NULL: the panel is then drawn here in the game's box. */
    int (*players)(
        int local,
        const char* title,
        uint32_t title_colour,
        const char* const rows[MP_PANEL_ROWS],
        const uint32_t colours[MP_PANEL_ROWS],
        int cursor
    );
    void (*players_hide)(int local); /* takes it down; may be NULL */
    /* The panel's places, in fractions of the view: the rows' and the title's middles, and the
     * highlight's middle and height with `views` players on the screen. */
    float (*row_y)(int row);
    float (*title_y)(void);
    float (*highlight_y)(int row, int views);
    float (*highlight_h)(int views);

    /* The game's own match HUD, off (0) while a full page covers the view. */
    void (*game_hud)(int local, int shown);
    void (*radar)(int local, const MpHud* hud);    /* marks on the game's radar; may be NULL */
    void (*sound)(int id);                         /* 3: a cursor moves, 4: a choice */
    int (*lost_connection)(void);                  /* the game's box about the lost link is up */
    float (*feed_bottom)(const mp_hud_view* view); /* the top of the row above the game's lines */
    int (*scores)(int local, MpBoard* board);      /* 0 while no board is up */
    /* A team's name in the game's bytes; NULL for "Team 1". */
    void (*team_name)(char* out, unsigned size, int team);
    const mp_match_look* look; /* may be NULL */
} mp_hud_game;

/* Where the Players panel stands and how wide its rows are, in fractions of the view. */
#define MP_PANEL_X 0.502f
#define MP_PANEL_W 0.45f

/* Draws local player `local`'s view and publishes the places the pointer can hit. */
void mp_match_hud_draw(int local, const MpHud* hud, const mp_hud_game* game);

/* The disc's text `id`, or `fallback` when it has none. */
const char* mp_hud_caption(const MpHud* hud, int id, const char* fallback);

/* The page of `pages` the board shows now: it turns by itself and by hand. All views share it. */
unsigned mp_board_page(unsigned pages);
/* A board with a page per view. Open on `first` and give it a full turn before advancing. */
unsigned mp_board_page_from(int local, unsigned pages, unsigned first);
/* Names row `row` from a name of at most `size` bytes, which may lack its end. */
void mp_board_name(MpBoard* board, int row, const char* name, unsigned size);

#endif
