/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked's fonts and its menus' selected row for the mouse (menu_font.h), as Up Your Arsenal's
 * (rac3-pal/host/menu_font.c). That game's rows are found by the box behind the selected one; this
 * one keeps the box itself: four selection frames a player and four over all players, each moving
 * from where it was to the row chosen (0x0049BFC0 sets one, 0x0049BAB0 draws it).
 */
#include "menu_font.h"

#include <string.h>

#include "../../common/lib/ee_number.h"
#include "draw_state.h"
#include "rac4_game.h"

/* The font in use: its glyphs, two words each. */
#define FONT_GLYPHS 0x0021DE8Cu
/* The selection frames: whether the shared ones are up, theirs, and the first player's. */
#define SHARED_UP 0x00306F28u
#define SHARED_FRAMES 0x00306F2Cu
#define PLAYER_FRAMES 0x003070D8u
#define FRAMES 4
#define FRAME_BYTES 0x34u
/* A frame: the way left to go (x, y, width, height), where it started, and how strongly it shows.
 * The places are middles, in parts of the player's view. */
#define FRAME_WAY 0x04u
#define FRAME_START 0x14u
#define FRAME_WANTED 0x24u
#define FRAME_SHOWN 0x28u

static int is_glyph(int u, int v, uint32_t code) {
    const gaddr glyphs = RAC4_WORD(gaddr, FONT_GLYPHS);

    /* No font yet. */
    if (glyphs == 0 || glyphs >= GUEST_RAM_SIZE - 0x1000u) {
        return 0;
    }

    return (int)((GREF(uint32_t, glyphs + 8u * code) >> 16) & 0x1FFu) == u
           && (int)(GREF(uint32_t, glyphs + 8u * code + 4u) & 0x1FFu) == v;
}

const openrac_menu_font rac4_menu_font = {.is_glyph = is_glyph, .two_bytes = 0x80};

void openrac_rac4_menu_screen(float* width, float* height) {
    int w, h;

    rac4_screen_size(&w, &h);
    *width = (float)w;
    *height = (float)h;
}

int openrac_rac4_menu_bar(float bar[4]) {
    const int shared = RAC4_WORD(int32_t, SHARED_UP) != 0;
    const gaddr frames = OPENRAC_DATA(shared ? SHARED_FRAMES : PLAYER_FRAMES);
    float screen[2];

    openrac_rac4_menu_screen(&screen[0], &screen[1]);

    /* A message keeps the list visible but takes input on the last frame (seen in game code:
     * ui_message_box_open). */
    const int message = !shared && RAC4_WORD(uint8_t, OPENRAC_PLAYER_MESSAGE);
    const gaddr first = message ? FRAMES - 1 : 0;

    /* Otherwise use the first visible column. */
    for (gaddr i = first; i < FRAMES; ++i) {
        const gaddr frame = frames + i * FRAME_BYTES;
        float to[4];

        if (GREF(uint8_t, frame + FRAME_WANTED) == 0 || GREF(float, frame + FRAME_SHOWN) <= 0.0f) {
            continue;
        }

        for (gaddr k = 0; k < 4; ++k) {
            to[k] = openrac_ee_number(GREF(float, frame + FRAME_START + 4u * k)) +
                    openrac_ee_number(GREF(float, frame + FRAME_WAY + 4u * k));
        }

        /* Middle and size to the four sides. */
        for (int k = 0; k < 2; ++k) {
            bar[k] = (to[k] - 0.5f * to[k + 2]) * screen[k];
            bar[k + 2] = (to[k] + 0.5f * to[k + 2]) * screen[k];
        }

        return bar[2] > bar[0] && bar[3] > bar[1];
    }

    return 0;
}

void func_00497AE0__game(
    unsigned track, unsigned fill, unsigned way, float value, float margin
);
/* Where an element lies: left, top, right, bottom in parts of the view. */
int func_00505118(unsigned element, int left, int top, int right, int bottom);

static openrac_rac4_menu_slider s_sliders[OPENRAC_RAC4_SLIDERS_MAX];
static int s_slider_count;

/* Keeps `slider` in place of an older one at the same track, or of the oldest. */
static void keep_slider(const openrac_rac4_menu_slider* slider) {
    int at = 0;

    while (at < s_slider_count && memcmp(&s_sliders[at], slider, 4 * sizeof(float)) != 0) {
        ++at;
    }

    if (at == OPENRAC_RAC4_SLIDERS_MAX) {
        at = 0;
    } else if (at == s_slider_count) {
        s_sliders[s_slider_count++] = *slider;
        return;
    }

    memmove(&s_sliders[at], &s_sliders[at + 1], sizeof s_sliders[0] * (size_t)(s_slider_count - 1 - at));
    s_sliders[s_slider_count - 1] = *slider;
}

/* 0x00497AE0: fills the bar `fill` over `track` to `value`; way 0 is from the left, the sliders'. */
void func_00497AE0(unsigned track, unsigned fill, unsigned way, float value, float margin) {
    func_00497AE0__game(track, fill, way, value, margin);

    if (way != 0) {
        return;
    }

    GFRAME(words, 16);
    func_00505118(track, (int)words, (int)words + 4, (int)words + 8, (int)words + 12);

    openrac_rac4_menu_slider slider;
    float part[4], width, height;

    memcpy(part, G(words), sizeof part);
    openrac_rac4_menu_screen(&width, &height);
    slider.x0 = part[0] * width;
    slider.y0 = part[1] * height;
    slider.x1 = part[2] * width;
    slider.y1 = part[3] * height;
    slider.value = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
    keep_slider(&slider);
}

int openrac_rac4_menu_sliders(openrac_rac4_menu_slider out[OPENRAC_RAC4_SLIDERS_MAX]) {
    memcpy(out, s_sliders, sizeof s_sliders);

    return s_slider_count;
}
