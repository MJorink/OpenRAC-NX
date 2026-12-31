/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked: the 2D layer's draw routines, replaced (libraries.tsv, port = host). Each hands the
 * window what it draws through the shared 2D layer (openrac/ui.h): corners in the game's pixels,
 * the image where the game keeps it (textures.c), the colours, and the settings that hold
 * (draw_state.c). The order of the calls is the order of drawing; no display list is written.
 *
 * The routines are the engine's own family (IDENTIFIED.tsv names Up Your Arsenal's of each): the
 * flat box, the sprites, the glyphs, the gradient quad, the interface's quad, the turned sprite. The
 * same code is in every program, so the levels' HUD comes through here too.
 */
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "../../common/lib/ee_number.h"
#include "../../common/lib/picture_sides.h"
#include "../../common/lib/ui_state.h"
#include "coop.h"
#include "draw_state.h"
#include "menu_backdrop.h"
#include "menu_font.h"
#include "openrac/frame.h"
#include "openrac/game_host.h"
#include "openrac/ps2float.h"
#include "openrac/ui.h"
#include "textures.h"
#include "views.h"

/* The port's picture that holds the frame drawn so far, for the quads that show it ("R4", 0x10). */
#define FRAME_SO_FAR 0x52340010u
/* The colour a turned sprite is drawn in (0x0045EE90's packet). */
#define TURNED_COLOUR 0x807F7F7Fu
/* The number of the view being drawn (0x0044B800). */
#define CURRENT_VIEW 0x00221248u

/* The game's sine and cosine (host/trig.c). */
float func_00453928(float angle);
float func_00453940(float angle);
void func_0044DE80(int list, int name, unsigned long long word, int always);
void func_004E7990(int name, unsigned long long word, int unused);
unsigned long long func_0045EC28(int number);
/* The view's part of the screen the interface draws in, in pixels: left, right, top, bottom. */
void func_00501E20(gaddr left, gaddr right, gaddr top, gaddr bottom);
/* View `view`'s rectangle on the screen, in pixels: left, top, right, bottom. */
void func_00448B40(int view, gaddr left, gaddr top, gaddr right, gaddr bottom);
void func_00454A70__game(
    float x,
    float y,
    float scale_x,
    float scale_y,
    unsigned long long colour,
    gaddr text,
    int length,
    int align,
    int shadow,
    unsigned long long shadow_colour,
    float shadow_x,
    float shadow_y
);
void func_004553D8__game(
    gaddr colours,
    gaddr text,
    int length,
    int align,
    int shadow,
    unsigned long long shadow_colour,
    float x,
    float y,
    float scale_x,
    float scale_y,
    float shadow_x,
    float shadow_y
);

/* What the scripted runs read (walk.c). */
void rac4_menu_log_text(float x, float y, gaddr text, int length);
void rac4_menu_log_text_end(void);
void rac4_menu_log_glyph(void);
void rac4_menu_log_left_out(uint64_t texture, float x, float y);
/* How the screen is split: 2 for three players. */
#define SPLIT_SCREEN 0x0021EDC8u
#define THREE_PLAYERS 2
/* The part of the panel's picture at either edge that is dark alone. */
#define PANEL_EDGE 0.008f

/* How many prints are running: what the clamped sprites draw in one is text. */
static int s_prints;

/* A whole pixel as the console's drawing coordinate: the view's offset added, half a pixel taken. */
static int chip_x(int x) {
    return x * 16 + rac4_offset_x() - 8;
}

static int chip_y(int y) {
    return y * 16 + rac4_offset_y() - 8;
}

/* Sets `quad`'s corners to the rectangle (x0, y0) to (x1, y1), in the console's coordinates. */
static void place(openrac_ui_quad* quad, int x0, int y0, int x1, int y1) {
    for (int i = 0; i < 4; ++i) {
        rac4_from_chip((i & 1) != 0 ? x1 : x0, (i & 2) != 0 ? y1 : y0, &quad->x[i], &quad->y[i]);
    }
}

/* Sets `quad`'s texels to the rectangle (u, v), `w` by `h`. */
static void sample(openrac_ui_quad* quad, float u, float v, float w, float h) {
    for (int i = 0; i < 4; ++i) {
        quad->u[i] = (i & 1) != 0 ? u + w : u;
        quad->v[i] = (i & 2) != 0 ? v + h : v;
    }
}

/* Draws `quad` in one colour. */
static void colour(openrac_ui_quad* quad, uint32_t rgba) {
    for (int i = 0; i < 4; ++i) {
        quad->rgba[i] = rgba;
    }
}

/* Checks that the four corners run left to right, then top to bottom. */
static int upright(const float x[4], const float y[4]) {
    return x[0] == x[2] && x[1] == x[3] && y[0] == y[1] && y[2] == y[3] && x[0] < x[3]
           && y[0] < y[3];
}

