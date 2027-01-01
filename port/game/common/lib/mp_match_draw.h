/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What a game's own look of the match HUD (mp_match_look) draws with: the view and the shared
 * texts. mp_match_hud.c has them. */
#ifndef OPENRAC_MP_MATCH_DRAW_H
#define OPENRAC_MP_MATCH_DRAW_H

#include "mp_match_hud.h"
#include "openrac/game_host.h"

typedef struct MpView {
    const MpHud* game;
    const mp_hud_game* in;
    struct openrac_chat_editor* edit;
    struct openrac_chat_hit* hits;
    int local, views;
    mp_hud_view at;
    float w, h, scale;
} MpView;

/* A line of text with its middle at `y`: from `x` on, or about it. Narrowed to `limit`; returns the
 * width it takes. */
float mp_draw_label(
    const MpView* v,
    const char* text,
    float x,
    float y,
    float limit,
    float scale,
    uint32_t colour,
    int centre
);
/* A name or message as a player wrote it, in UTF-8, with the accents the font lacks. */
float mp_draw_words(
    const MpView* v,
    const char* utf8,
    float x,
    float y,
    float limit,
    float scale,
    uint32_t colour,
    int centre
);
/* Writes `english` in the player's language, in the font's bytes. */
const char* mp_draw_say(char out[129], const char* english);
void mp_draw_strip(const MpView* v, float x, float y, float w, float h, unsigned colour);
/* What the pointer hits at a place. */
void mp_draw_hit(const MpView* v, int action, float x, float y, float w, float h);
/* A team's colour, light enough for text over the picture. */
uint32_t mp_draw_team_text(const MpView* v, int team);
/* The lines of the chat, the last above `last` and none above `top`. */
void mp_draw_feed(const MpView* v, float last, float top);
/* The insertion point and the marked part of the message being written, about the middle of `x`. */
void mp_draw_caret(
    const MpView* v, const char* draft, float x, float y, float limit, float pitch, float scale
);
/* Phrase `row` of quick chat in UTF-8 and its direction on the pad or the wheel; NULL for none. */
const char* mp_draw_phrase(const MpView* v, int row, char direction[129]);
/* A player's voice: an MPUI badge number of MPUI_MIC_OFF, _QUIET, _TALKING or _SOUND. */
int mp_draw_voice(const struct openrac_chat_member* member);

#endif
