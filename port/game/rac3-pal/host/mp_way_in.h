/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The way into online play. The disc asks there for a profile of its own, with a name and a
 * password (its PROFILES screen). The front end covers that screen, asks for the player's one
 * profile (../../common/lib/mp_account.h) and presses the screen's buttons itself. */
#ifndef OPENRAC_RAC3_MP_WAY_IN_H
#define OPENRAC_RAC3_MP_WAY_IN_H

#include "openrac/guest.h"

#ifdef OPENRAC_PROFILE_CHECK
/* Whether the walk needs Cross on the network list after logout. */
int rac3_walk_network(void);
#endif

/* Whether a script or a bot goes in with a profile of its own. */
int rac3_way_in_scripted(void);

/* Returns the event the PROFILES screen `screen` gets in place of `event`, once an update. */
int rac3_way_in_event(gaddr screen, int event);

/* Whether the front end hides the PROFILES screen now. Ask once a frame. */
int rac3_way_in_covers(void);

/* The player is in the online menus. */
void rac3_way_in_arrived(void);

/* The player leaves the online menus to come back at once as somebody else. */
void rac3_way_in_again(void);

/* Returns the text id of the expected confirmation or zero for none. */
int rac3_way_in_question(void);

/* Records whether the list consumed an event during card checks. */
void rac3_way_in_updated(int used);

/* The disc's own profile, which holds the character and the settings: makes one in the first place
 * of the table when none is in use. */
void rac3_way_in_make_record(void);

#endif
