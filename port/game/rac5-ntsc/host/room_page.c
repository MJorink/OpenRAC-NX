/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See room_page.h. */
#include "room_page.h"

#include <string.h>

/* Keys as they are typed, besides the letters. */
#define KEY_BACKSPACE 8
#define KEY_RETURN 10
#define KEY_ESCAPE 27

/* A direction that is held turns the letters by itself after so many steps, and then once in so
 * many: there are 32 of them. */
#define HELD_FIRST 18
#define HELD_AGAIN 4

static struct rac5_room_page page;

static struct {
    int wanted;  /* a room is to be opened as soon as one can be */
    int offline; /* the player chose the match at this console: the title goes to it */
    int held;    /* steps for which up or down is held */
    int both;    /* steps for which both players are there */
} s;

const struct rac5_room_page* rac5_room_page(void) {
    return &page;
}

void rac5_room_page_close(void) {
    const struct rac5_room_code code = page.code;

    memset(&page, 0, sizeof page);
    memset(&s, 0, sizeof s);
    /* The same room is entered again after a line that broke. */
    page.code = code;
}

/* Another page of the game's, with the sound of it. */
static void go(enum rac5_room_page_kind kind) {
    page.kind = kind;
    rac5_room_sound(RAC5_ROOM_SOUND_CONFIRM);
    rac5_room_sound(RAC5_ROOM_SOUND_OPEN);
}

static void go_back(enum rac5_room_page_kind kind) {
    page.kind = kind;
    rac5_room_sound(RAC5_ROOM_SOUND_BACK);
    rac5_room_sound(RAC5_ROOM_SOUND_CLOSE);
}

/* The message box over the page that is up, from the next step on. */
static void tell(enum rac5_room_message message, enum openrac_match_room_reason reason) {
    /* The box keeps its first text. */
    if (page.message != RAC5_ROOM_MESSAGE_NONE && page.message != message) {
        rac5_room_ask_no_more();
    }

    page.message = message;
    page.reason = reason;
}

static void tell_no_more(void) {
    /* The box of the game closes with a sound. */
    if (page.message != RAC5_ROOM_MESSAGE_NONE) {
        page.message = RAC5_ROOM_MESSAGE_NONE;
        rac5_room_ask_no_more();
    }
}

/* Asks for a room: the player's own, or the one of the code. */
static void ask_for_room(int creating) {
    page.before = page.kind;
    page.kind = RAC5_ROOM_PAGE_OPENING;
    page.creating = creating;
    s.wanted = 1;
    rac5_room_sound(RAC5_ROOM_SOUND_CONFIRM);
}

/* The page under the message is the one that is up again. */
static void back_to_page(void) {
    page.kind = page.before;
    s.wanted = 0;
}

/* The way to the room, without one yet: opens it once the last one is closed. */
static void open_room(void) {
    const struct openrac_match_room* room = openrac_game_match_room;

    /* Something stands in its way. */
    if (page.room.cannot != NULL) {
        /* That passes by itself. */
        if (page.room.obstacle == OPENRAC_MATCH_ROOM_CLOSING) {
            tell(RAC5_ROOM_MESSAGE_CLOSING, OPENRAC_MATCH_ROOM_NO_REASON);
            return;
        }

        back_to_page();
        tell(RAC5_ROOM_MESSAGE_TROUBLE, page.room.obstacle);
        return;
    }

    s.wanted = 0;
    room->open(openrac_match_room_server(), page.creating ? NULL : page.code.letters);
    tell(
        page.creating ? RAC5_ROOM_MESSAGE_CREATING : RAC5_ROOM_MESSAGE_CONNECTING,
        OPENRAC_MATCH_ROOM_NO_REASON
    );
}

/* There is no room any more, or none was opened. */
static void room_is_gone(void) {
    /* A code that led nowhere can be put right; else the choice is next. */
    if (page.kind != RAC5_ROOM_PAGE_OPENING) {
        page.before = RAC5_ROOM_PAGE_CHOICE;
    }

    back_to_page();
    tell_no_more();

    /* It was not this player who ended it. */
    if (page.room.reason != OPENRAC_MATCH_ROOM_NO_REASON) {
        tell(RAC5_ROOM_MESSAGE_TROUBLE, page.room.reason);
    }
}

