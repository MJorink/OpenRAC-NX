/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The player's keys in place of the buttons in Size Matters' texts (key_caps.h). A text has a
 * button as a letter of its own, whose cell in the font's picture holds the button; every letter
 * goes through one function (seen in game code: LEVEL_01 0x0A9B58, 0x0ACF28). There a button with
 * a label is drawn as a key instead: a dark tab with a light upper edge, and on it the letters of
 * the same font, sharp at any size as the text beside it. Nothing of the game's is changed. */
#include "key_caps.h"

#include <string.h>

#include "draw.h"
#include "game_protos.h"
#include "openrac/guest.h"

/* The original (libraries.tsv). */
void func_L01_00DF82A8__game(
    unsigned int picture,
    short left,
    short top,
    short right,
    short bottom,
    unsigned short u0,
    unsigned short v0,
    unsigned short u1,
    unsigned short v1,
    unsigned int colour
);

/* The font's picture (its number), and its letters: a record for each, whose third byte is the
 * width. */
#define FONT_PICTURE RAC5_LEVEL_DATA(0x001FBDD0u)
#define FONT_LETTERS (0x01F4A740u + 0x1ACu)
/* A cell of the picture, 16 of them across, and the part of it that a capital fills. */
#define CELL 16
#define CAPITAL 10
/* The row of cells that begins with the four buttons. */
#define BUTTON_ROW 0x80

/* The longest label: two lines of five letters. */
#define LABEL_BYTES 12
/* The key's edge and the room its letters keep from it, in parts of the key's height. */
#define EDGE 0.06f
#define MARGIN 0.12f
/* How tall the letters are at most, in parts of the key: one or two of them, more, two lines. */
#define TALL 0.6f
#define SMALL 0.46f
#define TWO_LINES 0.34f

/* The colours of the edge and the tab, without their alpha; and white, as a picture's colour. */
#define EDGE_COLOUR 0x909090u
#define TAB_COLOUR 0x101010u
#define WHITE 0x808080u

/* The chip's coordinates of the picture's top left (levels/draw_2d.c). */
#define ORIGIN_X (2048.0f - RAC5_SCREEN_WIDTH / 2.0f)
#define ORIGIN_Y (2048.0f - RAC5_SCREEN_HEIGHT / 2.0f)

static char keys[RAC5_KEY_CAPS][LABEL_BYTES];

void rac5_key_labels(const char* const labels[RAC5_KEY_CAPS]) {
    memset(keys, 0, sizeof(keys));

    /* Each label, as much of it as there is room for. */
    for (int i = 0; i < RAC5_KEY_CAPS; ++i) {
        /* One without a label keeps its button. */
        if (labels[i] != NULL) {
            strncpy(keys[i], labels[i], LABEL_BYTES - 1);
        }
    }
}

int rac5_key_labels_on(void) {
    return keys[0][0] != 0;
}

/* Draws a rectangle x0, y0, x1, y1 of the game's 2D pixels in one colour; with texels u0, v0, u1,
 * v1 of the font's picture, or without a picture when they are NULL. */
static void draw_rect(const float at[4], const float texels[4], uint32_t rgba) {
    float (*const m)[4] = rac5_draw.screen;
    openrac_game_ui_item item;

    memset(&item, 0, sizeof(item));
    item.screen_width = RAC5_SCREEN_WIDTH;
    item.screen_height = RAC5_SCREEN_HEIGHT;
    item.flags = OPENRAC_UI_SHADED | (texels == NULL ? OPENRAC_UI_FLAT : 0u);

    /* The corners in the order of a strip. */
    for (int i = 0; i < 4; ++i) {
        const float x = at[i & 1 ? 2 : 0];
        const float y = at[i >> 1 ? 3 : 1];

        item.x[i] = m[0][0] * x + m[1][0] * y + m[3][0] - ORIGIN_X;
        item.y[i] = m[0][1] * x + m[1][1] * y + m[3][1] - ORIGIN_Y;
        item.rgba[i] = rgba;

        /* A letter. */
        if (texels != NULL) {
            item.u[i] = texels[i & 1 ? 2 : 0];
            item.v[i] = texels[i >> 1 ? 3 : 1];
        }
    }

    /* The font is the picture that the state has now. */
    if (texels != NULL) {
        item.image = rac5_draw.image;
    }

    rac5_draw_item(&item, 0);
}

