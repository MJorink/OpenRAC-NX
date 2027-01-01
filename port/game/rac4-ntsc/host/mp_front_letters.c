/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The letters of Deadlocked's fonts past ASCII. A text writes one as 0x80 and its number, and its
 * glyph is that number and 0x7F (0x00454258); the letters were read off font 0's first page. */
#include <string.h>

#include "mp_front_parts.h"

#define LETTERS 0x50
#define LETTER_MARK 0x80u
#define FIRST_GLYPH 0x7Fu

/* Unicode's codes, 0 for a place with no letter. */
static const uint16_t CODES[LETTERS] = {
    0x0, 0x0, 0xA1, 0xA9, 0xAA, 0xAB, 0xAE, 0xB0,
    0xBA, 0xBB, 0xBF, 0xC0, 0xC1, 0xC2, 0xC3, 0xC4,
    0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xCB, 0xCC,
    0xCD, 0xCE, 0xCF, 0xD1, 0xD2, 0xD3, 0xD4, 0xD5,
    0xD6, 0xD8, 0xD9, 0xDA, 0xDB, 0x0, 0xDC, 0xDF,
    0xE0, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7,
    0xE8, 0xE9, 0xEA, 0xEB, 0xEC, 0xED, 0xEE, 0xEF,
    0xF1, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF8, 0xF9,
    0xFA, 0xFB, 0xFC, 0xFF, 0x152, 0x153, 0x160, 0x161,
    0x178, 0x2018, 0x2019, 0x201C, 0x201D, 0x201E, 0x2026, 0x20AC,
};

unsigned rac4_front_glyph(uint32_t code) {
    if (code >= 32 && code < 127) {
        return code;
    }

    for (unsigned n = 0; n < LETTERS; n++) {
        if (CODES[n] == code && code != 0) {
            return FIRST_GLYPH + n;
        }
    }

    return 0;
}

void rac4_front_glyphs(uint16_t glyphs[256]) {
    memset(glyphs, 0, (UINT8_MAX + 1) * sizeof *glyphs);

    /* The marker precedes the letter's index (seen in game code: func_00454258). */
    for (unsigned n = 0; n < LETTERS; ++n) {
        /* Leave gaps and characters beyond Latin-1 to mp_text_hud. */
        if (CODES[n] != 0 && CODES[n] <= UINT8_MAX) {
            glyphs[CODES[n]] = (uint16_t)(LETTER_MARK << 8 | n);
        }
    }
}

/* Adds the character `code` to the `used` bytes of `out`. Returns the bytes used then, or `used`
 * when there is no room. */
static size_t add_code(char* out, size_t size, size_t used, unsigned code) {
    const size_t bytes = code < 0x80 ? 1 : code < 0x800 ? 2 : 3;

    if (used + bytes >= size) {
        return used;
    }
    if (bytes == 1) {
        out[used] = (char)code;
    } else if (bytes == 2) {
        out[used] = (char)(0xC0u | code >> 6);
        out[used + 1] = (char)(0x80u | (code & 0x3Fu));
    } else {
        out[used] = (char)(0xE0u | code >> 12);
        out[used + 1] = (char)(0x80u | (code >> 6 & 0x3Fu));
        out[used + 2] = (char)(0x80u | (code & 0x3Fu));
    }

    return used + bytes;
}

void rac4_front_utf8(char* out, size_t size, const uint8_t* text) {
    size_t used = 0;
    int started = 0;

    if (size == 0) {
        return;
    }

    while (*text != 0) {
        unsigned code = *text++;

        /* 0x00454258 takes both bytes even for glyphs beyond this table. */
        if (code & LETTER_MARK) {
            if (*text == 0) {
                break;
            }
            const unsigned index = ((code & 0x7Fu) << 8) | *text++;
            code = index < LETTERS ? CODES[index] : 0;
        } else if (code > 126 || code < 32) {
            code = 0; /* a button's icon, a colour */
        }

        /* The disc puts a space before some of its texts, for the icon they stand beside. */
        if (code == 0 || (code == ' ' && !started)) {
            continue;
        }

        started = 1;
        const size_t next = add_code(out, size, used, code);
        if (next == used) {
            break;
        }
        used = next;
    }

    out[used] = 0;
}
