/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What carries the campaign online between its players (coop.c): the room of an OpenRAC server, or for a
 * test two programs of one machine (coop_link_test.c). Game thread only. */
#ifndef OPENRAC_RAC4_COOP_LINK_H
#define OPENRAC_RAC4_COOP_LINK_H

#include <stddef.h>
#include <stdint.h>

/* The server's three kinds of game message for a campaign (Server, docs/deadlocked.md). */
enum coop_channel {
    COOP_INPUT = 40,   /* may be lost, late or twice; to everyone */
    COOP_CONTROL = 41, /* arrives, in order */
    COOP_STATE = 42    /* arrives in order, but what is over the server's share is dropped */
};

#define COOP_CONTROL_MOST 1024
#define COOP_STATE_MOST 4096
/* To every other player. */
#define COOP_ALL (-1)

struct coop_link {
    /* Returns 0 when it could not be handed over. */
    int (*send)(int to, int channel, const uint8_t* bytes, size_t size);
    /* The next message that is here: its size, with the sender's seat and the channel; 0 for none. */
    size_t (*receive)(int* from, int* channel, uint8_t bytes[COOP_STATE_MOST]);
    /* Waits until something is here, `ms` at the most. */
    void (*wait)(int ms);
    /* The seats whose players are linked, a bit each, this one's with them. */
    unsigned (*here)(void);
    /* Those who still have their seat: the ones here, and who may come back to his. */
    unsigned (*seated)(void);
    /* A load begins, so this player will not answer for a while; 0: it is over. */
    void (*loads)(int on);
};

/* The room as the campaign's link (coop_online.c); NULL in no such room. */
const struct coop_link* coop_link_room(void);

/* TEST ONLY: the players are programs of this machine. OPENRAC_RAC4_COOP names the port, the seat and the
 * number of seats; `lost` percent of the input packets are dropped, and all wait `ms` longer. */
const struct coop_link* coop_link_test(int port, int seat, int seats, int ms, int lost);

#endif
