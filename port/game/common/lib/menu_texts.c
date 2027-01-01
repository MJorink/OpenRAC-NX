/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * A game's printed texts for the mouse (menu_texts.h). Every print goes through the host's ui2d.c, in
 * the menus and in play alike, so one record covers them all. */
#include "menu_texts.h"

#include <stddef.h>
#include <string.h>

#include "openrac/guest.h"

/* The button icons' glyph codes in the game's texts: Cross to the right stick. */
#define FIRST_ICON 0x10u
#define LAST_ICON 0x19u
#define L1_ICON 0x14
/* How far apart, in pixels, two prints of one text may be: a text and its shadow. */
#define SHADOW_REACH 3.0f

static openrac_menu_text g_texts[OPENRAC_MENU_TEXTS_MAX];
static openrac_menu_icon g_icons[OPENRAC_MENU_ICONS_MAX];
static openrac_menu_box g_boxes[OPENRAC_MENU_BOXES_MAX];
static int g_text_count, g_icon_count, g_box_count;

/* The print being drawn: its characters, the next of them that may be an icon, its box so
 * far, its first icon in g_icons and the icon of a tab's letters. */
static struct {
    const openrac_menu_font* font;
    const unsigned char* text;
    int length;
    int next;
    int glyphs;
    int first_icon;
    int tab;
    openrac_menu_text box;
} g_print;

/* Whether tabs are drawn as icons, and the tab's letters changed for the print being drawn. */
static int g_tab_icons;

static struct {
    gaddr at;
    uint8_t letters[2];
} g_tab;

void openrac_menu_tab_icons(int on) {
    g_tab_icons = on;
}

/* The button icon's code of a print that is a tab's letters alone, "L1" to "R2"; 0 for any
 * other print. */
static int tab_icon(gaddr text, int length) {
    /* Only a text in RAM, of two characters. */
    if (text == 0 || text >= 0x40000000u || (length >= 0 && length != 2)) {
        return 0;
    }

    const char* const s = (const char*)G(text & 0x01FFFFFFu);

    if ((s[0] != 'L' && s[0] != 'R') || (s[1] != '1' && s[1] != '2')
        || (length < 0 && s[2] != '\0')) {
        return 0;
    }

    /* The codes go L1, R1, L2, R2. */
    return L1_ICON + 2 * (s[1] - '1') + (s[0] == 'R' ? 1 : 0);
}

/* Moves g_print.next to the print's next button icon, or to its end. */
static void to_next_icon(void) {
    /* Stop at an icon's code, the length given or the string's end. */
    while (g_print.next < g_print.length && g_print.text[g_print.next] != '\0'
           && (g_print.text[g_print.next] < FIRST_ICON || g_print.text[g_print.next] > LAST_ICON)) {
        /* A character of two bytes is no icon, whatever its second byte is. */
        g_print.next += g_print.font->two_bytes != 0
                                && g_print.text[g_print.next] >= g_print.font->two_bytes
                                && g_print.text[g_print.next + 1] != '\0'
                            ? 2
                            : 1;
    }

    /* The string's end ends the search for good. */
    if (g_print.next < g_print.length && g_print.text[g_print.next] == '\0') {
        g_print.next = g_print.length;
    }
}

void openrac_menu_text_begin(const openrac_menu_font* font, gaddr text, int length) {
    g_print.font = font;
    g_print.tab = tab_icon(text, length);
    g_tab.at = 0;

    /* The tab's icon stands in for its letters while this print runs. */
    if (g_print.tab != 0 && length < 0 && g_tab_icons) {
        g_tab.at = text & 0x01FFFFFFu;
        memcpy(g_tab.letters, G(g_tab.at), sizeof g_tab.letters);
        GREF(uint8_t, g_tab.at) = (uint8_t)g_print.tab;
        GREF(uint8_t, g_tab.at + 1u) = 0;
    }

    /* A print's text is in RAM or an alias of it, or above in the scratchpad or a translated
     * function's frame. */
    g_print.text = (const unsigned char*)G(text < 0x40000000u ? text & 0x01FFFFFFu : text);
    g_print.length = text == 0 ? 0 : length < 0 ? 0x7FFFFFFF : length;
    g_print.next = 0;
    g_print.glyphs = 0;
    g_print.first_icon = g_icon_count;
    g_print.box = (openrac_menu_text){0};
    to_next_icon();
}

/* Widens the box (*x0, *y0, *x1, *y1) to hold `rect`. */
static void widen(float* x0, float* y0, float* x1, float* y1, const float rect[4]) {
    *x0 = rect[0] < *x0 ? rect[0] : *x0;
    *y0 = rect[1] < *y0 ? rect[1] : *y0;
    *x1 = rect[2] > *x1 ? rect[2] : *x1;
    *y1 = rect[3] > *y1 ? rect[3] : *y1;
}

