/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked's line query (0x00441088, hand-written; every program's copy) on lines the scratchpad can
 * hold, as Up Your Arsenal's (rac3-pal/host/coll_line.c, common/lib/coll_line.c).
 */
#include "../../common/lib/coll_line.h"

#include "openrac/guest.h"

/* The moby table's first spawned moby and its end, and the query's hit record. */
#define MOBY_FIRST OPENRAC_DATA(0x0022140Cu)
#define MOBY_END OPENRAC_DATA(0x00221410u)
#define LINE_HIT OPENRAC_DATA(0x00239740u)

int func_00441088__game(int from, int to, int flags, int moby, int x);

int func_00441088(int from, int to, int flags, int moby, int x) {
    openrac_coll_line_skip_unbounded(GREF(gaddr, MOBY_FIRST), GREF(gaddr, MOBY_END), LINE_HIT);

    return openrac_coll_line(func_00441088__game, from, to, flags, moby, x);
}