/* Follows the room, which the port's menu may have opened or closed too. */
static void follow_room(void) {
    switch (page.room.state) {
        case OPENRAC_MATCH_ROOM_NONE:
            /* The next one is asked for, or the last one ended. */
            if (s.wanted) {
                open_room();
            } else if (page.kind >= RAC5_ROOM_PAGE_OPENING) {
                room_is_gone();
            }

            break;
        case OPENRAC_MATCH_ROOM_OPENING:
            /* By the port's menu. */
            if (page.kind != RAC5_ROOM_PAGE_OPENING) {
                page.before = page.kind;
                page.kind = RAC5_ROOM_PAGE_OPENING;
                page.creating = page.room.first;
                tell(
                    page.creating ? RAC5_ROOM_MESSAGE_CREATING : RAC5_ROOM_MESSAGE_CONNECTING,
                    OPENRAC_MATCH_ROOM_NO_REASON
                );
            }

            break;
        case OPENRAC_MATCH_ROOM_WAITING:
            /* It is open. */
            if (page.kind != RAC5_ROOM_PAGE_STAGING) {
                tell_no_more();
                page.kind = RAC5_ROOM_PAGE_STAGING;
                rac5_room_sound(RAC5_ROOM_SOUND_OPEN);

                /* What the first player sends next. */
                if (page.room.first) {
                    openrac_match_room_copy(page.room.code);
                }
            }

            break;
        default:
            /* Both are there. */
            if (page.kind != RAC5_ROOM_PAGE_STARTING) {
                tell_no_more();
                page.kind = RAC5_ROOM_PAGE_STARTING;
                s.both = 0;
                rac5_room_sound(RAC5_ROOM_SOUND_CONFIRM);
            }

            break;
    }
}

static void step_choice(uint32_t pressed) {
    /* To the title menu again. */
    if (pressed & RAC5_ROOM_TRIANGLE) {
        go_back(RAC5_ROOM_PAGE_NONE);
        return;
    }

    /* Another row, or none yet. */
    if (!(pressed & RAC5_ROOM_CROSS)) {
        page.row = rac5_room_rows(page.row, pressed);
        return;
    }

    /* The chosen one. */
    switch (page.row) {
        case RAC5_ROOM_ROW_CREATE:
            ask_for_room(1);
            break;
        case RAC5_ROOM_ROW_JOIN:
            go(RAC5_ROOM_PAGE_CODE);
            break;
        default:
            /* The title menu does what it always did, with the same press. */
            page.kind = RAC5_ROOM_PAGE_NONE;
            s.offline = 1;
            break;
    }
}

/* Joins with a whole code; else the player is shown what is missing. */
static void join(void) {
    /* The first place without a letter. */
    if (rac5_room_code_to_empty(&page.code)) {
        rac5_room_sound(RAC5_ROOM_SOUND_MOVE);
        return;
    }

    ask_for_room(0);
}

/* The keyboard's part of the code. Returns 0 once it has left the page. */
static int type_code(const struct rac5_room_input* input) {
    /* A code from the clipboard. */
    if (input->pasted[0] != 0) {
        rac5_room_code_put(&page.code, input->pasted);
        rac5_room_sound(RAC5_ROOM_SOUND_CHANGE);
    }

    /* Key after key. */
    for (int i = 0; i < input->typed_count; ++i) {
        switch (input->typed[i]) {
            case KEY_BACKSPACE:
                rac5_room_code_erase(&page.code);
                rac5_room_sound(RAC5_ROOM_SOUND_CHANGE);
                break;
            case KEY_RETURN:
                join();
                break;
            case KEY_ESCAPE:
                go_back(RAC5_ROOM_PAGE_CHOICE);
                break;
            default:
                /* A letter that no code has is not heard. */
                if (rac5_room_code_type(&page.code, input->typed[i])) {
                    rac5_room_sound(RAC5_ROOM_SOUND_CHANGE);
                }

                break;
        }

        /* The keys after this one are not the code's. */
        if (page.kind != RAC5_ROOM_PAGE_CODE) {
            return 0;
        }
    }

    return 1;
}