/* Replaces a button drawn as an upright sprite, including a print under a mask. */
static int sprite_key(const openrac_ui_quad* quad, uint64_t texture) {
    const float* x = quad->x;
    const float* y = quad->y;
    const float* u = quad->u;
    const float* v = quad->v;

    /* Only a rectangle of the font's 8-bit icon picture can be a button. */
    if (quad->image.bits != 8 || !upright(x, y) || !upright(u, v)) {
        return 0;
    }

    const float cell[4] = {u[0], v[0], u[3], v[3]};
    const float rect[4] = {x[0], y[0], x[3], y[3]};

    return rac4_key_cap(texture, cell, rect, quad->rgba[0] >> 24, s_prints);
}

/* Draws `quad`, whose texels are the frame's own, `width` by `height` of them: the frame drawn so far
 * kept, and put back over the quad, so that the texels the quad asks for lie on its corners, cut to
 * it. Upright quads only: a turned one is left out. */
static void draw_frame(const openrac_ui_quad* quad, float width, float height) {
    const float* x = quad->x;
    const float* y = quad->y;
    const float across = quad->u[3] - quad->u[0], down = quad->v[3] - quad->v[0];

    /* A frame needs an upright rectangle and a positive scale on each axis. */
    if (!upright(x, y) || across <= 0.0f || down <= 0.0f) {
        return;
    }

    const float scale_x = (x[3] - x[0]) / across, scale_y = (y[3] - y[0]) / down;
    const float left = x[0] - quad->u[0] * scale_x, top = y[0] - quad->v[0] * scale_y;
    /* A wider window's frame goes past the game's picture on both sides, and is kept whole. */
    const float past = 0.5f * (openrac_game_picture_wider() - 1.0f) * width * scale_x;
    const float all[4] = {left - past, top, left + width * scale_x + past, top + height * scale_y};
    const float cut[4] = {x[0], y[0], x[3], y[3]};
    int screen_width, screen_height;

    rac4_screen_size(&screen_width, &screen_height);

    /* The whole frame over the whole screen: the whole window's (corners are half a pixel up). */
    const int whole = across >= width && down >= height && x[0] <= 0.0f && y[0] <= 0.0f
                      && x[3] >= (float)screen_width - 0.5f && y[3] >= (float)screen_height - 0.5f;

    openrac_frame_snapshot(FRAME_SO_FAR);

    if (whole) {
        openrac_frame_picture(
            FRAME_SO_FAR, NULL, quad->rgba[3], rac4_blend() | OPENRAC_PICTURE_WHOLE
        );
        return;
    }

    rac4_cut_to(cut);
    openrac_frame_picture(FRAME_SO_FAR, all, quad->rgba[3], rac4_blend());
    rac4_cut_to(NULL);
}

/* What passes the game's own screen at a side, the line of the score bar over a split screen's views,
 * goes on to that side of a wider picture. */
static void on_to_edges(openrac_ui_quad* quad) {
    int width, height;

    rac4_screen_size(&width, &height);

    const float right = (float)width;
    const float past = 0.5f * right * (openrac_game_picture_wider() - 1.0f);

    /* A pixel or two past it is the console's half pixel. */
    for (int i = 0; past > 2.0f && i < 4; ++i) {
        if (quad->x[i] < -2.0f) {
            quad->x[i] = fminf(quad->x[i], -past);
        } else if (quad->x[i] > right + 2.0f) {
            quad->x[i] = fmaxf(quad->x[i], right + past);
        }
    }
}

/* The element drawn out over a wider picture now, if `s_spreads` (draw_state.h). */
static rac4_spread s_spread;
static int s_spreads;

void rac4_spread_set(const rac4_spread* spread) {
    s_spreads = spread != NULL;

    if (spread != NULL) {
        s_spread = *spread;
    }
}

/* Gives four mixed colours whose alpha is over 0x80 what the console shows for them. It mixes with
 * (source - drawn) * alpha / 0x80 + drawn, so 0xB4 brightens the source by 180 / 128 (the digits
 * that count up in a weapon's upgrade, 0x004ECAC0), where the window's alpha ends at 0x80. What the
 * console takes from the drawn picture beside is left out: these lie on dark panels. */
static void brighten(uint32_t rgba[4]) {
    if (rac4_blend() != OPENRAC_BLEND_MIX) {
        return;
    }

    for (int i = 0; i < 4; ++i) {
        const uint32_t from = rgba[i], alpha = from >> 24;

        if (alpha <= 0x80u) {
            continue;
        }

        rgba[i] = 0x80000000u;

        /* Red, green and blue. */
        for (int bit = 0; bit < 24; bit += 8) {
            const uint32_t value = (from >> bit & 0xFFu) * alpha >> 7;

            rgba[i] |= (value > 0xFFu ? 0xFFu : value) << bit;
        }
    }
}

/* Draws a shape of one colour in two halves, left and right. The renderer takes one that runs
 * from the screen's one side to the other for a cover, and draws it out to the window's sides: the lines
 * of a mission's title would run on past their plate. */
