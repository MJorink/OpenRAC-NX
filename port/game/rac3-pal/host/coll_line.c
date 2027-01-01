/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Up Your Arsenal's line query (hand-written, IDENTIFIED.tsv: the boot program's 0x003D4068,
 * frontbin's 0x003D3CB0, Veldin's 0x003FA5F0 and every level's copy) on lines the scratchpad can hold
 * (../../common/lib/coll_line.c).
 *
 * Single-player cuts an overlong line to the scratchpad limit. Multiplayer needs
 * a decision for the whole segment. A partial cast can report a hit against a
 * different target, so an overlong multiplayer line takes the native miss path.
 *
 *   int coll_line(const vec4 *from, const vec4 *to, int flags, int moby, int x)
 */
#include "../../common/lib/coll_line.h"

#include <rac3_version.h>
#include <stdint.h>

#include "mp_hits.h"
#include "mp_log.h"
#include "openrac/guest.h"
#include "rac3_coll_line.h"

int mp_net_log(void);

/* The single-player levels' moby table (Veldin's addresses, the loaded level's through
 * OPENRAC_LDATA; the query reads the same words, $gp + 0x376C on Veldin) and the line hit record
 * the query keeps its count in (Veldin's 0x001EAA00, +0x10). */
#define MOBY_FIRST OPENRAC_LDATA(1, (gaddr)RAC3_LADDR(1, 0x001E001Cu))
#define MOBY_END OPENRAC_LDATA(1, (gaddr)RAC3_LADDR(1, 0x001E0024u))
#define LINE_HIT OPENRAC_LDATA(1, (gaddr)RAC3_LADDR(1, 0x001EAA00u))

/* func_003D3CB0 and its copies. Map zero uses the single-player clipping
 * rule. The multiplayer maps and menu preserve the hit record on a miss. */
int rac3_coll_line(int map, rac3_coll_line_fn query, int from, int to, int flags, int moby, int x) {
    /* The single-player levels' and programs' copies. */
    if (map == 0) {
        return openrac_coll_line(query, from, to, flags, moby, x);
    }

    const float cells = openrac_coll_line_cells(from, to);

    /* A NaN end: a miss, as the query's (0, and the hit record left as it was). */
    if (cells < 0.0f) {
        return 0;
    }

    /* A line the scratchpad holds runs as it comes. */
    if (openrac_coll_line_fits(cells)) {
        return rac3_mp_hits_line(query, from, to, flags, moby, x);
    }

    if (mp_net_log()) {
        const float* a = (const float*)G((gaddr)from);
        const float* b = (const float*)G((gaddr)to);

        rac3_mp_log(
            "[warning] rac3: drop collision map=%d moby=%08x cells=%g "
            "from=(%g,%g,%g) to=(%g,%g,%g)\n",
            map,
            (unsigned)moby,
            cells,
            a[0],
            a[1],
            a[2],
            b[0],
            b[1],
            b[2]
        );
    }

    return 0;
}

/* The boot program's copy, frontbin's, and the single-player levels' (Veldin's place, the
 * catalogue's row func_003D3CB0). Level 39's and the maps' are in mp.c and mp_maps.c. */
int func_003D4068__game(int from, int to, int flags, int moby, int x);
int func_003D3CB0__frontbin__game(int from, int to, int flags, int moby, int x);
int func_L01_003FA5F0__game(int from, int to, int flags, int moby, int x);

/* Runs the boot program's coll_line on a line the scratchpad can hold. */
int func_003D4068(int from, int to, int flags, int moby, int x) {
    return rac3_coll_line(0, func_003D4068__game, from, to, flags, moby, x);
}

/* Runs frontbin's coll_line on a line the scratchpad can hold. */
int func_003D3CB0__frontbin(int from, int to, int flags, int moby, int x) {
    return rac3_coll_line(0, func_003D3CB0__frontbin__game, from, to, flags, moby, x);
}

/* Runs the single-player levels' coll_line on a line the scratchpad can hold. */
int func_L01_003FA5F0(int from, int to, int flags, int moby, int x) {
    openrac_coll_line_skip_unbounded(GREF(gaddr, MOBY_FIRST), GREF(gaddr, MOBY_END), LINE_HIT);
    return rac3_coll_line(0, func_L01_003FA5F0__game, from, to, flags, moby, x);
}
