/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A scene heard in English where the disc has it in no other: the NTSC-U disc offers every language and
 * has most scenes without a German voice, a few without another. The whole sound of a scene, music and
 * noises too, is in that one stream, so such a scene was silent from its start to its end.
 *
 * The level's table of scenes (0x001CFB00, read by 0x0048ACC0) has a row a scene: a pair of places a
 * language, the right side's file and the left side's, 0 for none, then a word. The game reads it as a
 * scene begins; the port gives an empty pair the English one before. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "rac4_game.h"

#define SCENES 0x001CFB00u
/* The most a level has is 28 (level 1); past row 61 the memory is something else's. */
#define SCENE_ROWS 48u
#define SCENE_BYTES 0x14Cu
/* The option's byte: 0 English, 2 French, 3 German, 4 Spanish, 5 Italian. */
#define LANGUAGE 0x00171DF5u
#define LANGUAGES 6u

/* A scene's sound in one language, in sectors from the level's sounds. */
typedef struct {
    int32_t right, left;
} Sides;

static void (*s_previous)(unsigned frame);

static void on_frame(unsigned frame) {
    if (s_previous != NULL) {
        s_previous(frame);
    }

    const unsigned language = GREF(uint8_t, LANGUAGE);

    /* English has them all. */
    if (language == 0 || language >= LANGUAGES || !rac4_in_level()) {
        return;
    }

    for (unsigned row = 0; row < SCENE_ROWS; ++row) {
        const gaddr scene = SCENES + row * SCENE_BYTES;
        const Sides english = GREF(Sides, scene);
        const Sides own = GREF(Sides, scene + language * (gaddr)sizeof(Sides));

        /* The scene has its own voice, or none at all in either. */
        if (own.right != 0 || own.left != 0 || english.right <= 0
            || english.left <= english.right) {
            continue;
        }

        GREF(Sides, scene + language * (gaddr)sizeof(Sides)) = english;
    }
}

/* From the startup (entry.c). */
void rac4_scene_sound_install(void) {
    s_previous = openrac_game_on_frame;
    openrac_game_on_frame = on_frame;
}
