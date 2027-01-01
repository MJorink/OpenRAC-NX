/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked: the settings its drawing is made with (libraries.tsv).
 *
 * The game sets one thing at a time (0x004E7990: a name and a word), or names one of its prepared
 * settings (the blends of 0x0044D2B8, the wraps of 0x0044D6D0, a view's of 0x00448788). Each is
 * read into native values where the game makes it (common/lib/ui_state.h), and a quad of the 2D
 * layer takes what holds then. The single settings and the cut go nowhere else: the port sends no
 * list.
 *
 * Every program carries these routines, the same code (config/us/functions.tsv), so one
 * replacement serves the front end and every level.
 */
#include "draw_state.h"

#include <string.h>

#include "../../common/lib/render_panel.h"
#include "../../common/lib/ui_state.h"
#include "openrac/frame.h"

/* The display list's write pointer (seen in game code: every packet's routine). */
#define LIST_CURSOR 0x00221E20u
/* The view: its width, height, centre and the offset of what is drawn (0x00449E98 reads +0x10). */
#define VIEW 0x001D3F40u
/* The frame block's halfwords: the screen's width and height (0x004E7A70 cuts to them). */
#define SCREEN_WIDTH (0x00206A40u + 0x150u)
#define SCREEN_HEIGHT (0x00206A40u + 0x152u)

/* The tests by the game's name, and its word for none. */
#define TESTS 0x47u
#define TESTS_NONE 0x30000u

enum {
    SCREEN_MIN = 64,
    SCREEN_MAX = 1024,
    /* The middle of the console's 4096 x 4096 drawing window, where the screen is centred. */
    WINDOW_MIDDLE = 0x800,
};

void rac4_screen_size(int* width, int* height) {
    *width = RAC4_WORD(int16_t, SCREEN_WIDTH);
    *height = RAC4_WORD(int16_t, SCREEN_HEIGHT);

    /* Before the game has set its screen up, the size it will have. */
    if (*width < SCREEN_MIN || *width > SCREEN_MAX || *height < SCREEN_MIN
        || *height > SCREEN_MAX) {
        *width = 512;
        *height = 416;
    }
}

int rac4_offset_x(void) {
    return RAC4_WORD(int32_t, VIEW + 0x10u);
}

int rac4_offset_y(void) {
    return RAC4_WORD(int32_t, VIEW + 0x14u);
}

void rac4_from_chip(int x, int y, float* out_x, float* out_y) {
    int width, height;

    rac4_screen_size(&width, &height);
    *out_x = (float)(x - ((WINDOW_MIDDLE - (width >> 1)) << 4)) / 16.0f;
    *out_y = (float)(y - ((WINDOW_MIDDLE - (height >> 1)) << 4)) / 16.0f;
}

/* The shared layer's question for the game's screen. */
static void screen(float* width, float* height) {
    int w, h;

    rac4_screen_size(&w, &h);
    *width = (float)w;
    *height = (float)h;
}

static const openrac_ui_adapter kAdapter = {screen, NULL, NULL};

void rac4_ui_install(void) {
    static int installed;
    int width, height;

    /* The adapter is kept, not copied: once is enough. */
    if (!installed) {
        installed = 1;
        openrac_ui_set_adapter(&kAdapter);
    }

    /* The fills, cuts and pictures are in the same screen's pixels. */
    rac4_screen_size(&width, &height);
    openrac_frame_screen((float)width, (float)height);
}

int rac4_blend(void) {
    const openrac_material* m = &openrac_ui_state_now()->material;

    /* The source is added, taken away, or only darkens; anything else is the usual mix. */
    if (m->source_k == 1 && m->dest_k == 0 && m->dest_m == 1) {
        return OPENRAC_BLEND_ADD;
    }

    if (m->source_k == -1 && m->dest_k == 0 && m->dest_m == 1) {
        return OPENRAC_BLEND_SUBTRACT;
    }

    if (m->source_k == 0 && m->source_m == 0 && m->dest_k == -1 && m->dest_m == 1) {
        return OPENRAC_BLEND_MULTIPLY;
    }

    return OPENRAC_BLEND_MIX;
}

uint32_t rac4_quad_flags(int textured) {
    const openrac_material* m = &openrac_ui_state_now()->material;
    uint32_t flags = 0;

    /* A group of the interface that masks (0x0050CE70, its flag 2) draws its children with no
     * colour written, then the rest is drawn where they are not. */
    if (m->writes == 0) {
        flags |= OPENRAC_UI_SHAPE;
    } else if (m->depth_test == OPENRAC_MATERIAL_DEPTH_NEARER) {
        flags |= OPENRAC_UI_OUTSIDE;
    }

    if (rac4_blend() == OPENRAC_BLEND_ADD) {
        flags |= OPENRAC_UI_ADD;
    }

    /* An image repeats when the game's wrap says so both ways. */
    if (textured && (m->flags & OPENRAC_MATERIAL_REPEAT_S) != 0
        && (m->flags & OPENRAC_MATERIAL_REPEAT_T) != 0) {
        flags |= OPENRAC_UI_REPEAT;
    }

    return flags;
}

/* The cut in effect, first and last column, then first and last line. */
static uint16_t s_cut[4];
static int s_cut_set;

/* Whether the cut in effect is no cut: the whole screen, which a wide window goes past. */
static int cut_whole(void) {
    int width, height;

    rac4_screen_size(&width, &height);

    /* None set yet, or all of the screen. */
    return !s_cut_set
           || (s_cut[0] == 0 && s_cut[2] == 0 && s_cut[1] + 1 >= width && s_cut[3] + 1 >= height);
}

void rac4_cut_to(const float rect[4]) {
    float cut[4] = {
        (float)s_cut[0], (float)s_cut[2], (float)(s_cut[1] + 1), (float)(s_cut[3] + 1)
    };

    if (cut_whole()) {
        openrac_ui_scissor(rect);
        return;
    }

    for (int i = 0; rect != NULL && i < 2; ++i) {
        cut[i] = rect[i] > cut[i] ? rect[i] : cut[i];
        cut[i + 2] = rect[i + 2] < cut[i + 2] ? rect[i + 2] : cut[i + 2];
        /* Nothing left of it: an empty cut, not a turned one. */
        cut[i + 2] = cut[i + 2] < cut[i] ? cut[i] : cut[i + 2];
    }

    openrac_ui_scissor(cut);
}

/* Records the cut when what the game set last changed it: columns and lines `cut` holds, the last
 * of each drawn too. */
static void follow_cut(int explicit_cut) {
    const uint16_t* cut = openrac_ui_state_now()->scissor;

    /* The initial zeroes mean no cut until the game explicitly selects pixel (0, 0). */
    if ((s_cut_set || !explicit_cut) && memcmp(cut, s_cut, sizeof s_cut) == 0) {
        return;
    }

    memcpy(s_cut, cut, sizeof s_cut);
    s_cut_set = 1;

    rac4_ui_install();
    rac4_cut_to(NULL);
}

/* 0x004E7990: one setting, by the game's name for it. */
void func_004E7990(int name, unsigned long long word, int unused) {
    (void)unused;
    openrac_ui_state_set((uint32_t)name, word);
    follow_cut(name == 0x40);
}

/* 0x004E7A70: the cut, columns x0 to x1 and lines y0 to y1, kept within the screen. */
void func_004E7A70(int x0, int x1, int y0, int y1) {
    int width, height;

    rac4_screen_size(&width, &height);
    x1 = x1 > width - 1 ? width - 1 : x1;
    y1 = y1 > height - 1 ? height - 1 : y1;
    x0 = x0 < 0 ? 0 : x0;
    y0 = y0 < 0 ? 0 : y0;

    /* A cut that ends before the screen starts leaves nothing: the first pixel, as an empty one. */
    x1 = x1 < 0 ? 0 : x1;
    y1 = y1 < 0 ? 0 : y1;
    openrac_ui_state_set(
        0x40u,
        (uint64_t)x0 | ((uint64_t)x1 << 16) | ((uint64_t)y0 << 32) | ((uint64_t)y1 << 48)
    );
    follow_cut(1);
}

/* A routine of the game that names prepared settings: it runs, and what it named is taken. */
#define PREPARED(name, parameters, arguments)                                                      \
    void name##__game parameters;                                                                  \
    void name parameters {                                                                         \
        const gaddr before = RAC4_WORD(gaddr, LIST_CURSOR);                                        \
                                                                                                   \
        name##__game arguments;                                                                    \
        openrac_ui_state_sent(before, RAC4_WORD(gaddr, LIST_CURSOR));                              \
        follow_cut(0);                                                                             \
    }

/* A frame's first settings: the view's cut and fog. */
PREPARED(func_00448788, (void), ())
/* The effects' pass begins: every setting an effect relies on, which the game then takes for set
 * (0x00239540) and does not send again for an effect that wants the same. */
PREPARED(func_0044CFE8, (gaddr known), (known))
/* The usual depth buffer and filter, when others were set. */
PREPARED(func_0044D1B8, (gaddr a), (a))
PREPARED(func_0044D238, (gaddr a), (a))
/* The levels' copies of the two, which have names of their own. */
PREPARED(func_L00_005B5040, (gaddr a), (a))
PREPARED(func_L00_005B50C0, (gaddr a), (a))
/* The blend by its number, the wrap by its own. */
PREPARED(func_0044D2B8, (gaddr a, int blend, int wrap, int b), (a, blend, wrap, b))
PREPARED(func_0044D6D0, (gaddr a, int wrap), (a, wrap))

void rac4_whole_screen(void) {
    int width, height;

    rac4_screen_size(&width, &height);
    func_004E7A70(0, width - 1, 0, height - 1);
}

void rac4_draw_everywhere(void) {
    openrac_ui_state_set(TESTS, TESTS_NONE);
}

void rac4_after_copy(void) {
    /* The copy's own (0x0020BF10): untested, its image held at the edges, filtered. */
    openrac_ui_state_set(TESTS, TESTS_NONE);
    openrac_ui_state_set(0x08u, 0x5u);
    openrac_ui_state_set(0x14u, 0x100000261ull);
    /* What it leaves for the drawing after it (0x003D9F40): the usual tests and blend. */
    openrac_ui_state_set(TESTS, 0x5360Bu);
    openrac_ui_state_set(0x42u, 0x44u);
}

/* 0x00459430: the frame's drawing environment, the whole screen again. 0x004588D0 makes it once: the
 * console's buffers, which the window stands for here, the cut, colour and depth written, and a
 * test that draws only nearer than what is there. The blend is not part of it. A panel drawn into
 * until now (render_panel.c) ends. */
void func_00459430(void) {
    openrac_panel_close(0);
    rac4_whole_screen();
    openrac_ui_state_set(TESTS, 0x70000u);
    openrac_ui_state_set(0x4Cu, 0);
    openrac_ui_state_set(0x4Eu, 0x01000000u);
}
