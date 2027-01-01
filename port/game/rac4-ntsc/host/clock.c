/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's kernel clock and its alarms. On the disc both are EE timer 0: a counter of
 * 147,456,000 ticks a second with an interrupt at each overflow, and a list of alarms the same
 * interrupt goes through. The port has no such timer: the clock is the host's, and an alarm's
 * handler runs when it is set, as in Up Your Arsenal (rac3-pal/mp/mp_netobj.c and host/mp_dme.c). */
#include <stdint.h>

#include "coop.h"
#include "openrac/guest.h"
#include "openrac/net_frame.h"

/* 0x24000: the ticks in a millisecond, which every caller divides by. */
#define TICKS_PER_MS 147456u

/* An alarm this far off or further is a time-out of a wait, not a step of the game's work. */
#define TIME_OUT_TICKS (1000ull * TICKS_PER_MS)

long long func_0012E370(void);
int func_0012EAA8(unsigned long long ticks, int handler, int argument);
int func_0012E978(unsigned long long ticks, gaddr handler, gaddr argument);
int func_0012EB98(int alarm);

/* 0x0012E370: the time in ticks. The USB keyboard's repeat (0x00159C30) and the online waits read it.
 * It starts at the first call, a millisecond in, so 0 is never a time. */
long long func_0012E370(void) {
    static int64_t start;

    /* The same on every computer of a campaign online. */
    if (rac4_coop_on()) {
        return (long long)((uint64_t)rac4_coop_ms() * TICKS_PER_MS);
    }

    const int64_t now = openrac_net_ns();

    if (start == 0) {
        start = now - 1000000;
    }

    return (long long)((uint64_t)((now - start) / 1000) * TICKS_PER_MS / 1000u);
}

/* 0x0012EAA8, from an interrupt: calls handler(alarm, 0, 0, argument) once `ticks` are past, and
 * returns the alarm's number, or the library's error without a handler. The handler runs at once:
 * the vertical blank's alarm (0x001618B0) counts to 0 by setting the next one, and the online play's
 * end (0x00161AE8) waits in a loop for that. A time-out never comes, for no wait of the port's
 * outlasts one: the only long alarm is that of the disc check's connection (0x004F3ED8), which
 * would otherwise be over before it began. */
int func_0012EAA8(unsigned long long ticks, int handler, int argument) {
    static int32_t last;

    if (handler == 0) {
        return (int)0x80000016u;
    }

    last = (last & 0x3FFFFFFF) + 1;

    const int32_t alarm = last;

    if (ticks < TIME_OUT_TICKS) {
        GFN(int (*)(int, int, int, int), (gaddr)handler)(alarm, 0, 0, argument);
    }

    return alarm;
}

/* 0x0012E978: the same from a thread. A delay (0x00127A08) waits for the semaphore its handler signals. */
int func_0012E978(unsigned long long ticks, gaddr handler, gaddr argument) {
    return func_0012EAA8(ticks, (int)handler, (int)argument);
}

/* 0x0012EB98: takes an alarm back. None is ever pending. The library reads its record at the
 * number's upper bits, which are not an address here. */
int func_0012EB98(int alarm) {
    (void)alarm;
    return 0;
}