static void draw_halves(const openrac_ui_quad* quad) {
    openrac_ui_quad first = *quad, second = *quad;
    const float* x = quad->x;

    /* In strip order the sides are 0-1 and 2-3, and 0-2 and 1-3: the pair that runs across is cut. */
    const int across =
        fabsf(x[1] - x[0]) + fabsf(x[3] - x[2]) >= fabsf(x[2] - x[0]) + fabsf(x[3] - x[1]);
    const int along = across ? 1 : 2, next = across ? 2 : 1;

    for (int from = 0; from <= next; from += next) {
        const int to = from + along;

        first.x[to] = second.x[from] = 0.5f * (quad->x[from] + quad->x[to]);
        first.y[to] = second.y[from] = 0.5f * (quad->y[from] + quad->y[to]);
    }

    openrac_ui_draw_quad(&first);
    openrac_ui_draw_quad(&second);
}

/* Draws `quad` with the image `texture` names (0: in its colours alone). One whose image is not
 * known is left out. */
static void draw(openrac_ui_quad* quad, uint64_t texture) {
    float width, height;

    rac4_ui_install();
    brighten(quad->rgba);

    for (int i = 0; s_spreads && i < 4; ++i) {
        quad->x[i] += quad->x[i] < s_spread.split ? s_spread.left : s_spread.right;
        quad->y[i] += s_spread.down;
    }

    if (rac4_hud_over_views()) {
        on_to_edges(quad);
    }

    if (texture == 0) {
        quad->flags |= OPENRAC_UI_FLAT | rac4_quad_flags(0);

        if (s_spreads && (quad->flags & OPENRAC_UI_SHADED) == 0) {
            draw_halves(quad);
            return;
        }
    } else if (rac4_texture_frame(texture, &width, &height)) {
        draw_frame(quad, width, height);
        return;
    } else if (rac4_texture_image(texture, &quad->image)) {
        /* A replacement takes the sprite's final position, including any HUD shift. */
        if (sprite_key(quad, texture)) {
            return;
        }

        quad->flags |= rac4_quad_flags(1);
    } else {
        rac4_menu_log_left_out(texture, quad->x[0], quad->y[0]);
        return;
    }

    openrac_ui_draw_quad(quad);
}

/* Whether a sprite of `w` by `h` at (`x`, `y`) covers the whole screen. */
static int covers(int x, int y, int w, int h) {
    int width, height;

    rac4_screen_size(&width, &height);

    return x <= 0 && y <= 0 && x + w >= width && y + h >= height;
}

/* Whether it is a quarter of the screen, drawn from its corner to the middle: the game shades the
 * screen's corners by four of one texture (0x00420FB8 of level 1 and its like). */
static int is_corner(int x, int y, int w, int h) {
    int width, height;

    rac4_screen_size(&width, &height);

    return (x == 0 || x == width) && (y == 0 || y == height) && 2 * w == (x == 0 ? width : -width)
           && 2 * h == (y == 0 ? height : -height);
}

/* The shaded corners reach a wider window's corners (game fix fix_wide_scope, as Up Your Arsenal's
 * scope). */
static int corners_wide(void) {
    static const unsigned char* fix;

    if (fix == NULL) {
        fix = openrac_game_fix("fix_wide_scope");
    }

    return *fix;
}

/* A full-screen picture of 32-bit pixels gets the window's sides filled from it. */
static void picture_sides(uint64_t texture) {
    openrac_game_ui_image image;

    if (rac4_texture_image(texture, &image) && image.bits == 32) {
        openrac_picture_sides_joined(
            RAC4_PICTURE_SIDES, G(image.pixels & 0x01FFFFFFu), image.width, image.height
        );
    }
}

/* 0x00449E98: a box of flat colour, lines y0 to y1 and columns x0 to x1. */
void func_00449E98(int y0, int y1, int x0, int x1, unsigned long long rgba) {
    openrac_ui_quad quad;
    int width, height;

    memset(&quad, 0, sizeof quad);
    rac4_ui_install();
    rac4_screen_size(&width, &height);

    if (!rac4_view_line(&y0, &y1, &x0, &x1)) {
        return;
    }

    const int blend = rac4_blend();

    /* Over the whole screen it is a cover (a fade, a flash): the whole window's, or of a split screen the
     * view's being drawn, where the console's scissor holds it. */
    if (x0 <= 0 && y0 <= 0 && x1 >= width && y1 >= height
        && (rac4_quad_flags(0) & (OPENRAC_UI_SHAPE | OPENRAC_UI_OUTSIDE)) == 0) {
        float rect[4];

        if (rac4_view_covers(rect)) {
            openrac_frame_fill(rect, (uint32_t)rgba, blend);
        } else {
            openrac_frame_fill(NULL, (uint32_t)rgba, blend | OPENRAC_PICTURE_WHOLE);
        }

        return;
    }

    place(&quad, chip_x(x0), chip_y(y0), chip_x(x1), chip_y(y1));
    colour(&quad, (uint32_t)rgba);

    /* A line or a bar from side to side (between the views of a split screen) goes on to the
     * window's. */
    const int wide = x0 <= 0 && x1 >= width;

    if (wide) {
        rac4_wide(1);
    }

    draw(&quad, 0);

    if (wide) {
        rac4_wide(0);
    }
}