/* The width of a letter in the font's pixels. */
static float width_of(char letter) {
    return (
        float
    )GREF(uint8_t, GREF(gaddr, FONT_LETTERS) + RAC5_LETTER_BYTES * (uint8_t)letter + 2u);
}

/* Draws `count` letters of `text` in the middle of `area`, at most `tall` high. */
static void draw_line(const char* text, int count, const float area[4], float tall, uint32_t rgba) {
    float width = 0.0f;

    /* How long it is at the font's own size. */
    for (int i = 0; i < count; ++i) {
        width += width_of(text[i]);
    }

    /* Nothing to draw, or a font without these letters. */
    if (width == 0.0f) {
        return;
    }

    /* As tall as it may be, and narrower when it is too long for the key. */
    const float room = area[2] - area[0];
    const float down = tall / CAPITAL;
    const float across = width * down > room ? room / width : down;
    const float top = 0.5f * (area[1] + area[3] - tall);
    float x = 0.5f * (area[0] + area[2] - width * across);

    /* One letter after the other. */
    for (int i = 0; i < count; ++i) {
        const uint8_t letter = (uint8_t)text[i];
        const float wide = width_of(text[i]);
        const float u = (float)(letter % CELL * CELL), v = (float)(letter / CELL * CELL);
        const float at[4] = {x, top, x + wide * across, top + tall};
        const float texels[4] = {u, v, u + wide, v + CAPITAL};

        draw_rect(at, texels, rgba);
        x = at[2];
    }
}

/* Draws a key with `label` in the rectangle `at`, with the alpha of `colour`. */
static void draw_key(const char* label, const float at[4], uint32_t colour) {
    /* The game's whole is 0xFF, the window's 0x80. */
    const uint32_t alpha = colour >> 1 & 0x7F000000u;
    const float height = at[3] - at[1];
    const float edge = EDGE * height, margin = MARGIN * height;
    const float tab[4] = {at[0] + edge, at[1] + edge, at[2], at[3]};
    const char* const second = strchr(label, '\n');
    const int first = second != NULL ? (int)(second - label) : (int)strlen(label);
    const float middle = 0.5f * (at[1] + at[3]);

    draw_rect(at, NULL, alpha | EDGE_COLOUR);
    draw_rect(tab, NULL, alpha | TAB_COLOUR);

    /* One line. */
    if (second == NULL) {
        const float area[4] = {at[0] + margin, at[1], at[2] - 0.5f * margin, at[3]};

        draw_line(label, first, area, height * (first <= 2 ? TALL : SMALL), alpha | WHITE);
        return;
    }

    const float upper[4] = {at[0] + margin, at[1] + edge, at[2] - 0.5f * margin, middle};
    const float lower[4] = {at[0] + margin, middle, at[2] - 0.5f * margin, at[3] - edge};

    draw_line(label, first, upper, height * TWO_LINES, alpha | WHITE);
    draw_line(second + 1, (int)strlen(second + 1), lower, height * TWO_LINES, alpha | WHITE);
}

int rac5_draw_key(
    unsigned int picture, const float at[4], unsigned int u, unsigned int v, uint32_t colour
) {
    const unsigned int button = u / CELL;

    /* A letter, a picture, or a button that has no key now. */
    if (!rac5_draw_native() || v != BUTTON_ROW || u % CELL != 0 || button >= RAC5_KEY_CAPS
        || keys[button][0] == '\0' || picture != GREF(uint32_t, FONT_PICTURE)) {
        return 0;
    }

    /* The letters are taken from the picture that the button was in. */
    func_L01_00DEE2A0(picture);
    draw_key(keys[button], at, colour);

    return 1;
}

/* rac5DrawLetter, LEVEL_01 + 0x0ACF28: draws the part u0, v0, u1, v1 of a picture in a rectangle: a
 * letter of a text, or a picture of the menus. */
void func_L01_00DF82A8(
    unsigned int picture,
    short left,
    short top,
    short right,
    short bottom,
    unsigned short u0,
    unsigned short v0,
    unsigned short u1,
    unsigned short v1,
    unsigned int colour
) {
    const float at[4] = {(float)left, (float)top, (float)right, (float)bottom};

    /* A button of the font that has a key now is that key. */
    if (!rac5_draw_key(picture, at, u0, v0, colour)) {
        func_L01_00DF82A8__game(picture, left, top, right, bottom, u0, v0, u1, v1, colour);
    }
}
