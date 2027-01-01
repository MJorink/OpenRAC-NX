/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Joining a match that already runs. The host opens its match, lets the newcomer in through the
 * game's own join handler and later sends it the match as it stands. The newcomer loads the map like
 * at any start, asks for the match and puts it into its own game (mp_world.h).
 *
 * See docs/MP_PROTOCOL.md, "Late joins". */
#ifndef OPENRAC_RAC3_MP_LATE_H
#define OPENRAC_RAC3_MP_LATE_H

#include <stddef.h>
#include <stdint.h>

#include "mp_net_internal.h"

/* A RELAY_WORLD message: u32 request number, u8 part, u8 parts, then at most this much in all. */
#define MP_LATE_HEADER 6
#define MP_LATE_PART 1024

/* Time the first loaded console gives the room and the interval between reports. */
enum {
    kMapWaitMs = 10000,
    kMapRetryMs = 1000
};

/* The camera lead in milliseconds and slot states (seen in game code: level_main_loop_mp). */
enum {
    kMapReleaseLeadMs = 550,
    kMapLoading = 7,
    kMapInGame = 8
};

/* The source of the map release. Mixed rooms use the original settings. */
typedef enum {
    kDiscStart,
    kAwaitStart,
    kHostStart
} MapRelease;

/* Returns whether every console in the match understands a partial start. */
int mp_late_supports_start(void);

/* Takes a load report or the elected host's starting list after relay validation. */
void mp_late_start_message(member* sender, int kind, const uint8_t* bytes, size_t length);

/* Reports local seats and lets the host start after the server vote. The client mask `attached`
 * tells it which remote players need no replay.
 * Returns the release to use on this poll. The steady time `now` is in milliseconds. */
MapRelease mp_late_start(uint32_t attached, int local_ready, int checked, int64_t now);

/* Records a terminal error before play. Returns zero when the normal room handling applies.
 * `reason` is a string literal for the log. `explained` means a server notice is queued. */
int mp_late_abort(const char* reason, int explained);

/* Checks the local start at a map frame boundary, using steady time in milliseconds. */
void mp_late_check_start(int64_t now);

/* Leaves a failed start once the map or staging screen has finished its update. */
void mp_late_leave(void);

/* Returns whether this console hosts a running match that takes new players now. */
int mp_late_open(void);

/* Prepares the game to take the join request `message` (class and channel first) of client `client`
 * into the running match, and picks the player's team in it. Returns 0 when there is no room.
 * After 1 the caller hands the request to the game and then calls mp_late_end. */
int mp_late_begin(uint8_t* message, size_t length, int client);

/* Puts back what mp_late_begin changed. The settings call it before they are sent, so nobody sees
 * the changed values. Does nothing a second time. */
void mp_late_end(void);

/* Returns whether member `m` of settings slot `slot`, whose hero is not here, is still loading a
 * match that runs. */
int mp_late_loading(int slot, const member* m);

/* Starts both players of late member `m` at zero once all its heroes have arrived. */
void mp_late_arrived(member* m);

/* Takes the first settings of a room. With `started` this console joins a running match. */
void mp_late_settings(int started);

/* Returns 1 while this console has joined a running match and is still in the menus, where the
 * match's own messages have no handler. */
int mp_late_outside(void);

/* Returns whether this console joined late and does not have the match yet. */
int mp_late_waiting(void);

/* Asks for the match, and puts it into the game once it is here. Runs once a network update. */
void mp_late_frame(void);

/* The host's side: answers request `number` (LE u32) of session `from` with the match. */
void mp_late_request(int32_t from, const uint8_t* number);

/* Takes one part of the match and applies the world and scores when all parts arrive. */
void mp_late_receive(const uint8_t* part, size_t length);

/* Clears the world at a match boundary and the starting list on return to staging. */
void mp_late_reset(void);

#endif /* OPENRAC_RAC3_MP_LATE_H */