/* Sprites and accepted glyphs leave their texture set and tell the game's cache (0x0044DF08).
 * Keep both in step so a later strip can reuse the texture without setting it again. */
static void sprite_texture(uint64_t texture) {
    func_0044DE80((int)OPENRAC_DATA(0x00221270u), 6, texture, 1);
}

/* 0x0044A080: a sprite of whole pixels, `w` by `h` at (x, y), of the tw by th texels at (u, v). */
void func_0044A080(
    int x,
    int y,
    int w,
    int h,
    int u,
    int v,
    int tw,
    int th,
    unsigned long long rgba,
    unsigned long long texture
) {
    openrac_ui_quad quad;

    memset(&quad, 0, sizeof quad);
    place(&quad, chip_x(x), chip_y(y), chip_x(x + w), chip_y(y + h));
    sample(&quad, (float)u, (float)v, (float)tw, (float)th);
    colour(&quad, (uint32_t)rgba);

    if (is_corner(x, y, w, h) && corners_wide()) {
        rac4_wide(1);
        draw(&quad, texture);
        rac4_wide(0);
        sprite_texture(texture);
        return;
    }

    if (covers(x, y, w, h)) {
        picture_sides(texture);
    }

    draw(&quad, texture);
    sprite_texture(texture);
}

/* 0x0044A238: the same at fractions of a pixel. */
void func_0044A238(
    int u,
    int v,
    int tw,
    int th,
    unsigned long long rgba,
    unsigned long long texture,
    float x,
    float y,
    float w,
    float h
) {
    openrac_ui_quad quad;

    memset(&quad, 0, sizeof quad);
    place(
        &quad,
        openrac_ps2_ftoi(x * 16.0f) + rac4_offset_x() - 8,
        openrac_ps2_ftoi(y * 16.0f) + rac4_offset_y() - 8,
        openrac_ps2_ftoi((x + w) * 16.0f) + rac4_offset_x() - 8,
        openrac_ps2_ftoi((y + h) * 16.0f) + rac4_offset_y() - 8
    );
    sample(&quad, (float)u, (float)v, (float)tw, (float)th);
    colour(&quad, (uint32_t)rgba);
    draw(&quad, texture);
    sprite_texture(texture);
}

/* A glyph's corners as its builders work them out, left, top, right, bottom; with `snap` on whole
 * pixels. 0 when it is off the picture. */
static int glyph_corners(float x, float y, float w, float h, int snap, int out[4]) {
    rac4_view_canvas view;

    out[0] = openrac_ps2_ftoi(x * 16.0f) + rac4_offset_x() - 8;
    out[1] = openrac_ps2_ftoi(y * 16.0f) + rac4_offset_y() - 8;
    out[2] = openrac_ps2_ftoi((x + w) * 16.0f) + rac4_offset_x() - 8;
    out[3] = openrac_ps2_ftoi((y + h) * 16.0f) + rac4_offset_y() - 8;

    /* Text slides in from beside a wider picture and stands in it, so the window ends where the
     * picture does (a mission's title). */
    openrac_ui_room((float)rac4_picture_beside());

    /* A split screen's view reaches past the window, and the layer cuts what it draws to the view. */
    if (!rac4_split_canvas(&view) && openrac_ui_glyph_outside(out, 0)) {
        return 0;
    }

    for (int i = 0; snap && i < 4; ++i) {
        out[i] = (out[i] & 0xFFF0) + 8;
    }

    return 1;
}

/* Draws the cell (u, v), `tw` by `th` texels, at `corners`, a colour a corner: text inside a print,
 * drawn sharp from its page's distance field; else a sprite kept to its cell. */
static void draw_cell(
    const int corners[4], int u, int v, int tw, int th, const uint32_t rgba[4], uint64_t texture
) {
    openrac_ui_quad quad;

    memset(&quad, 0, sizeof quad);
    place(&quad, corners[0], corners[1], corners[2], corners[3]);
    memcpy(quad.rgba, rgba, sizeof quad.rgba);

    /* A sprite, or text under a mask, which the distance field has no way to draw. */
    if (s_prints == 0 || (rac4_quad_flags(1) & (OPENRAC_UI_SHAPE | OPENRAC_UI_OUTSIDE)) != 0) {
        sample(&quad, (float)u, (float)v, (float)tw, (float)th);
        draw(&quad, texture);
        return;
    }

    const float along = s_spreads ? s_spread.text : 0.0f;
    const float down = s_spreads ? s_spread.down : 0.0f;
    openrac_ui_glyph glyph = {
        .cell = {(float)u, (float)v, (float)(u + tw), (float)(v + th)},
        .rect = {quad.x[0] + along, quad.y[0] + down, quad.x[3] + along, quad.y[3] + down},
    };

    /* A page the font has not sent yet draws nothing. */
    if (rac4_texture_image(texture, &glyph.page)) {
        /* The button icons are in the font's 8-bit picture: a letter's cell in the other is none. */
        const int icon = glyph.page.bits == 8;

        openrac_menu_text_glyph(icon ? u : -1, v, glyph.rect);

        /* Keep the original button's hit box even when the player sees a key. */
        if (icon && rac4_key_cap(texture, glyph.cell, glyph.rect, rgba[0] >> 24, s_prints)) {
            return;
        }

        memcpy(glyph.rgba, rgba, sizeof glyph.rgba);
        brighten(glyph.rgba);
        rac4_ui_install();
        rac4_menu_log_glyph();
        openrac_ui_draw_glyph(&glyph);
    }
}

