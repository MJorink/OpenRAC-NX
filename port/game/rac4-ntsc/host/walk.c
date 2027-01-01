/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What the scripted runs of Deadlocked need from the game (port/tools/game_checks/rac4,
 * port/tools/regress), as Up Your Arsenal's rac3-pal/host/menu_log.c and program.c have it:
 *
 * - OPENRAC_RAC4_MENU_LOG=PATH: one line a frame of what the interface showed: the window frame, the
 *   game's mode, the level, the program loaded, the page drawn, the buttons held, the quads left out
 *   because their image is not known, and every string the font printed that frame with its place
 *   and the glyphs it drew, its shadow's too (with OPENRAC_DUMP_DRAWS, whose text comes in the same
 *   order, that gives each string's box: port/tools/game_checks/rac4/layout.py);
 * - OPENRAC_RAC4_NEXT=FRAME:LEVEL[:MISSION],...: at each window frame the game is sent to that level,
 *   with that mission in it, as its own menus do; --level N with OPENRAC_DIRECT is one such entry.
 *   The mission is its place in the level's own list of challenges, from 0 (not its number in the
 *   level's file, which is what extractor/missions.py counts); one past the list is not started.
 *
 * Developer starts use the same path between multiplayer maps. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/host_env.h"
#include "rac4_game.h"
#include "rac4_version.h"
#include "skin_model.h"

void func_0045CA60(int level, int save, int mission); /* level_change_request */
void func_0046A290(int mission);                      /* the level played starts another mission */
int func_0054AAD8(int level);                         /* the level's row of mission_sets */
int func_0054AA58(int set);                           /* how many missions that row lists */

/* The first player's pad: +0x1A0 the buttons held. */
#define PADS 0x001EE600u
#define PAD_HELD 0x1A0u
/* The interface's pages: the manager of the page being drawn. */
#define INTERFACE_PAGES 0x0022203Cu

/* The frame a start with OPENRAC_DIRECT leaves the first program at: its menus run by then. */
#define DIRECT_FRAME 60
#define NEXT_MAX 64

/* One level asked for: at a window frame, a level and its mission (-1 none). */
typedef struct {
    unsigned frame;
    int level, mission;
} next_level;

static FILE* s_log;
static char s_texts[16384];
static size_t s_used;
/* The glyphs drawn since the frame began, and the quads left out. */
static unsigned s_glyphs, s_left_out;

static next_level s_next[NEXT_MAX];
static int s_next_count, s_next_done;

/* A map requested while playing another, held on the game thread until level zero is ready. */
static int s_lobby_map;

/* Runs the earlier hooks before reading the script on the game thread. */
static void on_frame(unsigned frame);

/* The frame hook another part set before this one, which runs first. */
static void (*s_previous)(unsigned frame);

/* Appends a printed string at (`x`, `y`) to the frame's line; `length` below 0 runs to its end. The
 * font's own codes (button icons, two-byte letters) and the line's separators are written \xNN. */
void rac4_menu_log_text(float x, float y, gaddr text, int length) {
    if (s_log == NULL || text == 0 || length == 0) {
        return;
    }

    char line[1024];
    const unsigned char* s = (const unsigned char*)G(text);
    size_t out = 0;

    /* The copy stops at the print's length, the string's end or a full line. */
    for (size_t n = 0; (length < 0 || n < (size_t)length) && s[n] != '\0' && out + 5 < sizeof line;
         ++n) {
        if (s[n] < 0x20u || s[n] >= 0x7Fu || s[n] == '|' || s[n] == '\\') {
            out += (size_t)snprintf(line + out, sizeof line - out, "\\x%02X", s[n]);
        } else {
            line[out++] = (char)s[n];
        }
    }

    line[out] = '\0';

    const int w =
        snprintf(s_texts + s_used, sizeof s_texts - s_used, "\t%d,%d|%s", (int)x, (int)y, line);

    /* A string that does not fit in the frame's buffer is dropped. */
    if (w > 0 && s_used + (size_t)w < sizeof s_texts) {
        s_used += (size_t)w;
    } else {
        s_texts[s_used] = '\0';
    }
}

/* A glyph is drawn: text of the print that runs. */
void rac4_menu_log_glyph(void) {
    ++s_glyphs;
}

/* The print named last has ended: how many glyphs it drew, behind its text's place. */
void rac4_menu_log_text_end(void) {
    static unsigned before;
    const unsigned drawn = s_glyphs >= before ? s_glyphs - before : s_glyphs;

    before = s_glyphs;

    if (s_log == NULL) {
        return;
    }

    const int w = snprintf(s_texts + s_used, sizeof s_texts - s_used, "\tglyphs=%u", drawn);

    if (w > 0 && s_used + (size_t)w < sizeof s_texts) {
        s_used += (size_t)w;
    } else {
        s_texts[s_used] = '\0';
    }
}

/* A quad is not drawn: the image `texture` names is not known. */
void rac4_menu_log_left_out(uint64_t texture, float x, float y) {
    ++s_left_out;

    if (s_log != NULL) {
        fprintf(
            stderr,
            "[info] rac4: walk: a quad at %.0f,%.0f left out: no image %016llx\n",
            (double)x,
            (double)y,
            (unsigned long long)texture
        );
    }
}

