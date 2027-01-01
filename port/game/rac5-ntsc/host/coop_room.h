/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The room of a match with another computer, as the port's menu opens it at the main menu
 * (openrac/match_room.h): the way to the server and to the other player, up to where coop.c takes
 * over. Game thread. */
#ifndef OPENRAC_RAC5_COOP_ROOM_H
#define OPENRAC_RAC5_COOP_ROOM_H

#include "openrac/coop_link_party.h"

/* What this game asks a server for. `code` NULL opens a party. */
struct coop_party rac5_coop_party(const char* server, const char* code);

/* Once a vertical blank, as the game reads its pads. */
void rac5_coop_room_tick(void);

#endif
