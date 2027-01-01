/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The match HUD of the port (common/lib/mp_match_hud.c) with this game's view, its map's own
 * panels (mp_hud_panel.c: the pause menu's frame for Players, the network-error box for notices
 * and the composer) and its scores (mp_score_hud.c). */
#include <math.h>
#include <rac3_version.h>

#include "../../common/lib/mp_text.h"
#include "mp_hud_panel.h"
#include "mp_ping.h"
#include "mp_score_hud.h"
#include "mp_teams.h"
#include "mp_wide.h"
#include "mpui/words.h"
#include "openrac/guest.h"
#include "split_view.h"
#include "ui_adapter.h"

#define HUD_FONT RAC3_MADDR(0x00241470u)

static int current_font(void) {
    return GREF(int, HUD_FONT);
}

MpHud mp_hud_calls(const MpHud* hud) {
    MpHud drawn = *hud;
    drawn.font_now = current_font;
    return drawn;
}

static int measure_view(mp_hud_view* v) {
    if (!mp_hud_size(&v->w, &v->h)) {
        return 0;
    }
    v->side = mp_hud_side(v->w);
    Rac3SplitCanvas split;
    v->views = rac3_split_canvas(&split) ? 2 : 1;
    rac3_ui_screen(&v->screen_w, &v->screen_h);
    rac3_ui_view_corner(&v->corner_x, &v->corner_y);
    /* A split screen's match HUD stands higher than the lists, at the same edge. */
    v->beside_match = v->views == 2 ? v->side - split.match + v->w * 0.03f : v->side;
    v->shrink = v->views == 2 ? split.scale : 1;
    v->middle_x = v->views == 2 ? split.middle_x : v->w / 2;
    v->middle_y = v->views == 2 ? split.middle_y : v->h / 2;
    v->beside = v->views == 2 && split.beside;
    v->scale = v->views == 2 ? 0.75f : 1.0f;
    v->panel_h = v->views == 2 ? 224 : v->h;
    return 1;
}

/* The top of the row above the map's own lines. With one player on the
 * console, func_L39_0066FC08 writes its kills down from y 360 (162 with
 * two) and func_L39_006702A0 its departures up from 390, past the kills. */
static float feed_above(const mp_hud_view* v) {
    int kills, departures;
    mp_panel_feed(&kills, &departures);
    if (v->views == 2) {
        /* The lines stand at the bottom of a view taller than the game's (hud.c). */
        return v->h - 62 - 12 * (float)(kills + departures);
    }
    /* The network-error box starts at y 329. The departures stand above it then (hud.c). */
    if (mp_panel_lost_connection()) {
        return fminf(320, 390.0f - 15.0f * (float)(MP_PANEL_LOST_LINES - 1 + departures));
    }
    float y = 390;
    if (kills) {
        y = 360;
    }
    if (departures) {
        y = fminf(y, 390.0f - 15.0f * (float)(kills + departures));
    }
    return y;
}

/* Prints the same short colour names on all pages of a wide board. */
static void score_team_name(char* out, unsigned size, int team) {
    mp_text_game(out, size, openrac_say(rac3_team_key(team)));
}

static const mp_hud_game hud_parts = {
    .view = measure_view,
    .normal = MP_PANEL_NORMAL,
    .selected = MP_PANEL_SELECTED,
    .disabled = MP_PANEL_DISABLED,
    .focus = 0x402299DEu,      /* the pause menu's highlight (func_L39_005E3C18) */
    .kill_ink = 0x90FFFFFFu,   /* func_L39_0066FC08's kill lines */
    .notice_ink = 0xB080FFFFu, /* func_L39_006702A0's departure lines */
    .box = mp_panel_box,
    .players = mp_panel_players,
    .players_hide = mp_panel_players_hide,
    .row_y = mp_panel_row_y,
    .title_y = mp_panel_title_y,
    .highlight_y = mp_panel_highlight_y,
    .highlight_h = mp_panel_highlight_h,
    .game_hud = mp_panel_hud,
    .radar = mp_hud_radar,
    .sound = mp_panel_sound,
    .lost_connection = mp_panel_lost_connection,
    .feed_bottom = feed_above,
    .scores = mp_score_read,
};

void mp_chat_view(int local, const MpHud* hud) {
    const MpHud drawn = mp_hud_calls(hud);
    mp_hud_game parts = hud_parts;

    /* The small board keeps its original numbered headings. */
    if (rac3_mp_wide_slots() > kRac3DiscTeams) {
        parts.team_name = score_team_name;
    }

    mp_match_hud_draw(local, &drawn, &parts);
}