/* 0x0044A410: a glyph in one colour. Returns whether it is on the screen. */
int func_0044A410(
    int u,
    int v,
    int tw,
    int th,
    unsigned long long rgba,
    unsigned long long texture,
    int snap,
    float x,
    float y,
    float w,
    float h
) {
    const uint32_t c = (uint32_t)rgba;
    const uint32_t colours[4] = {c, c, c, c};
    int corners[4];

    if (!glyph_corners(x, y, w, h, snap, corners)) {
        return 0;
    }

    draw_cell(corners, u, v, tw, th, colours, texture);
    sprite_texture(texture);

    return 1;
}

/* 0x0044A5C8: a glyph in four colours, 64-bit words at `rgba`. */
int func_0044A5C8(
    int u,
    int v,
    int tw,
    int th,
    gaddr rgba,
    unsigned long long texture,
    int snap,
    float x,
    float y,
    float w,
    float h
) {
    uint32_t colours[4];
    int corners[4];

    if (!glyph_corners(x, y, w, h, snap, corners)) {
        return 0;
    }

    for (gaddr i = 0; i < 4; ++i) {
        colours[i] = GREF(uint32_t, rgba + 8u * i);
    }

    draw_cell(corners, u, v, tw, th, colours, texture);
    sprite_texture(texture);

    return 1;
}

/* 0x0044A7D0: a glyph over its shadow, which lies (dx, dy) from it. */
int func_0044A7D0(
    int u,
    int v,
    int tw,
    int th,
    unsigned long long rgba,
    unsigned long long shadow,
    unsigned long long texture,
    int snap,
    float x,
    float y,
    float w,
    float h,
    float dx,
    float dy
) {
    const uint32_t c = (uint32_t)rgba, s = (uint32_t)shadow;
    const uint32_t colours[4] = {c, c, c, c}, shadows[4] = {s, s, s, s};
    int corners[4], below[4];

    /* The glyph's own place decides whether either is drawn. */
    if (!glyph_corners(x, y, w, h, 0, corners)) {
        return 0;
    }

    /* The shadow moves by whole sixteenths, then both go to whole pixels. */
    for (int i = 0; i < 4; ++i) {
        below[i] = corners[i] + openrac_ps2_ftoi(((i & 1) != 0 ? dy : dx) * 16.0f);

        if (snap) {
            corners[i] = (corners[i] & 0xFFF0) + 8;
            below[i] = (below[i] & 0xFFF0) + 8;
        }
    }

    draw_cell(below, u, v, tw, th, shadows, texture);
    draw_cell(corners, u, v, tw, th, colours, texture);
    sprite_texture(texture);

    return 1;
}

/* A print of `text` starts, and ends: what is drawn in between is text, kept for the mouse too. */
static void print_begin(gaddr text, int length) {
    ++s_prints;
    openrac_menu_text_begin(&rac4_menu_font, text, length);
}

static void print_end(void) {
    rac4_menu_log_text_end();
    openrac_menu_text_end();
    --s_prints;
}

/* 0x00454A70: a string in one colour. The game lays it out; its glyphs are text. */
void func_00454A70(
    float x,
    float y,
    float scale_x,
    float scale_y,
    unsigned long long colour,
    gaddr text,
    int length,
    int align,
    int shadow,
    unsigned long long shadow_colour,
    float shadow_x,
    float shadow_y
) {
    rac4_menu_log_text(x, y, text, length);
    print_begin(text, length);
    func_00454A70__game(
        x,
        y,
        scale_x,
        scale_y,
        colour,
        text,
        length,
        align,
        shadow,
        shadow_colour,
        shadow_x,
        shadow_y
    );
    print_end();
}

/* 0x004553D8: a string with a colour for each corner of its glyphs. */
void func_004553D8(
    gaddr colours,
    gaddr text,
    int length,
    int align,
    int shadow,
    unsigned long long shadow_colour,
    float x,
    float y,
    float scale_x,
    float scale_y,
    float shadow_x,
    float shadow_y
) {
    rac4_menu_log_text(x, y, text, length);
    print_begin(text, length);
    func_004553D8__game(
        colours,
        text,
        length,
        align,
        shadow,
        shadow_colour,
        x,
        y,
        scale_x,
        scale_y,
        shadow_x,
        shadow_y
    );
    print_end();
}

/* 0x0044AA58: a box shaded from its left colour to its right one; its corners are the console's
 * packed coordinates. */
