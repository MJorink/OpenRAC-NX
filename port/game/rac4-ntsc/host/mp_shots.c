/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * When a player's buttons, shots and vehicles count in an online match.
 *
 * The disc keeps five ticks of a local pad back (two with three or more players) and stamps each
 * shot that much ahead, so that the other consoles have the message when it is due. Here the
 * player's own hero has the pad at once and his own weapon fires at the press. The message keeps
 * the stamp it had, so on the others the shot still comes with the body that fires it. Up Your
 * Arsenal's are the same (rac3-pal/host/mp_fixes.c). */
#include "mp_net.h"
#include "openrac/game_host.h"
#include "rac4_game.h"

#define PAD_LEAD 0x568u /* the ticks the pad's samples are kept back */

/* A queue of shots: 32 of 0x50 bytes. */
#define QUEUE_EVENTS 0x30u
#define EVENT_BYTES 0x50u
#define EVENT_SLOT 2u /* 0xFF: free */
#define EVENT_TIME 4u
#define EVENTS 32

#define LOCALS 4
#define EARLY_MS 50     /* before its stamp, as the shooter's body is seen that much sooner too */
#define MOST_AHEAD 1000 /* a stamp later than this is not one */

void func_L00_006066F0__game(gaddr pad, int ticks);
int func_00548620__game(
    gaddr queue,
    int kind,
    gaddr pad,
    int local,
    int time,
    int source,
    int item,
    int slot,
    gaddr moby,
    gaddr data
);

/* The leads the game asked for, newest first: a pad's next match replaces its last. */
static struct {
    gaddr pad;
    int ticks;
} leads[LOCALS];

void func_L00_006066F0(gaddr pad, int ticks) {
    int at = 0;

    while (at < LOCALS - 1 && leads[at].pad != pad) {
        at++;
    }

    for (; at > 0; at--) {
        leads[at] = leads[at - 1];
    }

    leads[0].pad = pad;
    leads[0].ticks = ticks;
    func_L00_006066F0__game(pad, 0);
}

int rac4_mp_pad_lead(gaddr pad) {
    for (int i = 0; i < LOCALS; i++) {
        if (pad != 0 && leads[i].pad == pad) {
            return leads[i].ticks;
        }
    }

    return 0;
}

static uint32_t taken(gaddr queue) {
    uint32_t bits = 0;

    for (int i = 0; i < EVENTS; i++) {
        const gaddr event = queue + QUEUE_EVENTS + i * EVENT_BYTES;

        bits |= (uint32_t)(GREF(uint8_t, event + EVENT_SLOT) != 0xFF) << i;
    }

    return bits;
}

int func_00548620(
    gaddr queue,
    int kind,
    gaddr pad,
    int local,
    int time,
    int source,
    int item,
    int slot,
    gaddr moby,
    gaddr data
) {
    const int32_t now = GREF(int32_t, NET_TIME);

    if (!local) {
        if (data != 0) {
            time = time == -1 || (int64_t)time - now > MOST_AHEAD ? now : time - EARLY_MS;
            rac4_mp_fairplay_shot(source, kind, item, time);
        }

        return func_00548620__game(queue, kind, pad, local, time, source, item, slot, moby, data);
    }

    const int lead = time == -1 && GREF(int32_t, NET_ALONE) == 0 ? rac4_mp_pad_lead(pad) : 0;

    if (lead <= 0 || GREF(int32_t, pad + PAD_LEAD) != 0) {
        return func_00548620__game(queue, kind, pad, local, time, source, item, slot, moby, data);
    }

    const uint32_t before = taken(queue);
    GREF(int32_t, pad + PAD_LEAD) = lead;
    const int in =
        func_00548620__game(queue, kind, pad, local, time, source, item, slot, moby, data);
    GREF(int32_t, pad + PAD_LEAD) = 0;
    const uint32_t fresh = taken(queue) & ~before;

    for (int i = 0; i < EVENTS; i++) {
        const gaddr event = queue + QUEUE_EVENTS + i * EVENT_BYTES;

        if ((fresh >> i & 1) && GREF(int32_t, event + EVENT_TIME) > now) {
            GREF(int32_t, event + EVENT_TIME) = now;
        }
    }

    return in;
}

/* ---- Vehicles ----
 * The console that drives a vehicle tells the others when it leaves the path they guess for it, and
 * not again within 67 ms. Here it is 34, so a turn shows two frames sooner. One on its path sends
 * nothing, as before. */
#define VEHICLE_SENT 0x2C0u
#define VEHICLE_WAIT_MS 67
#define VEHICLE_SOONER_MS 33

void func_L00_006F3BC8__game(gaddr vehicle, int now);

void func_L00_006F3BC8(gaddr vehicle, int now) {
    const int32_t before = GREF(int32_t, vehicle + VEHICLE_SENT);

    if (GREF(int32_t, NET_ALONE) != 0 || (int64_t)now - before >= VEHICLE_WAIT_MS) {
        func_L00_006F3BC8__game(vehicle, now);
        return;
    }

    const int32_t sooner = (int32_t)((uint32_t)before - VEHICLE_SOONER_MS);

    GREF(int32_t, vehicle + VEHICLE_SENT) = sooner;
    func_L00_006F3BC8__game(vehicle, now);

    if (GREF(int32_t, vehicle + VEHICLE_SENT) == sooner) {
        GREF(int32_t, vehicle + VEHICLE_SENT) = before;
    }
}
