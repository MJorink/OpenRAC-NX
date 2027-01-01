/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The code of another player's room as this player enters it in the game's menu (room_page.h): six
 * places, each empty or with one of the letters that codes are made of, and the place he is at. A
 * controller turns the letter there; a keyboard types letters one after the other. */
#ifndef OPENRAC_RAC5_ROOM_CODE_H
#define OPENRAC_RAC5_ROOM_CODE_H

#include <stdint.h>

#include "openrac/match_room.h"

#define RAC5_ROOM_PLACES OPENRAC_MATCH_ROOM_CODE

struct rac5_room_code {
    char letters[RAC5_ROOM_PLACES + 1]; /* 0 for an empty place; the last one ends a whole code */
    int at;                             /* the place, from 0 */
};

/* All places empty, and the player at the first. */
void rac5_room_code_clear(struct rac5_room_code* code);

/* The letter `steps` after `letter`, round from the last to the first. After an empty place comes
 * the first letter, and before it the last. */
char rac5_room_code_near(char letter, int steps);

/* Puts the letter `steps` after the one at the place. */
void rac5_room_code_turn(struct rac5_room_code* code, int steps);

/* Goes `steps` places on. Returns 0 where there is none. */
int rac5_room_code_move(struct rac5_room_code* code, int steps);

/* Goes to the first empty place. Returns 0 when there is none: the code is whole. */
int rac5_room_code_to_empty(struct rac5_room_code* code);

/* Puts a typed letter, small or capital, and goes on. Returns 0 for one that no code has. */
int rac5_room_code_type(struct rac5_room_code* code, uint32_t letter);

/* Empties the place, or the one before when it is empty already. */
void rac5_room_code_erase(struct rac5_room_code* code);

/* Puts `text`, letters of a code, from the first place on. */
void rac5_room_code_put(struct rac5_room_code* code, const char* text);

int rac5_room_code_whole(const struct rac5_room_code* code);

#endif
