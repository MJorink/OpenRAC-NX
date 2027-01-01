/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Friends, clans, invitations, blocked players and the player's own record of whom they played with
 * on the online front end, from the launcher's snapshot (openrac/social.h). No server and no game
 * memory is read, so any game's binding can use it; what a server adds to a person (a ping, a seat)
 * is the binding's. The game's thread alone calls these. */
#ifndef OPENRAC_MP_FRONT_PEOPLE_H
#define OPENRAC_MP_FRONT_PEOPLE_H

#include "mpui/front/contract.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The key a state gives the player with the public key `key`, 0 for "". */
uint64_t openrac_front_person_key(const char* key);

/* Reads the launcher's snapshot again at most every `ms`, and lists the people. */
void openrac_front_fill_people(openrac_front_state* state, int ms);

/* How a command about people went. */
enum openrac_front_people_result {
    OPENRAC_FRONT_PEOPLE_NOT_MINE, /* another command */
    OPENRAC_FRONT_PEOPLE_DONE,
    OPENRAC_FRONT_PEOPLE_REFUSED,
    OPENRAC_FRONT_PEOPLE_BAD_CLAN_NAME,
    OPENRAC_FRONT_PEOPLE_FOLLOW /* `where` has the server and, after a space, the room to go to */
};

/* Carries out a command about friends, clans and invitations. `here` is where this player is, for an
 * invitation: the server and, after a space, the room's code; "" when in no room. */
enum openrac_front_people_result openrac_front_people_command(
    const openrac_front_command* command, const char* here, char where[270]
);

#ifdef __cplusplus
}
#endif

#endif /* OPENRAC_MP_FRONT_PEOPLE_H */