void func_0044AA58(gaddr corners, gaddr colours) {
    openrac_ui_quad quad;

    memset(&quad, 0, sizeof quad);

    for (gaddr i = 0; i < 4; ++i) {
        const uint32_t at = GREF(uint32_t, corners + 8u * i);

        rac4_from_chip((int)(at & 0xFFFFu), (int)(at >> 16), &quad.x[i], &quad.y[i]);
        quad.rgba[i] = GREF(uint32_t, colours + 4u * (i & 1u));
    }

    quad.flags = OPENRAC_UI_SHADED;
    draw(&quad, 0);
}

/* Draws columns `u0` to `u1` of the panel into the horizontal interval from `left` to `right`. */
static void panel_part(const openrac_ui_quad* panel, float left, float right, float u0, float u1) {
    openrac_ui_quad quad = *panel;
    const float width = quad.image.width;

    quad.x[0] = left;
    quad.x[2] = left;
    quad.x[1] = right;
    quad.x[3] = right;
    sample(&quad, u0 * width, 0.0f, (u1 - u0) * width, quad.image.height);
    openrac_ui_draw_quad(&quad);
}

void rac4_draw_panel(const openrac_ui_quad* panel) {
    const float left = panel->x[0];
    const float right = panel->x[3];
    const float wider = openrac_game_picture_wider();

    rac4_ui_install();

    /* The panel already fills the quarter at the game's own aspect. */
    if (wider <= 1.001f) {
        panel_part(panel, left, right, 0.0f, 1.0f);
        return;
    }

    /* Keep the emblem's shape about its middle and extend the dark edges to the sides. */
    const float half = 0.5f * (right - left) / wider;
    const float middle = 0.5f * (left + right);

    panel_part(panel, left, middle - half, 0.0f, PANEL_EDGE);
    panel_part(panel, middle + half, right, 1.0f - PANEL_EDGE, 1.0f);
    panel_part(panel, middle - half, middle + half, 0.0f, 1.0f);
}

/* A list with nothing chosen draws its selection box at the page's corner without a size, and the
 * box's corner pieces round it. The console shows them too, in the few pixels a television hides. */
#define CORNER_PIECE 16.0f /* as far as a corner piece reaches from its box */

static int s_no_box; /* the last box had no size */
static float s_no_box_at[2];

/* Whether the quad is a selection box without a size, or one of its corner pieces. */
static int of_no_box(gaddr points, unsigned long long texture) {
    const float x = GREF(float, points), y = GREF(float, points + 4u);
    float far = 0.0f, size = 0.0f;

    for (gaddr i = 0; i < 4; ++i) {
        const float px = GREF(float, points + 8u * i), py = GREF(float, points + 8u * i + 4u);

        size = fmaxf(size, fmaxf(fabsf(px - x), fabsf(py - y)));
        far = fmaxf(far, fmaxf(fabsf(px - s_no_box_at[0]), fabsf(py - s_no_box_at[1])));
    }

    if (texture == 0) {
        s_no_box = size == 0.0f;
        s_no_box_at[0] = x;
        s_no_box_at[1] = y;
        return s_no_box;
    }

    s_no_box = s_no_box && far <= CORNER_PIECE;
    return s_no_box;
}

/* Draws an interface quad with four colours and an optional image (seen in game code:
 * func_0044B278). */
void func_0044B278(gaddr points, gaddr colours, unsigned long long texture) {
    openrac_ui_quad quad;

    if (of_no_box(points, texture)) {
        return;
    }

    memset(&quad, 0, sizeof quad);

    /* The empty quarter follows the views (seen in game code: func_L00_005940A0). */
    const int panel = texture != 0 && rac4_wide_held()
                      && RAC4_WORD(int32_t, SPLIT_SCREEN) == THREE_PLAYERS
                      && rac4_texture_image(texture, &quad.image);
    const int wide_panel = panel && openrac_game_picture_wider() > 1.001f;

    /* Each corner has two floats and its own colour (seen in game code: func_0044B278). */
    for (gaddr i = 0; i < 4; ++i) {
        const float x = GREF(float, points + 8u * i);
        const float y = GREF(float, points + 8u * i + 4u);

        /* A wide panel meets both edges exactly, without the console's half-pixel shift. */
        if (wide_panel) {
            quad.x[i] = x;
            quad.y[i] = y;
        } else {
            rac4_from_chip(
                chip_x(openrac_ps2_ftoi(x)), chip_y(openrac_ps2_ftoi(y)), &quad.x[i], &quad.y[i]
            );
        }

        quad.rgba[i] = GREF(uint32_t, colours + 4u * i);
    }

    /* In a campaign online each player's view fills the screen: no quarter is empty. */
    if (panel && rac4_coop_on()) {
        return;
    }

    /* GAME SCORE needs the same panel after the map's textures are gone. */
    if (panel) {
        quad.flags = OPENRAC_UI_SHADED | rac4_quad_flags(1);
        rac4_menu_keep_panel(&quad);
        rac4_draw_panel(&quad);
        return;
    }

    sample(
        &quad,
        0.0f,
        0.0f,
        (float)(1u << ((texture >> 26) & 0xFu)),
        (float)(1u << ((texture >> 30) & 0xFu))
    );
    quad.flags = OPENRAC_UI_SHADED;
    openrac_menu_box_drawn(quad.x, quad.y);

    /* Colour alone over the whole screen, a page's shade: the whole window's. */
    if (texture == 0
        && covers(
            (int)ceilf(quad.x[0]),
            (int)ceilf(quad.y[0]),
            (int)ceilf(quad.x[3] - quad.x[0]),
            (int)ceilf(quad.y[3] - quad.y[0])
        )) {
        rac4_wide(1);
        draw(&quad, 0);
        rac4_wide(0);
        return;
    }

    draw(&quad, texture);
}

