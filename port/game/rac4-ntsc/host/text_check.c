/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The game's own texts, for port/tools/game_checks/rac4/texts.py, which compares them with the disc:
 *
 * - OPENRAC_RAC4_LANGUAGE=N: the language block (0 to 7, as the level's file orders them) every level
 *   is loaded with;
 * - OPENRAC_RAC4_TEXTS=PATH: in every level loaded, once it runs, each text the game finds
 *   (0x0045E038 for every number), one line "level language number bytes" with the bytes in hex, "-" for a
 *   number the disc has without a text;
 * - OPENRAC_RAC4_SHOW=FRAMES:TEXT,TEXT,...: once a level runs, shows each of these texts for so many
 *   frames. pNUMBER in the box of the help and prompts (0x00496CB0), sNUMBER in the box of what is
 *   spoken (func_L00_0062C970); a number alone is a prompt.
 *
 * Development only: nothing reads or asks for any of them otherwise. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/host_env.h"
#include "rac4_game.h"

gaddr func_0045E038(int text);             /* text_get */
int func_00496CB0(int player, int text);   /* shows a text in the player's prompt box */
void func_L00_0062C970(gaddr text, int frames);   /* shows a text in the box of what is spoken */

/* The options' language, which chooses the level file's block of texts. */
#define LANGUAGE 0x00171DF5u
#define LANGUAGES 8
/* The level's table of texts. A number without a text has offset 0, so it points at the table. */
#define TEXT_TABLE 0x00221384u
/* The text of a number nothing has, "Paradox ERR". */
#define NO_TEXT 0x0021EEE0u
/* Frames a loaded level runs before its texts are read. */
#define SETTLED 30
#define SHOWN_MAX 4096

static FILE* s_out;
static int s_language = -1;
static struct {
    char box;
    int text;
} s_show[SHOWN_MAX];
static int s_show_count, s_show_frames;

static unsigned s_loads, s_running;

static void (*s_previous)(unsigned frame);

static void write_texts(void) {
    const gaddr none = OPENRAC_DATA(NO_TEXT);

    /* Every number an entry can have: a short. */
    for (int id = 0; id < 0x8000; ++id) {
        const gaddr text = func_0045E038(id);

        if (text == none) {
            continue;
        }

        fprintf(s_out, "%d %d %d ", (int)GREF(int32_t, CURRENT_LEVEL), (int)GREF(uint8_t, LANGUAGE), id);

        if (text == GREF(gaddr, OPENRAC_DATA(TEXT_TABLE))) {
            fprintf(s_out, "-\n");
            continue;
        }

        for (const unsigned char* s = (const unsigned char*)G(text); *s != '\0'; ++s) {
            fprintf(s_out, "%02x", *s);
        }

        fputc('\n', s_out);
    }

    fflush(s_out);
}

static void on_frame(unsigned frame) {
    if (s_previous != NULL) {
        s_previous(frame);
    }

    if (s_language >= 0) {
        GREF(uint8_t, LANGUAGE) = (uint8_t)s_language;
    }

    /* On the way between levels the texts are not there yet, or are being written over. */
    /* The multiplayer menu is level 0, with texts of its own but no player to show one to. */
    const int menu = openrac_game_loaded_overlay() == 0;

    if ((!menu && !rac4_in_level()) || GREF(int32_t, GAME_MODE) == MODE_LOADING) {
        s_running = 0;
        return;
    }

    if (s_loads != rac4_program_loads()) {
        s_loads = rac4_program_loads();
        s_running = 0;
    }

    ++s_running;

    if (s_running == SETTLED && s_out != NULL) {
        write_texts();
    }

    /* The box fades by itself, so a text is asked for on every frame of its turn. */
    if (!menu && s_show_count > 0 && s_running > SETTLED) {
        const unsigned turn = (s_running - SETTLED - 1) / (unsigned)s_show_frames;

        if (turn < (unsigned)s_show_count) {
            if (s_show[turn].box == 's') {
                func_L00_0062C970(func_0045E038(s_show[turn].text), 2);
            } else {
                func_00496CB0(0, s_show[turn].text);
            }
        }
    }
}

static void read_show(const char* text) {
    char* end = NULL;

    s_show_frames = (int)strtol(text, &end, 10);

    if (s_show_frames <= 0 || *end != ':') {
        fprintf(stderr, "[warn] rac4: OPENRAC_RAC4_SHOW is not FRAMES:TEXT,...\n");
        return;
    }

    /* The first of the list follows the colon, each other a comma. */
    while ((*end == ':' || *end == ',') && s_show_count < SHOWN_MAX) {
        text = end + 1;
        s_show[s_show_count].box = *text == 's' ? 's' : 'p';

        if (*text == 's' || *text == 'p') {
            ++text;
        }

        s_show[s_show_count].text = (int)strtol(text, &end, 0);

        if (end == text) {
            break;
        }

        ++s_show_count;
    }
}

/* From the startup (entry.c). Without the variables nothing is set. */
void rac4_text_check_install(void) {
    const char* out = openrac_env_string("OPENRAC_RAC4_TEXTS");
    const char* language = openrac_env_string("OPENRAC_RAC4_LANGUAGE");
    const char* show = openrac_env_string("OPENRAC_RAC4_SHOW");

    if (out != NULL && *out != '\0') {
        s_out = fopen(out, "w");
    }

    if (language != NULL && *language >= '0' && *language < '0' + LANGUAGES && language[1] == '\0') {
        s_language = *language - '0';
    }

    if (show != NULL && *show != '\0') {
        read_show(show);
    }

    if (s_out != NULL || s_language >= 0 || s_show_count > 0) {
        s_previous = openrac_game_on_frame;
        openrac_game_on_frame = on_frame;
    }
}
