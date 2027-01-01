/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * The player's keys replace button icons in Deadlocked's texts and sprites. The other games paint
 * over the font's picture (common/key_prompts.h). That does not carry over: this game's
 * icons are all in one tiled picture with a palette for each, with no empty tab among them to letter.
 * So the key is drawn where the icon was, a dark tab with a light upper edge like the shoulder
 * buttons', lettered with the glyphs of the font in use, sharp at any size as the text beside it.
 * Nothing of the game's is changed.
 */
#include <math.h>
#include <string.h>

#include "draw_state.h"
#include "menu_font.h"
#include "openrac/frame.h"
#include "openrac/ui.h"
#include "textures.h"

/* The font in use: its header (+0x10 a page's picture and palette, +0x40 the pictures' formats, +0x50
 * their sizes) and glyphs, and the places of its pictures and palettes. */
#define FONT_HEADER 0x0021DE88u
#define FONT_GLYPHS 0x0021DE8Cu
#define FONT_PICTURES 0x0021ECE4u
#define FONT_PALETTES 0x0021ECE8u
/* The longest label: two lines of five letters. */
#define LABEL_BYTES 12
/* A short name can use the tallest letters. */
#define SHORT_NAME 2
/* The key's edge and the room its letters keep from it, in parts of the key's height. */
#define EDGE 0.06f
#define MARGIN 0.14f
/* The most a letter is as tall as, in parts of the key: one line of one or two letters, else. */
#define TALL 0.62f
#define SMALL 0.46f
#define TWO_LINES 0.34f

unsigned long long func_00449350(int picture, int palette, int width, int height, int format);

static char s_labels[RAC4_ICONS][LABEL_BYTES];

void openrac_rac4_key_icons(const char* const labels[RAC4_ICONS]) {
    memset(s_labels, 0, sizeof s_labels);

    for (int i = 0; labels != NULL && i < RAC4_ICONS; ++i) {
        if (labels[i] != NULL) {
            strncpy(s_labels[i], labels[i], LABEL_BYTES - 1);
        }
    }
}

/* A box of one colour. */
static void box(float x0, float y0, float x1, float y1, uint32_t rgba) {
    const float rect[4] = {x0, y0, x1, y1};
    const uint32_t colours[4] = {rgba, rgba, rgba, rgba};

    openrac_ui_draw_rect(NULL, rect, NULL, colours, OPENRAC_UI_FLAT | rac4_quad_flags(0));
}

/* The glyph of a letter: its cell in its page's picture. */
typedef struct {
    int page, u, v, w, h;
    float rise; /* The cell's top relative to a line, in texels. */
} letter_cell;

/* Reads a letter or button from the current font (seen in game code: func_00454A70). */
static letter_cell letter(char c) {
    const gaddr glyph = RAC4_WORD(gaddr, FONT_GLYPHS) + 8u * (uint8_t)c;
    const uint32_t place = GREF(uint32_t, glyph), size = GREF(uint32_t, glyph + 4u);

    return (letter_cell){
        (int)(place & 0xFu),
        (int)((place >> 16) & 0x1FFu),
        (int)(size & 0x1FFu),
        (int)((size >> 23) & 0x3Fu),
        (int)((size >> 17) & 0x3Fu),
        (float)(int8_t)(size >> 9) / 4.0f /* Quarter pixels, as in front_glyph. */
    };
}

/* Returns the handle of a font page, including its palette (seen in game code: func_00454A70). */
static uint64_t page_texture(int page) {
    const gaddr font = RAC4_WORD(gaddr, FONT_HEADER);
    const gaddr pictures = RAC4_WORD(gaddr, FONT_PICTURES);
    const gaddr palettes = RAC4_WORD(gaddr, FONT_PALETTES);

    /* Sprites can precede the font upload. Its header and two tables have 16 slots each
     * (seen in game code: func_00454060). */
    if (!font || font > GUEST_RAM_SIZE - 0x90u || !pictures || pictures > GUEST_RAM_SIZE - 0x40u
        || !palettes || palettes > GUEST_RAM_SIZE - 0x40u) {
        return 0;
    }

    const gaddr image = GREF(uint8_t, font + 0x10u + 2u * (gaddr)page);
    const gaddr palette = GREF(uint8_t, font + 0x11u + 2u * (gaddr)page);

    /* Both indices must fit those tables. */
    if (image >= 16 || palette >= 16) {
        return 0;
    }

    return func_00449350(
        GREF(int32_t, pictures + 4u * image),
        GREF(int32_t, palettes + 4u * palette),
        GREF(int16_t, font + 0x50u + 4u * image),
        GREF(int16_t, font + 0x52u + 4u * image),
        GREF(uint8_t, font + 0x40u + image)
    );
}