/* 0x0044B800: a picture (the skins' and maps' previews) over the whole of the interface's part of the
 * screen, its image lying on the parallelogram `points` names: the image's sides run from the first
 * point to the second and to the third, and go on past them as the wrap says. */
void func_0044B800(gaddr points, gaddr colours, unsigned long long texture) {
    openrac_ui_quad quad;
    float p[3][2];
    int32_t area[4], corner[2];

    /* The game's own routines find the area and its view's corner, through words of its stack. */
    GFRAME(words, sizeof area);
    func_00448B40(RAC4_WORD(int32_t, CURRENT_VIEW), words, words + 4u, words + 8u, words + 12u);
    memcpy(corner, G(words), sizeof corner);
    func_00501E20(words, words + 4u, words + 8u, words + 12u);
    memcpy(area, G(words), sizeof area);

    /* What is drawn is placed from the view's corner. */
    for (int i = 0; i < 4; ++i) {
        area[i] -= corner[i >> 1];
    }

    for (gaddr i = 0; i < 3; ++i) {
        p[i][0] = openrac_ee_number(GREF(float, points + 8u * i));
        p[i][1] = openrac_ee_number(GREF(float, points + 8u * i + 4u));
    }

    const float ax = p[1][0] - p[0][0], ay = p[1][1] - p[0][1];
    const float bx = p[2][0] - p[0][0], by = p[2][1] - p[0][1];
    const float turn = ax * by - ay * bx;

    /* A picture with no area covers nothing. */
    if (turn == 0.0f) {
        return;
    }

    const float width = (float)(1u << ((texture >> 26) & 0xFu));
    const float height = (float)(1u << ((texture >> 30) & 0xFu));

    memset(&quad, 0, sizeof quad);

    for (int i = 0; i < 4; ++i) {
        const int x = area[(i & 1) != 0 ? 1 : 0], y = area[(i & 2) != 0 ? 3 : 2];
        const float dx = (float)x - p[0][0], dy = (float)y - p[0][1];

        rac4_from_chip(chip_x(x), chip_y(y), &quad.x[i], &quad.y[i]);
        quad.u[i] = (dx * by - dy * bx) / turn * width;
        quad.v[i] = (dy * ax - dx * ay) / turn * height;
    }

    colour(&quad, GREF(uint32_t, colours));
    draw(&quad, texture);
}

/* 0x0045EE90: a sprite turned about its centre (x, y), in sixteenths of a pixel; `h` is half its
 * side along the angle, `w` half the one across it. */
void func_0045EE90(
    float x, float y, float w, float h, float angle, int tw, int th, unsigned long long texture
) {
    const float along_x = h * func_00453940(angle), along_y = h * func_00453928(angle);
    const float across_x = -w * func_00453928(angle), across_y = w * func_00453940(angle);
    openrac_ui_quad quad;

    memset(&quad, 0, sizeof quad);

    /* The first two corners lie along the angle, every second one across it. */
    for (int i = 0; i < 4; ++i) {
        const float along = (i & 2) != 0 ? -1.0f : 1.0f, across = (i & 1) != 0 ? 1.0f : -1.0f;

        rac4_from_chip(
            openrac_ps2_ftoi(x + along * along_x + across * across_x) + rac4_offset_x() - 8,
            openrac_ps2_ftoi(y + along * along_y + across * across_y) + rac4_offset_y() - 8,
            &quad.x[i],
            &quad.y[i]
        );
        quad.u[i] = (i & 2) != 0 ? 0.0f : (float)tw;
        quad.v[i] = (i & 1) != 0 ? (float)th : 0.0f;
    }

    colour(&quad, TURNED_COLOUR);
    draw(&quad, texture);
}

/* Level 0's 0x005B1D30, shared by the levels. The target markers turn about a point given as
 * fractions of their width and height. Their first texel is 1 on each axis, even when mirrored. */
