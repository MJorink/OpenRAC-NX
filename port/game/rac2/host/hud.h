/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/*
 * Going Commando: what a ship level's HUD keeps in the middle while "HUD: Edges" stretches the rest
 * of it (hud.c), for the font's prints (font.c).
 */
#ifndef OPENRAC_RAC2_HUD_H
#define OPENRAC_RAC2_HUD_H

/* Whether text printed at `x` is the line in a ship level's middle panel. */
int rac2_hud_panel_text(int x);
/* Ends the stretch for what stays in the middle, and starts it again; both do nothing without one. */
void rac2_hud_leave_stretch(void);
void rac2_hud_resume_stretch(void);

#endif
