/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What stands behind the multiplayer menus, over the whole window, however wide. The disc has nothing
 * there: 0x00707C28 sets the clear colour to black, and 0x00707F28 clears the frame and draws the
 * page's panel alone. So this is the port's addition, one for the disc's own pages and for the online
 * screens, and behind a match that waits for its players. s_look is the one place that says which;
 * OPENRAC_RAC4_BACKDROP tries another. */
#include "menu_backdrop.h"

#include <stdlib.h>
#include <string.h>

#include "draw_state.h"
#include "mp_front_live.h"
#include "openrac/frame.h"
#include "openrac/guest.h"
#include "openrac/host_env.h"
#include "rac4_game.h"
#include "views.h"

enum look {
    LOOK_BLACK, /* as the disc */
    LOOK_ARENA, /* the arena of the title, dark and out of focus */
    LOOK_RED    /* the menus' red picture, which the disc has but no program loads */
};

static enum look s_look = LOOK_RED;
/* GAME SCORE stands on the last view of the match instead, darkened as under the pause menu. */
static int s_score_on_match = 1;

#define BACKDROP 0x52340013u
#define LAST_VIEW 0x52340014u
#define PLAIN 0x80u
/* A match that waits for its players (MODE_ASSEMBLE) is black for some seconds, then says so on black.
 * The menus' picture comes up behind that; not in the moment it takes when all are there. */
#define WAIT_BLACK 60 /* frames */
#define WAIT_RISE 60
/* What the shade leaves of a colour. */
#define DARKENED (0x80000000u | (PLAIN - (RAC4_SCORE_SHADE >> 24)) * 0x010101u)

#define ARENA_MAP 0
#define ARENA_SIDE 256
#define ARENA_SOFT 5 /* how far a pass of the blur reaches, in pixels, and how many there are */
#define ARENA_PASSES 3
#define ARENA_CUT 24 /* rows left out above and below: the photo's own black edge */
#define ARENA_ROWS (ARENA_SIDE - 2 * ARENA_CUT)

/* The disc's table of contents: the menus' pictures. */
#define CONTENTS 0x001C2040u
#define MENU_START (CONTENTS + 0xB444u)
#define MENU_RED (CONTENTS + 0xBAF8u)
#define RED_SIDE 256
#define RED_HEADER 0x20u
#define PALETTE_BYTES 0x400u
#define RED_FORMAT 0x13u /* 256 colours */

static int s_due, s_score; /* the next clear is a menu's, of GAME SCORE */
static int s_ready, s_kept;
static unsigned s_program;

/* The map's program and panel, kept on the game thread until level zero draws its scores. */
static unsigned s_panel_program;
static openrac_ui_quad s_panel;

void rac4_menu_keep_panel(const openrac_ui_quad* panel) {
    const unsigned program = rac4_program_loads();

    /* The picture and its rectangle stay fixed throughout the match. */
    if (program == s_panel_program) {
        return;
    }

    const openrac_game_ui_image* image = &panel->image;
    const uint32_t pixels = (uint32_t)image->width * image->height;
    uint32_t bytes;
    const gaddr room = openrac_front_image_room(&bytes);

    /* Only a complete eight-bit panel fits in the reserved part of the picture room. */
    if (image->bits != 8 || pixels > RAC4_PANEL_BYTES - PALETTE_BYTES || bytes < RAC4_PANEL_BYTES
        || image->pixels > openrac_guest_ram_size - pixels
        || image->palette > openrac_guest_ram_size - PALETTE_BYTES) {
        return;
    }

    /* Level zero replaces the map's memory before the score page opens. */
    s_panel_program = program;
    s_panel = *panel;
    s_panel.image.palette = room + bytes - RAC4_PANEL_BYTES;
    s_panel.image.pixels = s_panel.image.palette + PALETTE_BYTES;
    openrac_front_hand_over(s_panel.image.palette, G(image->palette), PALETTE_BYTES);
    openrac_front_hand_over(s_panel.image.pixels, G(image->pixels), pixels);
    s_panel.flags = OPENRAC_UI_SHADED;

    /* The score darkens all four corners by the same amount as the views. */
    for (unsigned n = 0; n < 4; ++n) {
        s_panel.rgba[n] = DARKENED;
    }
}

/* One pass of the blur along `count` lines of `length` pixels, `step` bytes from one to the next, the
 * ends repeated. */
static void soften(uint8_t* rgba, int length, int step, int count, int line_step) {
    uint8_t line[ARENA_SIDE];

    for (int n = 0; n < count; n++) {
        for (int k = 0; k < 3; k++) {
            uint8_t* const p = rgba + n * line_step + k;

            for (int i = 0; i < length; i++) {
                int sum = 0;

                for (int d = -ARENA_SOFT; d <= ARENA_SOFT; d++) {
                    const int at = i + d < 0 ? 0 : i + d >= length ? length - 1 : i + d;

                    sum += p[at * step];
                }

                line[i] = (uint8_t)(sum / (2 * ARENA_SOFT + 1));
            }

            for (int i = 0; i < length; i++) {
                p[i * step] = line[i];
            }
        }
    }
}

