/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * The points of a moby's collision mesh, turned into the world for CollLine (func_002761F8) and
 * CollSphere (func_00277258): a tenth of the Switch's game thread in Aranos' heavy stretches.
 * rac2-decomp's C asks here for that loop (games/rac2/decomp-patches, hostgen.json
 * "host_functions"); openrac/ps2points.h computes it, the same bits, three lanes at a time.
 */
#include <string.h>

#include "game_protos.h"
#include "openrac/guest.h"
#include "openrac/ps2points.h"

/* The mesh's bytes come in pairs of points; the queries' loops run at least once. */
#define PAIR_BYTES 16

/* Writes the points at `points` (`bytes` of them, 8 bytes each), turned by the three rows, with
 * their outcodes against lo..hi, to `out` (the scratchpad). */
void game_openrac_rac2_turn_points(gaddr out, gaddr points, int bytes, gaddr row0, gaddr row1, gaddr row2,
                                   gaddr lo, gaddr hi) {
    const int pairs = bytes > PAIR_BYTES ? (bytes + PAIR_BYTES - 1) / PAIR_BYTES : 1;
    float rows[3][3], low[3], high[3];
    memcpy(rows[0], G(row0), sizeof rows[0]);
    memcpy(rows[1], G(row1), sizeof rows[1]);
    memcpy(rows[2], G(row2), sizeof rows[2]);
    memcpy(low, G(lo), sizeof low);
    memcpy(high, G(hi), sizeof high);
    openrac_ps2_turn_points((openrac_ps2_turned*)G(out), (const openrac_ps2_point*)G(points), 2 * pairs,
                            (const float(*)[3])rows, low, high);
}
