/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */
/*
 * Going Commando: the map's labels keep the map's clip (map_labels.c).
 */
#ifndef OPENRAC_RAC2_MAP_LABELS_H
#define OPENRAC_RAC2_MAP_LABELS_H

/* Called before the game draws the map (`clipped`: cut to its window) and, with 0, after it
 * (map_markers.c). */
void rac2_map_drawn(int clipped);
/* Called before a box text in the small font, the map's labels' print, and, with 0, after it
 * (font.c). */
void rac2_map_label(int printing);
/* Whether a label of the clipped map is being printed with the fix on: what it asks to be cut to
 * is then left out, so that the map's own clip stays (draw_settings.c). */
int rac2_map_label_keeps_clip(void);

#endif