static int make_arena(void) {
    /* How bright each channel is at the top and at the bottom, 0x80 for as the photo. */
    static const int TOP[3] = {0xA0, 0x90, 0xA0}, BOTTOM[3] = {0x38, 0x2C, 0x38};
    static uint8_t rgba[4 * ARENA_SIDE * ARENA_SIDE];

    if (!rac4_front_photo_pixels(ARENA_MAP, ARENA_SIDE, rgba)) {
        return 0;
    }

    uint8_t* const first = rgba + 4 * ARENA_SIDE * ARENA_CUT;

    for (int pass = 0; pass < ARENA_PASSES; pass++) {
        soften(first, ARENA_SIDE, 4, ARENA_ROWS, 4 * ARENA_SIDE);
        soften(first, ARENA_ROWS, 4 * ARENA_SIDE, ARENA_SIDE, 4);
    }

    for (int y = 0; y < ARENA_ROWS; y++) {
        for (int x = 0; x < ARENA_SIDE; x++) {
            for (int k = 0; k < 3; k++) {
                uint8_t* const p = &first[4 * (y * ARENA_SIDE + x) + k];
                const int light = TOP[k] + (BOTTOM[k] - TOP[k]) * y / (ARENA_ROWS - 1);
                const int lit = *p * light / 0x80;

                *p = (uint8_t)(lit < 255 ? lit : 255);
            }
        }
    }

    openrac_frame_picture_set(BACKDROP, first, ARENA_SIDE, ARENA_ROWS);

    return 1;
}

static int make_red(void) {
    static uint8_t rgba[4 * RED_SIDE * RED_SIDE];

    uint8_t* const file = rac4_front_read_file(
        MENU_START, MENU_RED, RED_HEADER + PALETTE_BYTES + RED_SIDE * RED_SIDE
    );
    uint32_t head[3] = {0, 0, 0};

    if (file == NULL) {
        return 0;
    }

    memcpy(head, file + 8, sizeof head);

    const int known = memcmp(file, "2FIP", 4) == 0 && head[0] == RED_SIDE && head[1] == RED_SIDE
                      && head[2] == RED_FORMAT;

    for (int n = 0; known && n < RED_SIDE * RED_SIDE; n++) {
        const unsigned index = file[RED_HEADER + PALETTE_BYTES + n];
        /* The console's order of a palette: the middle two rows of eight of each 32 change places. */
        const unsigned at = (index & ~0x18u) | (index & 0x08u) << 1 | (index & 0x10u) >> 1;

        memcpy(&rgba[4 * n], file + RED_HEADER + 4u * at, 3);
        rgba[4 * n + 3] = 0x80;
    }

    free(file);

    if (known) {
        openrac_frame_picture_set(BACKDROP, rgba, RED_SIDE, RED_SIDE);
    }

    return known;
}

static void read_look(void) {
    const char* const v = openrac_env_string("OPENRAC_RAC4_BACKDROP");

    if (v == NULL) {
        return;
    }

    if (strstr(v, "black") != NULL) {
        s_look = LOOK_BLACK;
    } else if (strstr(v, "red") != NULL) {
        s_look = LOOK_RED;
    } else if (strstr(v, "arena") != NULL) {
        s_look = LOOK_ARENA;
    }

    s_score_on_match = strstr(v, "match") != NULL;
}

/* Draws the menus' picture at brightness `level` (0x80 for as it is). */
static void draw_backdrop(int score, uint32_t level) {
    static int asked;

    if (!asked) {
        asked = 1;
        read_look();
    }

    /* A match may have been played since: its last view is another. */
    if (s_program != rac4_program_loads()) {
        s_program = rac4_program_loads();
        s_ready = 0;
        s_kept = 0;
    }

    if (!s_ready) {
        s_ready = 1 + (s_look == LOOK_ARENA ? make_arena() : s_look == LOOK_RED ? make_red() : 0);
    }

    if (s_ready == 2) {
        openrac_frame_picture(
            BACKDROP,
            NULL,
            0x80000000u | level * 0x010101u,
            OPENRAC_BLEND_OPAQUE | OPENRAC_PICTURE_WHOLE
        );
    }

    /* Before the first level there is no match to look back at. */
    if (!score || !s_score_on_match || s_program < 2) {
        return;
    }

    if (!s_kept) {
        s_kept = 1;
        openrac_frame_snapshot_world(LAST_VIEW);
    }

    openrac_frame_picture(LAST_VIEW, NULL, DARKENED, OPENRAC_BLEND_OPAQUE | OPENRAC_PICTURE_WHOLE);

    /* The retained world has the players' views alone. The panel followed them in the HUD pass. */
    if (s_panel_program + 1 == s_program) {
        rac4_wide(1);
        rac4_draw_panel(&s_panel);
        rac4_wide(0);
    }
}

void rac4_menu_backdrop_draw(void) {
    draw_backdrop(0, PLAIN);
}

void rac4_menu_backdrop_next(int score) {
    s_due = 1;
    s_score = score;
}

static int s_waited; /* frames the match has waited for its players, black */

void rac4_menu_cleared(void) {
    if (GREF(int32_t, GAME_MODE) != MODE_ASSEMBLE) {
        s_waited = 0;
    }

    if (s_due) {
        s_due = 0;
        draw_backdrop(s_score, PLAIN);
    }
}

void rac4_menu_covered(void) {
    /* A full cover can also precede the first page on either trip. */
    if (GREF(int32_t, GAME_MODE) == MODE_LOADING) {
        rac4_front_waiting();
        return;
    }

    /* In play even the first fade belongs to the game. */
    if (GREF(int32_t, GAME_MODE) != MODE_ASSEMBLE) {
        return;
    }

    /* The online page spans the initial black and the rise of the waiting screen. */
    if (++s_waited <= WAIT_BLACK + WAIT_RISE && rac4_front_waiting()) {
        return;
    }

    /* The disc draws its waiting text over this background. */
    if (s_waited > WAIT_BLACK) {
        const int up = s_waited - WAIT_BLACK;

        draw_backdrop(0, up < WAIT_RISE ? PLAIN * (uint32_t)up / WAIT_RISE : PLAIN);
    }
}
