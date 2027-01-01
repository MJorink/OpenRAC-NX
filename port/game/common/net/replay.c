/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The frames a broken connection may lose (openrac/net_state.h). */
#include <stdlib.h>
#include <string.h>

#include "openrac/net_state.h"

#define NOT_SENT UINT32_MAX /* Written while the link was down: after all that were sent. */
#define FRAME_KIND 5        /* After the packet id and the target. */
/* The relay kinds with a message inside, the second with DME's flags before it, and its class. */
#define KIND_MESSAGE 1
#define KIND_TYPED 10
#define CLASS_GAME 2

void openrac_net_replay_reset(struct openrac_net_replay* t) {
    t->sent = t->received = 0;
    openrac_net_replay_forget(t);
}

void openrac_net_replay_forget(struct openrac_net_replay* t) {
    t->count = 0;
    t->used = 0;
}

/* Whether a frame matters after a while. */
static int lasting(const struct openrac_net_replay* t, const uint8_t* frame, size_t length) {
    if (length <= FRAME_KIND) {
        return 1;
    }

    const int kind = frame[FRAME_KIND];
    const size_t at = FRAME_KIND + (kind == KIND_TYPED ? 2 : 1);

    return (kind != KIND_TYPED && kind != KIND_MESSAGE) || length < at + 2
           || frame[at] != CLASS_GAME || frame[at + 1] >= 32
           || !(t->momentary >> frame[at + 1] & 1);
}

/* Forgets the `n` oldest frames. */
static void forget_oldest(struct openrac_net_replay* t, unsigned n) {
    size_t bytes = 0;

    for (unsigned i = 0; i < n; i++) {
        bytes += t->frame[i].length;
    }

    t->count -= n;
    t->used -= bytes;
    memmove(t->frame, t->frame + n, t->count * sizeof *t->frame);
    memmove(t->bytes, t->bytes + bytes, t->used);
}

void openrac_net_replay_sent(
    struct openrac_net_replay* t, const uint8_t* frame, size_t length, int lost
) {
    t->sent += !lost;

    if (!lasting(t, frame, length) || length > OPENRAC_NET_REPLAY_BYTES / 4) {
        return;
    }

    /* A quarter goes at once, so that a full log is not moved for every frame. */
    while (t->count == OPENRAC_NET_REPLAYS || t->used + length > OPENRAC_NET_REPLAY_BYTES) {
        forget_oldest(t, (t->count + 3) / 4);
    }

    t->frame[t->count].number = lost ? NOT_SENT : t->sent;
    t->frame[t->count++].length = (uint32_t)length;
    memcpy(t->bytes + t->used, frame, length);
    t->used += length;
}

void openrac_net_replay_resend(
    struct openrac_net_replay* t,
    uint32_t count,
    void (*send)(void* user, const uint8_t* frame, size_t length),
    void* user
) {
    unsigned first = 0;

    while (first < t->count && t->frame[first].number <= count) {
        first++;
    }

    forget_oldest(t, first);

    /* Sending notes each frame anew, with its new number. */
    struct openrac_net_replay* again = malloc(sizeof *again);

    if (!again) {
        return;
    }

    memcpy(again, t, sizeof *again);
    openrac_net_replay_forget(t);
    t->sent = count;

    size_t at = 0;

    for (unsigned i = 0; i < again->count; i++) {
        send(user, again->bytes + at, again->frame[i].length);
        at += again->frame[i].length;
    }

    free(again);
}
