/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The texts of the pages for a match with another computer (room_page.h). The PS2 disc kept those
 * of the PSP game's online play in its languages, and the pages say things with them; a few that it
 * lacks are the port's own. (PAL's disc has none of them in Polish and Croatian:
 * ../../rac5-pal/host/missing_texts.c.) */
#ifndef OPENRAC_RAC5_ROOM_TEXTS_H
#define OPENRAC_RAC5_ROOM_TEXTS_H

#include <rac5_version.h>
#include <stddef.h>

#include "openrac/match_room.h"

/* The disc's, by the USA release's numbers (seen in game code: FRONTEND 0x01F778 looks them up).
 * Those of a button begin with its picture. */
enum {
    RAC5_TEXT_BACK = RAC5_TEXT(0x1CA),
    RAC5_TEXT_CANCEL = RAC5_TEXT(0x218),
    RAC5_TEXT_OK = RAC5_TEXT(0x21A),
    RAC5_TEXT_SELECT = RAC5_TEXT(0x223),
    RAC5_TEXT_MULTIPLAYER = RAC5_TEXT(0x256),
    RAC5_TEXT_PLAYER_1 = RAC5_TEXT(0x260),
    RAC5_TEXT_PLAYER_2 = RAC5_TEXT(0x261),
    RAC5_TEXT_HAS_LEFT = RAC5_TEXT(0x6C6), /* with %s for his name */
    RAC5_TEXT_PASSWORD = RAC5_TEXT(0x6DF),
    RAC5_TEXT_JOIN_GAME = RAC5_TEXT(0x6F1),
    RAC5_TEXT_CREATE_GAME = RAC5_TEXT(0x6F2),
    RAC5_TEXT_DISCONNECTING = RAC5_TEXT(0x6FA),
    RAC5_TEXT_CREATING = RAC5_TEXT(0x715),
    RAC5_TEXT_CONNECTING = RAC5_TEXT(0x716),
    RAC5_TEXT_STAGING_ROOM = RAC5_TEXT(0x719),
    RAC5_TEXT_DELETE = RAC5_TEXT(0x71A),
    RAC5_TEXT_JOIN = RAC5_TEXT(0x71E),
    RAC5_TEXT_LINE_LOST = RAC5_TEXT(0x730),
    RAC5_TEXT_NO_SERVER = RAC5_TEXT(0x731),
    RAC5_TEXT_GAME_FULL = RAC5_TEXT(0x734),
    RAC5_TEXT_NOT_CREATED = RAC5_TEXT(0x735),
    RAC5_TEXT_NOT_FOUND = RAC5_TEXT(0x740),
    RAC5_TEXT_ENTER_PASSWORD = RAC5_TEXT(0x77D),
    RAC5_TEXT_READY = RAC5_TEXT(0x9D3),
    RAC5_TEXT_WAITING = RAC5_TEXT(0x9D5),
    RAC5_TEXT_NOT_JOINED = RAC5_TEXT(0x9DC),
    RAC5_TEXT_OFFLINE = RAC5_TEXT(0x9F8)
};

/* The port's. */
enum rac5_room_own_text {
    RAC5_ROOM_OWN_NONE,
    RAC5_ROOM_OWN_GIVE_CODE, /* what to do with the code */
    RAC5_ROOM_OWN_YOU,       /* whose place it is */
    RAC5_ROOM_OWN_UNLIKE,
    RAC5_ROOM_OWN_MODS,
    RAC5_ROOM_OWN_TEXTS
};

/* The languages, in the order of the discs' tables of texts: the USA release has the first five. */
#define RAC5_ROOM_LANGUAGES 13

/* Writes `text`, UTF-8, in the disc's letters: a byte each, or two in PAL's second alphabet. */
void rac5_room_letters(const char* text, char* out, size_t size);

/* Writes a text of the port's in the disc's letters. `language` out of the range is English. */
void rac5_room_own_text(enum rac5_room_own_text text, int language, char* out, size_t size);

/* Why there is no room: the number of the disc's text, or 0 and the port's one in `*own`.
 * `creating`: the room was to be this player's. */
int rac5_room_reason_text(
    enum openrac_match_room_reason reason, int creating, enum rac5_room_own_text* own
);

#endif
