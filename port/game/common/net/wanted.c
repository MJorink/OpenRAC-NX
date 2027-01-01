/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Whose movement is wanted at the full rate (openrac/net_state.h). The others come 15 times a second
 * and whole, so nothing of theirs is lost: they only are a little later here. */
#include <math.h>

#include "openrac/net_state.h"

#define URGENT_MS 2000 /* So long a reason counts after it is gone. */
#define SEEN 0.5f      /* A player in view counts as this much nearer, */
#define HELD 0.7f      /* and so does one who is wanted already, so that two do not take turns. */

uint32_t openrac_net_wanted_update(
    struct openrac_net_wanted* w,
    const struct openrac_net_interest* seats,
    int count,
    int players,
    int64_t now
) {
    uint32_t there = 0, mask = 0;
    int taken = 0;

    count = count < OPENRAC_NET_PLAYERS ? count : OPENRAC_NET_PLAYERS;

    for (int i = 0; i < count; i++) {
        if (!seats[i].there) {
            continue;
        }

        there |= 1u << i;

        if (seats[i].urgent || !(w->there >> i & 1)) {
            w->urgent_until[i] = now + URGENT_MS;
        }

        /* A reason is never left out, however many there are. */
        if (now < w->urgent_until[i]) {
            mask |= 1u << i;
            taken++;
        }
    }

    w->there = there;

    if (players <= OPENRAC_NET_WANTED) {
        return w->mask = UINT32_MAX;
    }

    for (; taken < OPENRAC_NET_WANTED; taken++) {
        int best = -1;
        float least = 0;

        for (int i = 0; i < count; i++) {
            if (!(there & ~mask & 1u << i)) {
                continue;
            }

            /* A place that is no number is far away. */
            const float far = isfinite(seats[i].distance) ? seats[i].distance : 1e30f;

            const float score =
                far * (seats[i].seen ? SEEN : 1.0f) * (w->mask >> i & 1 ? HELD : 1.0f);

            if (best < 0 || score < least) {
                best = i;
                least = score;
            }
        }

        if (best < 0) {
            break;
        }

        mask |= 1u << best;
    }

    return w->mask = mask;
}
