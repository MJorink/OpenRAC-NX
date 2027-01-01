/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The pages of the title menu for a match with another computer: Multiplayer Game leads to a choice
 * between a match at this console, a room of one's own and the room of another player. Here is what
 * the player does on them and what follows from it; room_menu.c shows them with the game's own
 * parts and gives them the pad and the keyboard. The room itself is coop_room.c's, the same that
 * the port's menu shows (openrac/match_room.h). Game thread. */
#ifndef OPENRAC_RAC5_ROOM_PAGE_H
#define OPENRAC_RAC5_ROOM_PAGE_H

#include <stdint.h>

#include "openrac/match_room.h"
#include "room_code.h"

/* The buttons, as the front end has them. */
enum {
    RAC5_ROOM_UP = 0x10,
    RAC5_ROOM_RIGHT = 0x20,
    RAC5_ROOM_DOWN = 0x40,
    RAC5_ROOM_LEFT = 0x80,
    RAC5_ROOM_TRIANGLE = 0x1000,
    RAC5_ROOM_CROSS = 0x4000,
    RAC5_ROOM_SQUARE = 0x8000
};

enum rac5_room_page_kind {
    RAC5_ROOM_PAGE_NONE,    /* the title menu as the game has it */
    RAC5_ROOM_PAGE_CHOICE,  /* a list of enum rac5_room_row */
    RAC5_ROOM_PAGE_CODE,    /* the other player's code is entered */
    RAC5_ROOM_PAGE_OPENING, /* on the way to the server, over the page before */
    RAC5_ROOM_PAGE_STAGING, /* in the room */
    RAC5_ROOM_PAGE_STARTING /* the same page, while the port goes to the match */
};

enum rac5_room_row {
    RAC5_ROOM_ROW_OFFLINE,
    RAC5_ROOM_ROW_CREATE,
    RAC5_ROOM_ROW_JOIN,
    RAC5_ROOM_ROWS
};

/* What the game's message box says over a page. */
enum rac5_room_message {
    RAC5_ROOM_MESSAGE_NONE,
    RAC5_ROOM_MESSAGE_CLOSING, /* the last room still is; these three can be cancelled */
    RAC5_ROOM_MESSAGE_CREATING,
    RAC5_ROOM_MESSAGE_CONNECTING,
    RAC5_ROOM_MESSAGE_TROUBLE /* `reason`: why there is no room */
};

struct rac5_room_page {
    enum rac5_room_page_kind kind;
    enum rac5_room_page_kind before; /* the page under OPENING */
    enum rac5_room_message message;
    enum openrac_match_room_reason reason;
    int creating; /* the last room asked for was this player's own */
    int row;      /* the selected one of the choice */
    struct rac5_room_code code;
    struct openrac_match_room_view room;
};

/* What the player did since the last step. */
struct rac5_room_input {
    int multiplayer; /* the title menu is up, and Multiplayer Game is its selected row */
    int two;         /* the match for two has begun: the port presses the buttons */
    uint32_t pressed, held;
    const uint32_t* typed; /* as openrac_game_text_take gives it */
    int typed_count;
    const char* pasted; /* the letters of a code from the clipboard, "" for none */
};

/* For so many steps the staging room shows both players before the way to the match begins: a
 * second and a half. */
#define RAC5_ROOM_BOTH_STEPS 45

/* The page as it is now. */
const struct rac5_room_page* rac5_room_page(void);

/* A step of the title menu. Returns 1 when a page is up, and 0 when the title's own step runs. */
int rac5_room_page_step(const struct rac5_room_input* input);

/* The front end is left: no page is up in the next one. */
void rac5_room_page_close(void);

/* The player points at place `at` of the code. */
void rac5_room_page_point(int at);

/* --- What the pages need of the game (room_menu.c) --- */

/* The game's sounds of its menus, by their numbers (seen in game code: FRONTEND 0x019860). */
enum {
    RAC5_ROOM_SOUND_BACK = 0,
    RAC5_ROOM_SOUND_CONFIRM = 1,
    RAC5_ROOM_SOUND_OPEN = 6,
    RAC5_ROOM_SOUND_CLOSE = 7,
    RAC5_ROOM_SOUND_MOVE = 8,
    RAC5_ROOM_SOUND_CHANGE = 11
};

void rac5_room_sound(int sound);

/* A step of the choice's list with the buttons that went down: the selected row. */
int rac5_room_rows(int row, uint32_t pressed);

/* Shows the message box with the page's message, in every step that it is up. Returns 1 once the
 * player has answered it. */
int rac5_room_ask(const struct rac5_room_page* page);
void rac5_room_ask_no_more(void);

#endif
