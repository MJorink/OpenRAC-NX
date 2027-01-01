/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See room_code.h. */
#include "room_code.h"

#include <string.h>

static const char LETTERS[] = OPENRAC_MATCH_ROOM_LETTERS;
#define LETTER_COUNT ((int)sizeof LETTERS - 1)

/* The place of `letter` among the letters, or -1. */
static int index_of(char letter) {
    const char* found = letter != 0 ? strchr(LETTERS, letter) : NULL;

    return found != NULL ? (int)(found - LETTERS) : -1;
}

void rac5_room_code_clear(struct rac5_room_code* code) {
    memset(code, 0, sizeof *code);
}

char rac5_room_code_near(char letter, int steps) {
    int index = index_of(letter);

    /* An empty place lies between the last letter and the first: seen from here, after the last. */
    if (index < 0 && steps < 0) {
        index = LETTER_COUNT;
    }

    return LETTERS[((index + steps) % LETTER_COUNT + LETTER_COUNT) % LETTER_COUNT];
}

void rac5_room_code_turn(struct rac5_room_code* code, int steps) {
    code->letters[code->at] = rac5_room_code_near(code->letters[code->at], steps);
}

int rac5_room_code_move(struct rac5_room_code* code, int steps) {
    const int to = code->at + steps;

    /* Beside the first and the last there is nothing. */
    if (to < 0 || to >= RAC5_ROOM_PLACES) {
        return 0;
    }

    code->at = to;

    return 1;
}

int rac5_room_code_to_empty(struct rac5_room_code* code) {
    /* From the first place on. */
    for (int i = 0; i < RAC5_ROOM_PLACES; ++i) {
        /* This one. */
        if (code->letters[i] == 0) {
            code->at = i;
            return 1;
        }
    }

    return 0;
}

int rac5_room_code_type(struct rac5_room_code* code, uint32_t letter) {
    const uint32_t capital = letter >= 'a' && letter <= 'z' ? letter - 'a' + 'A' : letter;

    /* A code has no such letter. */
    if (capital > 'Z' || index_of((char)capital) < 0) {
        return 0;
    }

    code->letters[code->at] = (char)capital;
    (void)rac5_room_code_move(code, 1);

    return 1;
}

void rac5_room_code_erase(struct rac5_room_code* code) {
    /* The letter before it. */
    if (code->letters[code->at] == 0) {
        (void)rac5_room_code_move(code, -1);
    }

    code->letters[code->at] = 0;
}

void rac5_room_code_put(struct rac5_room_code* code, const char* text) {
    rac5_room_code_clear(code);

    /* Each letter of it. */
    for (const char* p = text; *p != 0; ++p) {
        (void)rac5_room_code_type(code, (uint8_t)*p);
    }
}

int rac5_room_code_whole(const struct rac5_room_code* code) {
    /* No place is empty. */
    return strlen(code->letters) == RAC5_ROOM_PLACES;
}
