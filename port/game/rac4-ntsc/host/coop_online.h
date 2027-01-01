/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The campaign's room of this game (coop_room.h) on its one client (mp_net.h): it carries the room's
 * messages, begins the game that the room starts, and takes the player back into the room after it.
 * Game thread only. */
#ifndef OPENRAC_RAC4_COOP_ONLINE_H
#define OPENRAC_RAC4_COOP_ONLINE_H

#include "coop_link.h"
#include "coop_room.h"

/* Before a server is opened (rac4_mp_open). */
void rac4_coop_online_open(void);
/* Each frame of the multiplayer menus, whether the port's screens are open or not. */
void rac4_coop_online_tick(void);

struct coop_room* rac4_coop_room(void);
/* What the others see the player of `seat` called, UTF-8, "" for a free seat. It stands until the next
 * call for the same seat. */
const char* rac4_coop_name(int seat);
/* Leaves the room, or gives up the one that is asked for. */
void rac4_coop_room_leave(void);

/* Why a room was not entered or is gone, once. */
enum rac4_coop_trouble {
    RAC4_COOP_FINE,
    RAC4_COOP_REFUSED, /* `reason`: enum openrac_net_error */
    RAC4_COOP_KICKED,
    RAC4_COOP_NO_START, /* the game could not begin */
    RAC4_COOP_LINK_OVER,
    RAC4_COOP_UNLIKE, /* the games went different ways */
    RAC4_COOP_CARD_ERROR
};

enum rac4_coop_trouble rac4_coop_take_trouble(int* reason);

/* Whether a campaign has just ended, once: its room's screen comes up again. */
int rac4_coop_take_return(void);

/* The room as the campaign's link; NULL in no such room. */
const struct coop_link* coop_link_room(void);

#endif
