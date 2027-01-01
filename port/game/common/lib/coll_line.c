/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * The line query of Up Your Arsenal (0x003D3CB0 and its copies) and Deadlocked (0x00441088, the same
 * steps, places in the scratchpad and fields), hand-written on the console. It walks a line through the
 * 4-unit cells of the world and gathers the cells it crosses in the scratchpad: each axis's crossings
 * at 0x70003000/3200/3400, merged into 8-byte entries from 0x70003800 up to the byte flags at
 * 0x70003FFC. It sets no bound on their count, as on the console: a line crossing more than about 254
 * cells (|dx| + |dy| + |dz| over about 1,000 units) writes past the scratchpad's 16 KB, where the
 * console's TLB maps nothing and the game would stop. Retail's lines are shorter; the port's teleports
 * and jumps make longer ones.
 *
 * The console's floats hold no NaN (they saturate), so retail never sends the query one; the port's
 * can, when an update divides by zero. The query's sphere test on a moby with a NaN gives a NaN whose
 * sign the host's CPU decides, so on some hosts such a moby would be in every line that crosses its
 * cell: it is left out, as rac1's collision leaves it out (rac1/host/collision.c, unbounded).
 */
#include "coll_line.h"

#include <math.h>
#include <stdint.h>

/* The entries from 0x70003800 to the flags at 0x70003FFC: 255, one the line's start; a margin of
 * three for the cells each axis's ends add. */
#define CELLS_HELD 248.0f
#define CELL 4.0f

/* The hit record's count: the query adds one at its start and stops at once while it is negative. */
#define LINE_COUNT 0x10u
#define MOBY_SIZE 0x100u
/* A moby's collision (0 for none: the query skips it) and the count of the last query that met it
 * (one equal to the query's own: already met, skipped). */
#define MOBY_COLLISION 0x98u
#define MOBY_LINE_COUNT 0xA0u

/* A point with a coordinate that is not finite. */
static int unbounded_point(const float* p) {
    return !isfinite(p[0]) || !isfinite(p[1]) || !isfinite(p[2]);
}

float openrac_coll_line_cells(int from, int to) {
    const float* a = (const float*)G((gaddr)from);
    const float* b = (const float*)G((gaddr)to);

    if (unbounded_point(a) || unbounded_point(b)) {
        return -1.0f;
    }

    const float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};

    return (fabsf(d[0]) + fabsf(d[1]) + fabsf(d[2])) / CELL;
}

int openrac_coll_line_fits(float cells) {
    return !(cells > CELLS_HELD);
}

int openrac_coll_line(openrac_coll_line_fn query, int from, int to, int flags, int moby, int x) {
    const float cells = openrac_coll_line_cells(from, to);

    /* An end that is not finite: a miss, as the query's (0, and the hit record left as it was). */
    if (cells < 0.0f) {
        return 0;
    }

    /* A line the scratchpad holds runs as it comes. */
    if (openrac_coll_line_fits(cells)) {
        return query(from, to, flags, moby, x);
    }

    GFRAME(cut, 16);
    const float* a = (const float*)G((gaddr)from);
    const float* b = (const float*)G((gaddr)to);
    float* end = (float*)G(cut);
    const float s = CELLS_HELD / cells;

    end[0] = a[0] + (b[0] - a[0]) * s;
    end[1] = a[1] + (b[1] - a[1]) * s;
    end[2] = a[2] + (b[2] - a[2]) * s;
    end[3] = b[3];

    return query(from, (int)cut, flags, moby, x);
}

void openrac_coll_line_skip_unbounded(gaddr first, gaddr end, gaddr hit) {
    const int32_t count = GREF(int32_t, hit + LINE_COUNT);

    /* No table (a level still loading), one outside the RAM, or a count that stops the query. */
    if (first == 0 || end <= first || end > openrac_guest_ram_size || (end - first) % MOBY_SIZE != 0
        || count < 0) {
        return;
    }

    /* Each moby of the table. */
    for (gaddr m = first; m < end; m += MOBY_SIZE) {
        const float* sphere = (const float*)G(m);

        /* Only a moby the query would test: one with collision. */
        if (GREF(uint32_t, m + MOBY_COLLISION) != 0
            && (unbounded_point(sphere) || !isfinite(sphere[3]))) {
            GREF(uint32_t, m + MOBY_LINE_COUNT) = (uint32_t)count + 1u;
        }
    }
}