void func_L00_005B1D30(
    float x, float y, float width, float height, float angle, int columns, int rows,
    long long texture, long long z, int rgba, unsigned char flip_u, unsigned char flip_v,
    float pivot_u, float pivot_v
) {
    const float c = func_00453928(angle), s = func_00453940(angle);
    const float across_x = width * c, across_y = -width * s;
    const float down_x = height * s, down_y = height * c;
    openrac_ui_quad quad = {0};

    (void)z; /* The 2D layer draws in call order. */
    for (int i = 0; i < 4; ++i) {
        const int right = i & 1, above = i >> 1;
        const float u = right ? pivot_u : -(1.0f - pivot_u);
        const float v = above ? -pivot_v : 1.0f - pivot_v;
        const float px = x + across_x * u + down_x * v;
        const float py = y + across_y * u + down_y * v;

        rac4_from_chip(
            openrac_ps2_ftoi(px * 16.0f) + rac4_offset_x() - 8,
            openrac_ps2_ftoi(py * 16.0f) + rac4_offset_y() - 8,
            &quad.x[i],
            &quad.y[i]
        );
        quad.u[i] = right != (flip_u != 0) ? (float)columns : 1.0f;
        quad.v[i] = above != (flip_v != 0) ? (float)rows : 1.0f;
    }

    colour(&quad, (uint32_t)rgba);
    draw(&quad, (uint64_t)texture);
    sprite_texture((uint64_t)texture);
}

/* Level 0's 0x005B2130. The game lays out the health arcs a segment at a time, the track
 * before the remaining health. Each triangle takes the colour of its last vertex. */
void func_L00_005B2130(gaddr corners, gaddr uv, gaddr colours, long long texture, int clamp) {
    openrac_ui_quad quad = {0};

    for (gaddr i = 0; i < 4; ++i) {
        const uint32_t xy = GREF(uint32_t, corners + 8u * i);
        const uint32_t st = GREF(uint32_t, uv + 4u * i);

        rac4_from_chip((int)(xy & 0xFFFFu), (int)(xy >> 16), &quad.x[i], &quad.y[i]);
        quad.u[i] = (float)(st & 0x3FFFu) / 16.0f;
        quad.v[i] = (float)((st >> 16) & 0x3FFFu) / 16.0f;
        quad.rgba[i] = GREF(uint32_t, colours + 4u * i);
    }

    func_004E7990(8, clamp ? 5 : 0, 0);
    draw(&quad, (uint64_t)texture);
    sprite_texture((uint64_t)texture);
}

/* Level 0's 0x005CAD80. The HUD lookup returns the same width and height exponents as the
 * image table. The game draws the whole image before its spinning overlay. */
void func_L00_005CAD80(int index, int x, int y, int w, int h, int alpha) {
    const uint64_t texture = func_0045EC28(index);
    const int tw = 1 << ((texture >> 26) & 0xFu);
    const int th = 1 << ((texture >> 30) & 0xFu);
    openrac_ui_quad quad = {0};

    place(&quad, chip_x(x), chip_y(y), chip_x(x + w), chip_y(y + h));
    sample(&quad, 0.0f, 0.0f, (float)tw, (float)th);
    colour(&quad, (uint32_t)alpha << 24 | 0x7F7F7Fu);
    draw(&quad, texture);
    /* This draw sets the texture directly, without updating the game's cache. */
    func_004E7990(6, texture, 0);
}

/* The sprite files' shapes (0x004EE5C0): a list of points by their numbers, which 0x004EE370 and its
 * twins have put on the screen: a word each (x, then y in the high half) in the scratchpad. */
#define SHAPE_POINTS GUEST_SCRATCHPAD

/* Point `number`'s place on the game's screen. */
static void shape_point(unsigned number, float* x, float* y) {
    const uint32_t at = GREF(uint32_t, SHAPE_POINTS + 4u * number);

    rac4_from_chip((int)(at & 0xFFFFu), (int)(at >> 16), x, y);
}

/* 0x004EE5C0: one part of a shape in the colour `rgba`: filled quads of four points, or, with
 * `lines`, lines of two. */
void func_004EE5C0(gaddr shape, unsigned rgba, int lines) {
    const gaddr numbers = GREF(gaddr, shape + 0xCu);
    const unsigned count = GREF(uint16_t, shape + 0x12u);

    for (unsigned n = 0; n < count; ++n) {
        openrac_ui_quad quad;

        memset(&quad, 0, sizeof quad);
        colour(&quad, rgba);

        if (!lines) {
            for (unsigned i = 0; i < 4; ++i) {
                shape_point(GREF(uint8_t, numbers + 4u * n + i), &quad.x[i], &quad.y[i]);
            }

            draw(&quad, 0);
            continue;
        }

        float x[2], y[2];

        shape_point(GREF(uint8_t, numbers + 2u * n), &x[0], &y[0]);
        shape_point(GREF(uint8_t, numbers + 2u * n + 1u), &x[1], &y[1]);

        /* A line is a quad one pixel wide. */
        const float dx = x[1] - x[0], dy = y[1] - y[0];
        const float length = sqrtf(dx * dx + dy * dy);
        const float across_x = length > 0.0f ? -dy / length * 0.5f : 0.5f;
        const float across_y = length > 0.0f ? dx / length * 0.5f : 0.0f;

        for (int i = 0; i < 4; ++i) {
            const float side = (i & 1) != 0 ? -1.0f : 1.0f;

            quad.x[i] = x[i >> 1] + side * across_x;
            quad.y[i] = y[i >> 1] + side * across_y;
        }

        draw(&quad, 0);
    }
}