/* Writes the frame's line and starts the next one. */
static void log_frame(unsigned frame) {
    if (s_log == NULL) {
        return;
    }

    fprintf(
        s_log,
        "%u\tmode=%d\tlevel=%d\tprogram=%d\tloads=%u\tpage=%x\theld=%04x\tout=%u%s\n",
        frame,
        (int)GREF(int32_t, GAME_MODE),
        (int)GREF(int32_t, CURRENT_LEVEL),
        openrac_game_loaded_overlay(),
        (unsigned)rac4_program_loads(),
        (unsigned)RAC4_HERE(gaddr, INTERFACE_PAGES),
        (unsigned)(GREF(uint32_t, PADS + PAD_HELD) & 0xFFFFu),
        s_left_out,
        s_texts
    );
    fflush(s_log);
    s_used = 0;
    s_left_out = 0;
    s_texts[0] = '\0';
}

/* Adds the frame hook once, including when the developer menu asks for the first map change. */
static void follow_frames(void) {
    static int installed;

    /* Other features may have chained another hook after this one. */
    if (!installed) {
        installed = 1;
        s_previous = openrac_game_on_frame;
        openrac_game_on_frame = on_frame;
    }
}

void rac4_request_level(int level, int mission) {
    /* There is no map-to-map rule. The default flight waits for a lap that never advances
     * in multiplayer (seen in game code: func_004F3DA8, func_004F5B50, func_004F4D28). */
    if (level >= MATCH_OVERLAY && openrac_game_loaded_overlay() == MATCH_OVERLAY) {
        s_lobby_map = level;
        follow_frames();
        func_0045CA60(0, 0, -1);
        return;
    }

    func_0045CA60(level, 0, mission);
}

/* Sends each scripted request once when due, completing a trip through the lobby first. */
static void go_next(unsigned frame) {
    /* The menu owns the second request only once its pack is ready (seen in game code:
     * func_L00_00707778). The level number alone changes during the first load. */
    if (s_lobby_map != 0) {
        /* The first hop must have finished and the menu must still be open. */
        if (openrac_game_loaded_overlay() == 0 && GREF(int32_t, CURRENT_LEVEL) == 0
            && !RAC4_HERE(int32_t, CHANGE_PENDING) && GREF(uint8_t, RAC4_LOBBY_DATA)) {
            const int map = s_lobby_map;

            s_lobby_map = 0;
            rac4_skin_leave();
            func_0045CA60(map, 0, -1);
        }

        return;
    }

    /* Keep a due request while an earlier one is loading. */
    if (s_next_done >= s_next_count || frame < s_next[s_next_done].frame
        || RAC4_HERE(int32_t, CHANGE_PENDING) != 0) {
        return;
    }

    const next_level next = s_next[s_next_done++];

    /* The game reads no mission data for a number past the list and then takes what lies in the
     * buffer for it, so it would stop in mission_swap_in. */
    if (next.mission >= 0 && next.mission >= func_0054AA58(func_0054AAD8(next.level))) {
        fprintf(
            stderr,
            "[warn] rac4: walk: level %d has %d missions, there is no %d\n",
            next.level,
            func_0054AA58(func_0054AAD8(next.level)),
            next.mission
        );
        return;
    }

    /* The mission list can switch missions without reloading the level. */
    if (rac4_in_level() && GREF(int32_t, CURRENT_LEVEL) == next.level && next.mission >= 0) {
        func_0046A290(next.mission);
    } else {
        rac4_request_level(next.level, next.mission);
    }

    fprintf(
        stderr,
        "[info] rac4: walk: level %d, mission %d at frame %u\n",
        next.level,
        next.mission,
        frame
    );
}

static void on_frame(unsigned frame) {
    if (s_previous != NULL) {
        s_previous(frame);
    }

    log_frame(frame);
    go_next(frame);
}

/* Reads OPENRAC_RAC4_NEXT's entries; what cannot be read ends the list, with a line in the log. */
static void read_next(const char* text) {
    while (*text != '\0' && s_next_count < NEXT_MAX) {
        char* end = NULL;
        next_level next = {(unsigned)strtoul(text, &end, 10), -1, -1};

        if (end == text || *end != ':') {
            break;
        }

        text = end + 1;
        next.level = (int)strtol(text, &end, 10);

        if (end == text || !rac4_level_known(next.level)) {
            break;
        }

        if (*end == ':') {
            text = end + 1;
            next.mission = (int)strtol(text, &end, 10);
        }

        s_next[s_next_count++] = next;
        text = end;

        if (*text != ',') {
            break;
        }

        ++text;
    }

    if (*text != '\0') {
        fprintf(stderr, "[warn] rac4: OPENRAC_RAC4_NEXT is not read from \"%s\" on\n", text);
    }
}

/* Installs the scripted requests and menu log selected at startup. */
void rac4_walk_install(void) {
    const char* log = openrac_env_string("OPENRAC_RAC4_MENU_LOG");
    const char* next = openrac_env_string("OPENRAC_RAC4_NEXT");

    if (log != NULL && *log != '\0') {
        s_log = fopen(log, "w");
    }

    if (next != NULL) {
        read_next(next);
    } else if (rac4_level_known(openrac_game_start_level)
               && openrac_env_string("OPENRAC_DIRECT") != NULL) {
        s_next[s_next_count++] = (next_level){DIRECT_FRAME, openrac_game_start_level, -1};
    }

    /* Ordinary starts have no script to follow. */
    if (s_log != NULL || s_next_count > 0) {
        follow_frames();
    }
}
