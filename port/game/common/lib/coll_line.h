/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * The line query of Up Your Arsenal and Deadlocked, hand-written on the console, on a line the
 * scratchpad can hold (coll_line.c).
 */
#ifndef OPENRAC_GAME_COLL_LINE_H
#define OPENRAC_GAME_COLL_LINE_H

#include "openrac/guest.h"

/* A translated copy of the query: the line from `from` to `to` (game addresses of vec4s), then its
 * flags, moby and last argument. */
typedef int (*openrac_coll_line_fn)(int from, int to, int flags, int moby, int x);

/* How many 4-unit cells the line crosses; negative for one with an end that is not finite. */
float openrac_coll_line_cells(int from, int to);

/* Whether the scratchpad holds a line of `cells`. */
int openrac_coll_line_fits(float cells);

/* The query on the line, cut to what the scratchpad holds; a line with an end that is not finite is
 * a miss (0, nothing written). */
int openrac_coll_line(openrac_coll_line_fn query, int from, int to, int flags, int moby, int x);

/* Marks each moby from `first` to `end` that has collision and a bounding sphere that is not finite as
 * met by the query about to run, whose hit record is `hit`, so the query passes it by. */
void openrac_coll_line_skip_unbounded(gaddr first, gaddr end, gaddr hit);

#endif
