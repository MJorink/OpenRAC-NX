/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Up Your Arsenal (PAL) at NTSC-U's 60 Hz (pal60.c): the numbers the game reads as data. PAL's
 * programs hold speeds, rates and tick counts for 50 Hz beside their code, and so do the settings
 * of a level's mobys (its vehicles and troops, in the gameplay file). Each is set to NTSC-U's as
 * the program or the file comes into game memory, before the game reads it: the same numbers as
 * NTSC-U's game, which multiplayer between the two needs (measured: the two discs' data compared).
 *
 * A word is set only where game memory holds PAL's. The words are pal60_words.h's, which
 * rac3_pal60.py writes. NTSC-U's build has nothing to set.
 */
#include "pal60_data.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "openrac/game_host.h"
#include "rac3_version.h"

#ifdef RAC3_NTSC

/* NTSC-U's programs hold its own numbers. */
void rac3_pal60_program(int program) {
    (void)program;
}

/* NTSC-U's gameplay files hold its own numbers. */
void rac3_pal60_settings(gaddr source, gaddr file, gaddr buffer_word) {
    (void)source;
    (void)file;
    (void)buffer_word;
}

/* Here too. */
void rac3_pal60_gameplay(uint8_t* file, size_t size, int level) {
    (void)file;
    (void)size;
    (void)level;
}

#else

#include "pal60_words.h"

/* The end of main memory. */
#define MEMORY_END 0x02000000u
/* The gameplay file's header: the offsets of its parts (seen in game code: func_L01_00428098). */
#define HEADER_WORDS 40u
/* The header's word for the mobys' settings (seen in game code: func_L01_00428098). */
#define SETTINGS_WORD 0x60u
/* The numbers in a row of handling. */
#define HANDLING_WORDS 7u

/* The settings most vehicles and troops have, seven floats in a row: two turn accelerations and
 * the turn speed, two accelerations, the speed and the braking (assumed, from their sizes; the
 * values measured, in 3,997 places of PAL's disc and nowhere that NTSC-U's keeps them). */
static const uint32_t kHandlingPal[HANDLING_WORDS] = {
    0x3B24B5BEu, /* 0.0025133 */
    0x3B24B5BEu,
    0x3E00ADFDu, /* 0.12566 */
    0x3A9D4952u, /* 0.0012 */
    0x3A9D4952u,
    0x3D75C28Fu, /* 0.06 */
    0x3C03126Fu, /* 0.008 */
};
/* The same seven on NTSC-U (measured). */
static const uint32_t kHandlingNtsc[HANDLING_WORDS] = {
    0x3AE4C388u, /* 0.0017453 */
    0x3AE4C388u,
    0x3DD67750u, /* 0.10472 */
    0x3A5A740Eu, /* 0.00083333 */
    0x3A5A740Eu,
    0x3D4CCCCDu, /* 0.05 */
    0x3BB60B61u, /* 0.0055556 */
};

/* Data being changed: where it is, and its bytes. */
typedef struct {
    uint8_t* bytes;
    size_t size;
} Data;

/* Reads the word at `at`. */
static uint32_t read_word(const uint8_t* at) {
    uint32_t value;

    memcpy(&value, at, sizeof value);
    return value;
}

/* Sets the `count` words of `table` that are `program`'s in `data`, where it holds PAL's. */
static void set_words(const Pal60Word* table, size_t count, int program, Data data) {
    /* Every program's words are in the one table. */
    for (size_t k = 0; k < count; ++k) {
        /* Another program's, or past the end of this one's. */
        if (table[k].program != program || (size_t)table[k].at + 4u > data.size) {
            continue;
        }

        /* Only PAL's own number gives way. */
        if (read_word(data.bytes + table[k].at) == table[k].pal) {
            memcpy(data.bytes + table[k].at, &table[k].ntsc, sizeof table[k].ntsc);
        }
    }
}

/* A program's words are at their own addresses. */
void rac3_pal60_program(int program) {
    set_words(
        kProgramWords,
        sizeof kProgramWords / sizeof kProgramWords[0],
        program,
        (Data){openrac_guest_base, MEMORY_END}
    );
}

/* A file's words are from the start of its settings. */
void rac3_pal60_gameplay(uint8_t* file, size_t size, int level) {
    /* Too small for a gameplay file's header. */
    if (size < 4u * HEADER_WORDS) {
        return;
    }

    const uint32_t start = read_word(file + SETTINGS_WORD);
    uint32_t end = 0;

    /* The settings end where the file's next part starts. */
    for (size_t k = 0; k < HEADER_WORDS; ++k) {
        const uint32_t part = read_word(file + 4u * k);

        /* The nearest part after the settings. */
        if (part > start && (end == 0 || part < end)) {
            end = part;
        }
    }

    /* Not a gameplay file's header. */
    if (start < 4u * HEADER_WORDS || end == 0 || end > size) {
        return;
    }

    uint8_t* first = file + start;
    const size_t bytes = end - start;

    /* The rows of handling numbers, at any word. */
    for (size_t at = 0; at + sizeof kHandlingPal <= bytes; at += 4u) {
        /* The whole row is PAL's. */
        if (memcmp(first + at, kHandlingPal, sizeof kHandlingPal) == 0) {
            memcpy(first + at, kHandlingNtsc, sizeof kHandlingNtsc);
        }
    }

    set_words(
        kSettingsWords,
        sizeof kSettingsWords / sizeof kSettingsWords[0],
        level,
        (Data){first, bytes}
    );
}

/* The file is the loaded level's. */
void rac3_pal60_settings(gaddr source, gaddr file, gaddr buffer_word) {
    /* Another stream (a picture, a menu's pack). */
    if (source == 0 || source != GREF(uint32_t, buffer_word)) {
        return;
    }

    rac3_pal60_gameplay(G(file), MEMORY_END - file, openrac_game_loaded_overlay());
}

#endif /* RAC3_NTSC */
