/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Remote players play what they sent at the pace of their connection (openrac/net_timeline.h). Up
 * Your Arsenal and Deadlocked queue and play movement packets alike; only their players' fields lie
 * elsewhere, and struct openrac_net_layout says where. */
#ifndef OPENRAC_NET_PLAYBACK_H
#define OPENRAC_NET_PLAYBACK_H

#include <stddef.h>
#include <stdint.h>

#include "openrac/guest.h"
#include "openrac/net_state.h"

/* Offsets in a player, and in its net player for `queue`. */
struct openrac_net_layout {
    gaddr slot, net, vehicle;
    gaddr place, angles;

    /* The state change that waits for its packet: channel 0's message, kept in the player. */
    gaddr change_state, change_packet, change_tick, change_place, change_angles;

    /* The left stick as the player's update sees it: two floats, raw, its length twice, and for how
     * many ticks it was held or at rest. */
    gaddr stick, stick_held, stick_rest, stick_length, stick_raw;

    /* The newest packet's place, this console's place at the same tick, that tick's packet and the
     * last state that was sent. */
    gaddr sent_place, played_place, played_angles, played_packet, sent_state;
    gaddr correcting; /* ticks left of moving it there, */
    gaddr error;      /* the way it is off, */
    gaddr correction; /* and what is added to its move in a tick */

    /* What a local player's next packet is made of: eight packed angles in a ring, the left stick's
     * two bytes a tick, the buttons' bits, the ticks since the match began, the frames before the
     * first player sends (5), and the packet's number. */
    gaddr looks, look_next, look_count, seat, sticks, changes, buttons, button_bits, ticks, warm_up,
        next_number;

    gaddr queue; /* the queue's state, after its 16 entries */

    gaddr (*player)(int slot); /* the loaded map's player of a slot, or 0 */
    /* Sends the first ticks of a movement packet to everyone who can use them. A `spare` one only
     * makes them come sooner, and a busy line does without. Returns whether it went out. */
    int (*send_part)(const uint8_t* packet, size_t length, int spare);
};

/* The game's layout. Call before anything else here. */
void openrac_net_playback_layout(const struct openrac_net_layout* layout);

/* Runs one frame of the remote player `player`: `game` is the player's update and `apply_pad` the
 * game's own reading of the last report into the player's stand-in pad. */
void openrac_net_playback_update(gaddr player, void (*game)(gaddr), void (*apply_pad)(gaddr));

/* Around the game's reading of a report in that update, which is just before the player moves. */
void openrac_net_playback_pad(gaddr player, void (*game)(gaddr));

/* Around the update of the local player `player`, which sends its movement. `removed` is the input
 * delay in ticks the game would have, or 0 when it still has it. */
void openrac_net_playback_own_begin(gaddr player, int removed);
void openrac_net_playback_own_end(void);

/* A movement packet of the local player goes out: gives it the place that fits its input. */
void openrac_net_playback_own_send(uint8_t* packet, size_t length);

/* Around the game's handling of a movement packet from `client`: joins it to its first part. */
void openrac_net_playback_receive(int client, uint8_t* packet, size_t length);
void openrac_net_playback_received(void);

/* For the log: ticks held, passed over, stood and players put back. Returns the delay in ticks. */
#define OPENRAC_NET_PLAYBACK_COUNTS 4
unsigned openrac_net_playback_counts(int slot, unsigned counts[OPENRAC_NET_PLAYBACK_COUNTS]);

#endif
