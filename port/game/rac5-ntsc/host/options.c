/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Size Matters' own options, which a console forgets at power off unless a save has them: the port
 * remembers them between runs (game_host.h, openrac_game_option). The remembered ones go in when
 * the game makes its settings. A loaded save brings its own, as on the console, and those are then
 * the remembered ones. A match for two puts options of the players' own profiles there, which are
 * not remembered (seen in game code: LEVEL_16 0x0263F0).
 *
 * The disc has the game's texts and the voices of its levels in several languages. The USA release
 * has five, but always takes English (LEVEL_01 0x0270C0) and has no menu for them: the port's own
 * menu has. PAL has thirteen, and its front end asks for one before its films; that page begins on
 * the language of the last run. The films have one sound track, English, and subtitles in all. */
#include "coop.h"
#include "game_protos.h"
#include "game_state.h"
#include "language_page.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

/* The original (libraries.tsv). */
void func_L01_00D72448__game(gaddr settings, int anew);

/* An option of the settings: its place, its key in the port's settings and its largest value; the
 * smallest is 0. */
typedef struct option {
    uint32_t offset;
    const char* key;
    int highest;
} option;

/* The options that are whole numbers (seen in game code: LEVEL_01 0x0C0088, 0x0C0288, 0x0BF708).
 * The wide picture is not one of them: the window says how wide the picture is. */
static const option options[] = {
    {0x08u, "game_skyboard_tilt", 1},
    {0x0Cu, "game_subtitles", 1},
    {0x10u, "game_help_text", 1},
    {0x14u, "game_help_voice", 1},
    {0x18u, "game_music_volume", 255},
    {0x1Cu, "game_sound_volume", 255},
    {0x24u, "game_button_layout", 2},
    {0x38u, "game_quick_select_pauses", 1},
    {0x44u, "game_vibration", 3},
    {0x50u, "game_sound_output", 2},
};
#define OPTIONS (sizeof options / sizeof options[0])

/* The options that turn a direction of the right stick round: a factor of 1 or -1. */
static const option directions[] = {
    {0x28u, "game_camera_turn", 1},
    {0x2Cu, "game_camera_tilt", 1},
    {0x30u, "game_look_turn", 1},
    {0x34u, "game_look_tilt", 1},
};
#define DIRECTIONS (sizeof directions / sizeof directions[0])

/* The language: a place in the disc's tables of texts, and the number of its folder of voices. */
#define LANGUAGE (RAC5_SETTINGS + 0x3Cu)
/* The disc's number for each of the console's, from 1 (openrac_game_language): English, French,
 * Spanish, German, Italian. */
static const int32_t languages[] = {0, 0, 2, 1, 4, 3};
#define LANGUAGES ((int)(sizeof languages / sizeof languages[0]))

#if RAC5_LANGUAGE_PAGE

/* The key of the disc's number in the port's settings. */
#define LANGUAGE_KEY "game_language_index"

/* Selects the language of the last run on the page, and has the front end begin with it. */
static void put_language(void) {
    const int last = openrac_game_option(LANGUAGE_KEY, 0);

    /* The page is the front end's. */
    if (openrac_game_loaded_overlay() != RAC5_MODULE_MENU) {
        return;
    }

    /* Its cell. The last ones have none, which reads as the first language: that has the first. */
    for (int cell = 0; cell < RAC5_LANGUAGE_SIDE * RAC5_LANGUAGE_SIDE; ++cell) {
        /* This one. */
        if (GREF(int32_t, RAC5_LANGUAGE_AT(cell)) == last) {
            GREF(int32_t, RAC5_LANGUAGE_COLUMN) = cell % RAC5_LANGUAGE_SIDE;
            GREF(int32_t, RAC5_LANGUAGE_ROW) = cell / RAC5_LANGUAGE_SIDE;
            GREF(int32_t, LANGUAGE) = last;
            return;
        }
    }
}

