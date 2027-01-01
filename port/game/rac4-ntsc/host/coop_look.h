/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What a player sees of the others in an online co-op campaign: their names, health and state under
 * the bolts, a line in the game's help box when somebody waits, pauses, leaves or comes back, and
 * the question whether to play on alone. The network part fills rac4_coop every frame, a frame in
 * which the game stands still too; coop_look.c draws it with the game's own steel, box and font. */
#ifndef OPENRAC_RAC4_COOP_LOOK_H
#define OPENRAC_RAC4_COOP_LOOK_H

#include <stdint.h>

enum {
    RAC4_COOP_SEATS = 4
};

/* What a player does. */
enum rac4_coop_state {
    RAC4_COOP_PLAYING,
    RAC4_COOP_LOADING, /* the level loads, or a copy of the game is on its way */
    RAC4_COOP_HELD,    /* the line is too slow: the hero stands until the player has caught up */
    RAC4_COOP_MENU,
    RAC4_COOP_PAUSED, /* holds the pause for everyone */
    RAC4_COOP_RECONNECTING,
    RAC4_COOP_DEAD,
    RAC4_COOP_LEFT
};

/* A question over the game. */
enum rac4_coop_ask {
    RAC4_COOP_ASK_NONE,
    RAC4_COOP_ASK_ALONE, /* everyone else has left */
    RAC4_COOP_ASK_LOST   /* this player's own link is gone for good */
};

/* Its answers. */
enum rac4_coop_answer {
    RAC4_COOP_NO_ANSWER,
    RAC4_COOP_GO_ON,
    RAC4_COOP_LEAVE
};

/* The presses the question reads. */
enum {
    RAC4_COOP_PRESS_UP = 1,
    RAC4_COOP_PRESS_DOWN = 2,
    RAC4_COOP_PRESS_CHOOSE = 4
};

struct rac4_coop_seat {
    int here; /* somebody has the seat */
    int state;
    int seconds; /* with RECONNECTING: until the seat is given up; -1 not known */
    int team;    /* the suit's colour */
    float health, health_most;
    char name[33]; /* UTF-8 */
};

struct rac4_coop_view {
    int active;       /* 0: nothing is drawn */
    int own;          /* this player's seat */
    unsigned waiting; /* a bit for each seat the game stands still for, once that can be felt */
    int lost;         /* this player's own link is down and tried again */
    int seconds;      /* and for how long yet, -1 not known */
    int ask;
    unsigned presses; /* while a question is up: this frame's, straight from the player's device */
    struct rac4_coop_seat seats[RAC4_COOP_SEATS];
};

extern struct rac4_coop_view rac4_coop;

/* Draws it all in view `view`. The hook of the view's reticles calls it (mp_hud.c). */
void rac4_coop_draw(int view);

/* A blank of a game that stands and waits: its last picture, with the line over it that says why. `first`
 * at the wait's first of these. */
void rac4_coop_draw_standing(int first);

/* Takes the answer to the question: 0 until the player gave one. */
int rac4_coop_take_answer(void);

/* How far down the others' panel reaches in a view, in its pixels; 0 while there is none. */
float rac4_coop_panel_foot(void);

/* TEST ONLY: OPENRAC_RAC4_COOP_DEMO=play, one, two, wait, pause, back, lost, alone or gone shows
 * made-up partners. */
void rac4_coop_demo(void);

#endif