void openrac_menu_text_glyph(int u, int v, const float rect[4]) {
    openrac_menu_text* const box = &g_print.box;

    /* The print's box starts as its first glyph's. */
    if (g_print.glyphs++ == 0) {
        box->x0 = rect[0], box->y0 = rect[1], box->x1 = rect[2], box->y1 = rect[3];
    }

    widen(&box->x0, &box->y0, &box->x1, &box->y1, rect);

    /* The next icon of the text, drawn now: it starts a box of its own. */
    if (g_print.next < g_print.length && g_icon_count < OPENRAC_MENU_ICONS_MAX
        && g_print.font->is_glyph(u, v, g_print.text[g_print.next])) {
        openrac_menu_icon* const icon = &g_icons[g_icon_count++];

        *icon = (openrac_menu_icon){g_print.text[g_print.next],
                                         rect[0],
                                         rect[1],
                                         rect[2],
                                         rect[3]};
        box->has_icon = 1;
        ++g_print.next;
        to_next_icon();
        return;
    }

    /* What follows an icon on its line belongs to it. */
    if (g_icon_count > g_print.first_icon) {
        openrac_menu_icon* const icon = &g_icons[g_icon_count - 1];

        widen(&icon->x0, &icon->y0, &icon->x1, &icon->y1, rect);
    }
}

/* Whether `a` and `b` are at one place, within a shadow's reach. */
static int at_one_place(const openrac_menu_text* a, const openrac_menu_text* b) {
    const float dx = a->x0 - b->x0, dy = a->y0 - b->y0;
    const float dr = a->x1 - b->x1, db = a->y1 - b->y1;

    return dx * dx <= SHADOW_REACH * SHADOW_REACH && dy * dy <= SHADOW_REACH * SHADOW_REACH
           && dr * dr <= SHADOW_REACH * SHADOW_REACH && db * db <= SHADOW_REACH * SHADOW_REACH;
}

void openrac_menu_text_end(void) {
    /* The tab's letters go back. */
    if (g_tab.at != 0) {
        memcpy(G(g_tab.at), g_tab.letters, sizeof g_tab.letters);
        g_tab.at = 0;
    }

    /* A print of no glyphs shows nothing. */
    if (g_print.glyphs == 0) {
        return;
    }

    /* A tab drawn as letters is that button as well. */
    if (g_print.tab != 0 && !g_print.box.has_icon && g_icon_count < OPENRAC_MENU_ICONS_MAX) {
        const openrac_menu_text b = g_print.box;

        g_icons[g_icon_count++] = (openrac_menu_icon){g_print.tab, b.x0, b.y0, b.x1, b.y1};
        g_print.box.has_icon = 1;
    }

    /* Printed over the last one (its shadow): one text for the mouse. */
    if (g_text_count > 0 && at_one_place(&g_texts[g_text_count - 1], &g_print.box)) {
        g_texts[g_text_count - 1] = g_print.box;
        return;
    }

    /* Texts past the room are not kept. */
    if (g_text_count < OPENRAC_MENU_TEXTS_MAX) {
        g_texts[g_text_count++] = g_print.box;
    }
}

void openrac_menu_box_drawn(const float x[4], const float y[4]) {
    openrac_menu_box box = {x[0], y[0], x[0], y[0]};

    /* Boxes past the room are not kept. */
    if (g_box_count >= OPENRAC_MENU_BOXES_MAX) {
        return;
    }

    /* The box holds all four corners. */
    for (int i = 1; i < 4; ++i) {
        const float corner[4] = {x[i], y[i], x[i], y[i]};

        widen(&box.x0, &box.y0, &box.x1, &box.y1, corner);
    }

    g_boxes[g_box_count++] = box;
}

/* Hands `*count` records of `size` bytes over from `from` to `out`, and starts again at none. */
static int take(void* out, const void* from, int* count, size_t size) {
    const int taken = *count;

    memcpy(out, from, (size_t)taken * size);
    *count = 0;

    return taken;
}

int openrac_take_menu_texts(openrac_menu_text* out) {
    return take(out, g_texts, &g_text_count, sizeof g_texts[0]);
}

int openrac_take_menu_icons(openrac_menu_icon* out) {
    return take(out, g_icons, &g_icon_count, sizeof g_icons[0]);
}

int openrac_take_menu_boxes(openrac_menu_box* out) {
    return take(out, g_boxes, &g_box_count, sizeof g_boxes[0]);
}