/* Remembers the language that the player took, and has the port's own texts in it where they are. */
static void note_language(void) {
    const int32_t now = GREF(int32_t, LANGUAGE);

    openrac_game_set_option(LANGUAGE_KEY, now);
    openrac_game_language = 1;

    /* The one of the console's that the disc has under this number. */
    for (int i = 1; i < LANGUAGES; ++i) {
        if (languages[i] == now) {
            openrac_game_language = i;
        }
    }

    openrac_game_set_option("game_language", openrac_game_language);
}

#else

/* Puts the player's language in the settings. A save has the language it was made in, and the
 * player's goes over it. */
static void put_language(void) {
    const int chosen = openrac_game_option("game_language", 1);

    openrac_game_language = chosen > 0 && chosen < LANGUAGES ? chosen : 1;
    GREF(int32_t, LANGUAGE) = languages[openrac_game_language];
}

/* As it is now, too: the port's menu may have another by this picture. */
static void note_language(void) {
    put_language();
}

#endif

/* Whether the options in the settings are a match's. */
static int match_has_them;

/* Puts the remembered options in the game's settings. */
static void put_options(void) {
    /* Each whole number. */
    for (unsigned i = 0; i < OPTIONS; ++i) {
        const int value = openrac_game_option(options[i].key, -1);

        /* None remembered, or one that the game does not have: its own stays. */
        if (value >= 0 && value <= options[i].highest) {
            GREF(int32_t, RAC5_SETTINGS + options[i].offset) = value;
        }
    }

    /* Each direction: 0 turned round, 1 not. */
    for (unsigned i = 0; i < DIRECTIONS; ++i) {
        const int value = openrac_game_option(directions[i].key, -1);

        /* None remembered: the game's own stays. */
        if (value == 0 || value == 1) {
            GREF(float, RAC5_SETTINGS + directions[i].offset) = value != 0 ? 1.0f : -1.0f;
        }
    }
}

/* rac5MakeSettings, LEVEL_01 + 0x0270C8 and FRONTEND + 0x002F80: makes the settings, unless they
 * are there already and nobody asks for new ones. */
void func_L01_00D72448(gaddr settings, int anew) {
    const int made = GREF(uint8_t, settings + RAC5_SETTINGS_MADE);

    func_L01_00D72448__game(settings, anew);

    /* Newly made, in whichever module, before the game reads them. A new game puts back those of
     * before, which are the same. Over a network both computers must have the same ones: the
     * game's own. */
    if (settings == RAC5_SETTINGS && !rac5_coop_on()) {
        if (!made || anew) {
            put_options();
        }

        put_language();
    }
}

/* After each vertical blank: the options as they are now, for the next run. */
static void frame(unsigned number) {
    (void)number;

    /* None before a module has made them. */
    if (GREF(uint8_t, RAC5_SETTINGS + RAC5_SETTINGS_MADE) != 1) {
        return;
    }

    /* Over a network both have the first player's language (coop_start.c). */
    if (!rac5_coop_on()) {
        note_language();
    }

    /* The menu before a match and the match itself; over a network the other player's from the
     * front end on. */
    if (rac5_level_for_two() || rac5_coop_on()) {
        match_has_them = 1;
        return;
    }

    /* Back from there, in another module: the player's own again. */
    if (match_has_them) {
        /* Between two modules nothing says yet where the game goes. */
        if (openrac_game_loaded_overlay() < RAC5_MODULE_MENU) {
            return;
        }

        put_options();
        match_has_them = 0;
    }

    /* Each whole number as it is now; the port writes its file only for a change. */
    for (unsigned i = 0; i < OPTIONS; ++i) {
        openrac_game_set_option(options[i].key, GREF(int32_t, RAC5_SETTINGS + options[i].offset));
    }

    /* Each direction. */
    for (unsigned i = 0; i < DIRECTIONS; ++i) {
        const float factor = GREF(float, RAC5_SETTINGS + directions[i].offset);

        openrac_game_set_option(directions[i].key, factor > 0.0f);
    }
}

void rac5_options_install(void) {
    openrac_game_on_frame = frame;

    /* The port's menu has a row for them where the game has no page of its own. */
    if (RAC5_LANGUAGE_PAGE == 0) {
        openrac_game_languages = 1u << 1 | 1u << 2 | 1u << 3 | 1u << 4 | 1u << 5;
    }
}