/* Looks up the page once for measuring and drawing. Returns zero for a missing glyph. */
static int read_letter(letter_cell cell, openrac_ui_glyph* glyph, float ink[4]) {
    /* A missing letter has no page to look up. */
    if (!cell.w || !cell.h) {
        return 0;
    }

    const uint64_t texture = page_texture(cell.page);

    /* The font has to have sent this page. */
    if (!texture || !rac4_texture_image(texture, &glyph->page)) {
        return 0;
    }

    glyph->cell[0] = (float)cell.u;
    glyph->cell[1] = (float)cell.v;
    glyph->cell[2] = (float)(cell.u + cell.w);
    glyph->cell[3] = (float)(cell.v + cell.h);

    return openrac_frame_glyph_ink(&glyph->page, glyph->cell, ink);
}

/* Draws a letter under the same mask as its key. Only rectangles carry the mask flags. */
static void draw_letter(openrac_ui_glyph* glyph) {
    const uint32_t flags = rac4_quad_flags(1);

    /* A masked print uses the page's texels directly, like draw_cell in ui2d.c. */
    if ((flags & (OPENRAC_UI_SHAPE | OPENRAC_UI_OUTSIDE)) != 0) {
        openrac_ui_draw_rect(&glyph->page, glyph->rect, glyph->cell, glyph->rgba, flags);
        return;
    }

    openrac_ui_draw_glyph(glyph);
}

/* One line of glyphs, placed relative to the middle of its ink. */
typedef struct {
    openrac_ui_glyph* letters; /* Its part of the label, owned by the caller. */
    int used;                  /* Visible letters. */
    float height;              /* Height of the fitted ink. */
    float centre_x, centre_y;  /* Midpoint in font texels. */
    float scale_x, scale_y;    /* From texels to the key's coordinates. */
} key_line;

/* Fits a complete line before drawing any part of the key. */
static int fit_line(key_line* line, const char* text, int count, float room, float tall) {
    float pen = 0.0f, height = 1.0f;
    float left = INFINITY, top = INFINITY, right = -INFINITY, bottom = -INFINITY;

    /* Keep the letters on a common baseline and measure only what shows. */
    for (int i = 0; i < count; ++i) {
        const letter_cell cell = letter(text[i]);
        openrac_ui_glyph* glyph = &line->letters[line->used];
        float ink[4];

        /* A space advances the pen without adding ink. */
        if (text[i] == ' ') {
            pen += (float)cell.w;
            continue;
        }

        /* A partial key name could name a different key. */
        if (!read_letter(cell, glyph, ink)) {
            return 0;
        }

        glyph->rect[0] = pen;
        glyph->rect[1] = cell.rise;
        glyph->rect[2] = pen + (float)cell.w;
        glyph->rect[3] = cell.rise + (float)cell.h;
        left = fminf(left, pen + ink[0]);
        top = fminf(top, cell.rise + ink[1]);
        right = fmaxf(right, pen + ink[2]);
        bottom = fmaxf(bottom, cell.rise + ink[3]);
        height = fmaxf(height, (float)cell.h);
        ++line->used;
        pen += (float)cell.w;
    }

    /* A blank line has no centre. */
    if (!line->used) {
        return 0;
    }

    /* Narrow long lines to fit between the two margins. */
    line->centre_x = (left + right) * 0.5f;
    line->centre_y = (top + bottom) * 0.5f;
    line->scale_y = tall / fmaxf(height, bottom - top);
    line->scale_x = fminf(line->scale_y, room / (right - left));
    line->height = (bottom - top) * line->scale_y;

    return 1;
}

/* Draws the fitted line with its ink centred at (x, y). */
static void draw_line(key_line* line, float x, float y, uint32_t rgba) {
    /* The print's colour and position apply to the whole line. */
    for (int i = 0; i < line->used; ++i) {
        openrac_ui_glyph* glyph = &line->letters[i];

        /* Move both corners into screen coordinates. */
        for (int j = 0; j < 4; j += 2) {
            glyph->rect[j] = x + (glyph->rect[j] - line->centre_x) * line->scale_x;
            glyph->rect[j + 1] = y + (glyph->rect[j + 1] - line->centre_y) * line->scale_y;
            glyph->rgba[j] = glyph->rgba[j + 1] = rgba;
        }

        draw_letter(glyph);
    }
}

