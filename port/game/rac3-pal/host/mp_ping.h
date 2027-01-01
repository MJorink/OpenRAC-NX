/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors */
#ifndef OPENRAC_RAC3_MP_PING_H
#define OPENRAC_RAC3_MP_PING_H

#include <stdint.h>

#include "../../common/lib/mp_match_hud.h"
#include "../../common/lib/mp_pings.h"
#include "openrac/guest.h"
#include "rac3_coll_line.h"

int mp_hud_size(float* w, float* h);
/* How far the HUD's sides lie outside a view `width` pixels wide: the player's "HUD: Edges" in a
 * picture wider than 4:3, and 0 in a view that has only part of the picture's width. */
float mp_hud_side(float width);
/* The visible element `id` of a GUI page, 0 for none. */
uint32_t mp_hud_element(uint32_t page, uint32_t id);
/* Mark only visible directional widgets in this player's view. */
void mp_hud_radar(int local, const MpHud* hud);

/* Add a team badge to a name the map has just printed with its current font. */
void mp_hud_name(
    const MpHud* hud,
    float x,
    float y,
    float scale,
    uint32_t ink,
    uint32_t text,
    int length,
    int align
);
void mp_chat_view(int local, const MpHud* hud);
void mp_ping_view(int map, int local, const MpHud* hud);
/* Gives the shared marks this game (mp_ping.c). */
void rac3_ping_use(void);
extern const PingStyle rac3_ping_styles[PING_KINDS];
/* The same calls with those this disc needs no call for. */
MpHud mp_hud_calls(const MpHud* hud);
/* The way from the pause menu to the multiplayer settings (mp_pause_hud.c), in local play too.
 * mp_pause_pads notes the button's presses, once an update; mp_pause_view opens the settings when
 * player `local` has pressed it. mp_pause_waits returns 1 until mp_pause_draw has drawn the line
 * that names it, over the darkened view. */
void mp_pause_pads(void);
/* Takes the paused player's controller report before the game can act on the same press. */
void mp_pause_report(int port, uint8_t* report, int analog);
/* Draws the settings above the game's own pause screen, once per picture. */
void mp_pause_settings(void);
/* Returns 1 while the settings cover the match, pause menu included. */
int mp_pause_covers(void);
/* Releases the paused controller and any text field before a program change. */
void mp_pause_reset(void);
void mp_pause_view(int local, const MpHud* hud);
int mp_pause_waits(void);
void mp_pause_draw(void);
/* Returns the pad of local player `local` while their pause menu is up in a match, 0 otherwise
 * (mp_fixes.c). */
gaddr rac3_mp_paused_pad(int local);

/* Returns map `map`'s own line query, bounded to the scratchpad, or NULL for no map. */
rac3_coll_line_fn mp_ping_line(int map);
/* The collision function is the loaded map's bounded wrapper. */
int mp_ping_camera(PingCamera* camera);
int mp_ping_trace(const PingCamera* camera, rac3_coll_line_fn line, int skip, PingPoint* point);

#endif
