/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * How far Size Matters' own view is opened for the window's picture (wide_view.c). */
#ifndef OPENRAC_RAC5_WIDE_VIEW_H
#define OPENRAC_RAC5_WIDE_VIEW_H

#ifdef __cplusplus
extern "C" {
#endif

/* How many times wider and taller than the game's 4:3 view the picture being drawn shows the world:
 * the tangents of half the view's angles are the game's times these. 1 and 1 for the game's own. */
typedef struct rac5_opened_view {
    float across;
    float down;
} rac5_opened_view;

/* Returns what the game's projections of this picture are opened by. */
rac5_opened_view rac5_wide_view(void);

#ifdef __cplusplus
}
#endif

#endif /* OPENRAC_RAC5_WIDE_VIEW_H */