/* Finds a bound button by its complete cell. Other sprites can share its texture coordinates. */
static const char* button_label(uint64_t texture, const float cell[4], float* rise) {
    const gaddr glyphs = RAC4_WORD(gaddr, FONT_GLYPHS);

    /* Each one-byte code in a label or a button selects two words. */
    if (!glyphs || glyphs > GUEST_RAM_SIZE - 8u * (UINT8_MAX + 1u)) {
        return NULL;
    }

    /* Only bound buttons can replace the picture. */
    for (int i = 0; i < RAC4_ICONS; ++i) {
        /* An empty label keeps the pad icon. */
        if (s_labels[i][0] == '\0') {
            continue;
        }

        const letter_cell icon = letter((char)(RAC4_FIRST_ICON + i));

        /* Check the page last so unrelated pictures need no handle lookup. */
        if (cell[0] == icon.u && cell[1] == icon.v && cell[2] == icon.u + icon.w
            && cell[3] == icon.v + icon.h && icon.w && icon.h
            && page_texture(icon.page) == texture) {
            *rise = icon.rise;
            return s_labels[i];
        }
    }

    return NULL;
}

/* Returns the capital centre as a fraction of the button's cell height. */
static float print_centre(float rise, float height) {
    const letter_cell cap = letter('H');
    openrac_ui_glyph glyph;
    float ink[4];

    /* Without a capital, keep the original centre. */
    if (!read_letter(cap, &glyph, ink)) {
        return 0.5f;
    }

    return (cap.rise + 0.5f * (ink[1] + ink[3]) - rise) / height;
}

int rac4_key_cap(
    uint64_t texture, const float cell[4], const float rect[4], uint32_t alpha, int printed
) {
    float rise;
    const char* label = button_label(texture, cell, &rise);

    /* Leave the original picture when it has no key. */
    if (label == NULL) {
        return 0;
    }

    /* The sticks' icons are twice as wide: the key takes the middle. */
    const float height = rect[3] - rect[1];
    const float wide = rect[2] - rect[0] > 1.5f * height ? 1.5f * height : rect[2] - rect[0];
    const float x0 = 0.5f * (rect[0] + rect[2] - wide), x1 = x0 + wide;

    const char* const second = strchr(label, '\n');
    const int first = (int)strcspn(label, "\n");
    const float room = wide - 2 * MARGIN * height;
    /* The two lines share the label's limit, including the line break. */
    const float single = first <= SHORT_NAME ? TALL : SMALL;
    openrac_ui_glyph letters[LABEL_BYTES] = {0};
    key_line upper = {.letters = letters};
    key_line lower = {.letters = letters + first};

    /* Keep the original button until both the font and the complete label are available. */
    if (height <= 0 || room <= 0
        || !fit_line(&upper, label, first, room, height * (second ? TWO_LINES : single))
        || (second
            && !fit_line(&lower, second + 1, (int)strlen(second + 1), room, height * TWO_LINES))) {
        return 0;
    }

    float middle = 0.5f * (rect[1] + rect[3]);

    /* A sprite keeps its own centre. A printed button shares the capitals' centre. */
    if (printed) {
        middle = rect[1] + height * print_centre(rise, cell[3] - cell[1]);
    }

    const float y0 = middle - height * 0.5f, y1 = middle + height * 0.5f;
    const float edge = EDGE * height;

    alpha &= 0xFFu;
    box(x0, y0, x1, y1, alpha << 24 | 0x505050u);
    box(x0 + edge, y0 + edge, x1, y1, alpha << 24 | 0x080808u);

    const float x = 0.5f * (x0 + x1);
    const uint32_t white = alpha << 24 | 0xE0E0E0u;

    /* Centre the pair as a whole even when the lines have different ink heights. */
    if (second) {
        middle += (upper.height - lower.height) * 0.25f;
        const float offset = (height - 2 * edge) * 0.25f;

        draw_line(&upper, x, middle - offset, white);
        draw_line(&lower, x, middle + offset, white);
    } else {
        draw_line(&upper, x, middle, white);
    }

    return 1;
}
