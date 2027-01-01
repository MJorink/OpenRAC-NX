/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Up Your Arsenal's rooms past 8 players (mp_wide.c): the room's count and the settings object's
 * second half, for mp_net.c; the slots past 8 of the settings and results, for whoever shows them. */
#ifndef OPENRAC_RAC3_MP_WIDE_H
#define OPENRAC_RAC3_MP_WIDE_H

#include <stdint.h>

#include "openrac/guest.h"
#include "rac3_coll_line.h"

#define RAC3_WIDE_LIVE_SCORES 1

/* Returns the packed team colour for the room and the marker table, zero for an invalid index. */
uint32_t rac3_mp_team_ink(int team);

/* Discs without the complete set of table redirects retain eight slots. */
int rac3_mp_wide_available(void);
/* The most players of a room: 24, or 8 on a disc without the redirects. */
int rac3_mp_wide_limit(void);
/* Each overlay load invalidates the relocated tables, even a same-map reload. */
void rac3_mp_wide_program_reset(int overlay);
/* Borrow an imported class's program without loading a new match. */
void rac3_mp_wide_foreign_overlay(int overlay);

/* Nonzero if `size` bytes at `at` can be read: in the game's memory, or in the port's own, where
 * the slots past 8 are. */
static inline int rac3_mp_wide_readable(gaddr at, uint32_t size) {
    return (at != 0 && at <= GUEST_RAM_SIZE - size)
           || (at >= GUEST_STATICS && at - GUEST_STATICS <= GUEST_STATICS_SIZE - size);
}

/* Live hero in the active overlay, or zero for an empty slot. */
gaddr rac3_mp_wide_player(int slot);
/* Puts `hero` in a slot of the active overlay's players, for the length of one call of the game's. */
void rac3_mp_wide_set_player(int slot, gaddr hero);
/* Nonzero if local view `view` had the slot's hero in sight when the names were last drawn, in a
 * room wider than eight. */
int rac3_mp_wide_in_sight(int view, int slot);
/* The remote players' structs in the active overlay: slots 0-7, or slots 8 and up. */
gaddr rac3_mp_wide_remote_heroes(int past);
/* Nonzero if the net log is on. */
int rac3_mp_wide_log(void);
/* The room's active table width, at least eight. */
void rac3_mp_wide_set_slots(int slots);
/* Returns the room's count of players the tables hold. */
int rac3_mp_wide_slots(void);
/* A new session: the port's entries 8-23 cleared. */
void rac3_mp_wide_reset(void);
/* A match whose room is lost plays on offline (func_L39_005FBF18): keep the settings' slots 8
 * and up beside the game's copy before the teardown, then end the session keeping the local
 * players' tables and the room's width until another program than level 39 loads. */
void rac3_mp_wide_keep_settings(void);
void rac3_mp_wide_play_offline(void);
/* Nonzero while a match played on offline holds the room's width. */
int rac3_mp_wide_offline(void);
/* OBJECT_GAME_SETTINGS_WIDE: its size, a new one's empty slots, and where this console keeps it. */
uint32_t rac3_mp_wide_object_size(void);
/* The memory it takes, whatever the room. Past 16 players it is a little longer on the wire too. */
uint32_t rac3_mp_wide_object_storage(void);
/* The client whose console made an id, in a room of any size. */
uint32_t rac3_mp_wide_uid_creator(uint32_t uid);
/* The slot of the player the last push message was written for (channel 15). */
int rac3_mp_wide_push_slot(void);
/* Fills a new OBJECT_GAME_SETTINGS_WIDE's data with empty slots. */
void rac3_mp_wide_object_clear(gaddr data);
/* Sets where this console keeps OBJECT_GAME_SETTINGS_WIDE's data. */
void rac3_mp_wide_object(gaddr data);
/* Slot `slot`'s entry of the settings object's array at `offset` (+0x000 names, +0x0E0 clients,
 * ...), and of the results block's array at `offset` (+0x000 names, +0x120 teams, +0x140 kills and
 * deaths, +0x1B8 suicides, ...), wherever the port keeps it (0: no settings object). */
gaddr rac3_mp_wide_settings(uint32_t offset, int slot);
/* Returns slot `slot`'s entry of the results block's array at `offset`. */
gaddr rac3_mp_wide_results(uint32_t offset, int slot);
/* The game-mode struct of the program loaded now: its clock, scores and nodes (0: none). */
gaddr rac3_mp_wide_mode(void);
/* The game-mode struct's array at `offset`, slots first..first+count-1, copied into `bytes` (out)
 * or from it; the bytes copied (0: no such array in this program). */
int rac3_mp_wide_mode_copy(uint32_t offset, int first, int count, uint8_t* bytes, int out);

/* Settings slot `slot`'s hero struct and NetPlayer, whether in the game's own table or the port's
 * (0: none): for the test-only probe (mp_probe.c), which reads and never writes through them. */
gaddr rac3_mp_wide_hero(int slot);
gaddr rac3_mp_wide_net_player(int slot);

/* The directions the players' shadows are cast along, one vector of four floats a slot, where a room
 * wider than eight keeps them all (hero_shadow_update_mp's, func_L39_0063F0C8), and in `slots` how
 * many. NULL in a room of eight, whose directions stay in the game's own table. */
const float* rac3_mp_wide_shadow_directions(int* slots);

/* A player's place to spawn (the wrap of each map's func_L39_00671448, `game`): the game stands a
 * team's players in one line, which past 8 runs off the land. Slots 8-23 take the places of 0-7 in
 * rows before and behind it, where `line` (the map's coll_line) finds ground at that height. */
void rac3_mp_wide_spawn(
    gaddr hero,
    gaddr position,
    gaddr rotation,
    int initial,
    void (*game)(gaddr, gaddr, gaddr, int),
    rac3_coll_line_fn line
);

/* The end of a match, in a room of more than 8: the results for slots 8 and up (the wrap of each
 * map's end routine runs it after the game's, `profile_reset` the game's own profile reset), and
 * the bytes of slots 8 and up of the channel 5 end message's arrays (packed by the host, unpacked by
 * the others before the message itself; returns the bytes, 0 when the room has 8). */
void rac3_mp_wide_end_results(int reason, int (*profile_reset)(int));
/* Packs slots 8 and up of the end message's arrays into `out`; returns the bytes, 0 for none. */
int rac3_mp_wide_end_pack(uint8_t* out, int capacity);
/* Unpacks what rac3_mp_wide_end_pack packed, before the game reads the end message itself. */
void rac3_mp_wide_end_unpack(const uint8_t* in, int length);

#endif /* OPENRAC_RAC3_MP_WIDE_H */
