/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Going Commando: the map's icons and texts stay inside the map on USA v1.01 (T-276).
 *
 * DrawMapOverlay (func_00295F60) cuts what it draws to the map's window, then draws each icon with
 * its label, and the hero's arrow last. A label is printed by FontPrintWindow (func_0027FC70), which
 * cuts the text to the label's box and then sets the whole screen again, not the map's window. From
 * the first label on, nothing is cut to the map: the later icons and the arrow are drawn over the
 * frame and past it, and so is a label by the map's edge.
 *
 * USA v2.00 and PAL print the labels with the text window's flag 0x10, which leaves the clip alone
 * (src/us2 and src/pal, game/text/font_print_window.c). v1.01 has no such flag. With fix_map_clip on,
 * the clips a label's print asks for are left out here, as those discs do. Off keeps v1.01's.
 */
#include "map_labels.h"

#include "openrac/game_host.h"
#include "rac2.h"

#if defined(RAC2_PRIMARY)

/* Whether the map is being drawn cut to its window with the fix on, and one of its labels. */
static int s_map;
static int s_label;

void rac2_map_drawn(int clipped) {
    static const unsigned char* fix; /* The fix's switch, looked up on the first map. */

    /* The switch is looked up once and read each map. */
    if (!fix) {
        fix = openrac_game_fix("fix_map_clip");
    }

    s_map = clipped && *fix;
}

void rac2_map_label(int printing) {
    s_label = printing && s_map;
}

int rac2_map_label_keeps_clip(void) {
    return s_label;
}

#else

/* The other discs' labels leave the map's clip alone themselves. */
void rac2_map_drawn(int clipped) {
    (void)clipped;
}

void rac2_map_label(int printing) {
    (void)printing;
}

int rac2_map_label_keeps_clip(void) {
    return 0;
}

#endif