/* The directions of this step: those that went down, and up or down again and again when held. */
static uint32_t directions(const struct rac5_room_input* input) {
    const uint32_t turns = input->held & (RAC5_ROOM_UP | RAC5_ROOM_DOWN);

    s.held = turns != 0 ? s.held + 1 : 0;

    /* Often enough to go through the letters. */
    if (s.held > HELD_FIRST && (s.held - HELD_FIRST) % HELD_AGAIN == 0) {
        return input->pressed | turns;
    }

    return input->pressed;
}

static void step_code(const struct rac5_room_input* input) {
    /* The keyboard has left the page. */
    if (!type_code(input)) {
        return;
    }

    const uint32_t pressed = directions(input);

    /* One button a step. */
    if (pressed & RAC5_ROOM_TRIANGLE) {
        go_back(RAC5_ROOM_PAGE_CHOICE);
    } else if (pressed & RAC5_ROOM_CROSS) {
        join();
    } else if (pressed & RAC5_ROOM_SQUARE) {
        rac5_room_code_erase(&page.code);
        rac5_room_sound(RAC5_ROOM_SOUND_CHANGE);
    } else if (pressed & (RAC5_ROOM_UP | RAC5_ROOM_DOWN)) {
        rac5_room_code_turn(&page.code, pressed & RAC5_ROOM_UP ? 1 : -1);
        rac5_room_sound(RAC5_ROOM_SOUND_CHANGE);
    } else if (pressed & (RAC5_ROOM_LEFT | RAC5_ROOM_RIGHT)) {
        /* The row of places has two ends. */
        if (rac5_room_code_move(&page.code, pressed & RAC5_ROOM_RIGHT ? 1 : -1)) {
            rac5_room_sound(RAC5_ROOM_SOUND_MOVE);
        }
    }
}

void rac5_room_page_point(int at) {
    /* Another place. */
    if (page.kind == RAC5_ROOM_PAGE_CODE && at != page.code.at) {
        page.code.at = at;
        rac5_room_sound(RAC5_ROOM_SOUND_MOVE);
    }
}

/* The message box over the page takes the buttons. */
static void step_message(void) {
    /* No answer yet. */
    if (!rac5_room_ask(&page)) {
        return;
    }

    /* The way to a room is given up; the other boxes only tell something. */
    if (page.message != RAC5_ROOM_MESSAGE_TROUBLE) {
        openrac_game_match_room->leave();
        back_to_page();
    }

    tell_no_more();
}

/* Leaves the room. */
static void step_staging(uint32_t pressed) {
    if (pressed & RAC5_ROOM_TRIANGLE) {
        openrac_game_match_room->leave();
        go_back(RAC5_ROOM_PAGE_CHOICE);
    }
}

/* Whether the title menu's row leads to the pages: there is a way to a server. */
static int is_offered(void) {
    return openrac_game_match_room != NULL && openrac_match_room_server() != NULL;
}

int rac5_room_page_step(const struct rac5_room_input* input) {
    /* The title menu is on its way to the match at this console. */
    if (s.offline) {
        return 0;
    }

    /* The title menu, up to the press on its row. */
    if (page.kind == RAC5_ROOM_PAGE_NONE) {
        /* Another row, or the port's own press. */
        if (input->two || !input->multiplayer || !(input->pressed & RAC5_ROOM_CROSS)
            || !is_offered()) {
            return 0;
        }

        page.row = RAC5_ROOM_ROW_OFFLINE;
        go(RAC5_ROOM_PAGE_CHOICE);
        return 1;
    }

    openrac_game_match_room->look(&page.room);
    follow_room();

    /* A message, or the way to the match, comes before the page. */
    if (page.message != RAC5_ROOM_MESSAGE_NONE) {
        step_message();
        return 1;
    }

    switch (page.kind) {
        case RAC5_ROOM_PAGE_CHOICE:
            step_choice(input->pressed);
            return !s.offline;
        case RAC5_ROOM_PAGE_CODE:
            step_code(input);
            return 1;
        case RAC5_ROOM_PAGE_STAGING:
            step_staging(input->pressed);
            return 1;
        case RAC5_ROOM_PAGE_STARTING:
            /* Then the port presses the title menu's buttons. */
            return s.both++ < RAC5_ROOM_BOTH_STEPS;
        default:
            return 1;
    }
}
