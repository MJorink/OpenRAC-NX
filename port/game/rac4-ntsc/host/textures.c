/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked: which image of the game's memory a texture handle names (libraries.tsv).
 *
 * The 2D routines are given a handle: the places the game gave a picture and its palette, the
 * picture's kind and its sides as powers of two. The game's getters make handles (an effect texture
 * by its number, a HUD texture, a picture file, a font page) and give the places out afresh for
 * each part of a frame. Each getter is followed here: it runs as the game's, and where its picture
 * and palette lie in memory is noted under their places. A quad then names its image by address,
 * and no place goes any further.
 */
#include "textures.h"

#include <string.h>

#include "../../common/lib/effect_texture.h"
#include "../../common/lib/strip_state.h"
#include "draw_state.h"
#include "openrac/game_host.h"

/* The effect textures: 16-byte records by number (handle, picture and palette offsets in 64 bytes,
 * log2 sides, kind), and the address the offsets start from (seen in game code: 0x00448F98). */
#define EFFECT_TEXTURES 0x00237D40u
#define EFFECT_DATA 0x0022120Cu
/* The HUD bank's tables: number -> (palette, picture), pictures, palettes (0x0045EC28). */
#define HUD_PAIRS (0x0023F430u + 0x14u)
#define HUD_IMAGES (0x0023F430u + 0x18u)
#define HUD_PALETTES (0x0023F430u + 0x1Cu)
/* The places of the frame's buffers, in bytes: shown, drawn in, depth. */
#define FRAME_BUFFERS 0x001DFCF0u

enum {
    PLACES = 0x4000,
    /* A picture file's mark, "PIF2", and where its palette starts. */
    PICTURE_MARK = 0x50494632,
    PICTURE_PALETTE = 0x20,
    /* The kinds: 4 bits a texel, 8 bits (0x1B the same kept elsewhere), and 0x80 for texels in the
     * game's own order. */
    KIND_4 = 0x14,
    KIND_8 = 0x13,
    KIND_8_HIGH = 0x1B,
    KIND_TILED = 0x80,
};

/* What is in each place: a game address, its lowest bit set for tiled texels. */
static gaddr s_places[PLACES];
/* The rows of the picture in each place that has fewer than its handle says; 0: as it says. */
static uint16_t s_rows[PLACES];
/* Whether the game drew into the place itself: an off-screen panel (render_panel.c). */
static uint8_t s_drawn[PLACES];

void rac4_texture_place(int block, gaddr data) {
    s_places[(unsigned)block % PLACES] = data & ~1u;
    s_rows[(unsigned)block % PLACES] = 0;
    s_drawn[(unsigned)block % PLACES] = 0;
}

void rac4_texture_place_rows(int block, gaddr data, int rows) {
    rac4_texture_place(block, data);
    s_rows[(unsigned)block % PLACES] = (uint16_t)rows;
}

void rac4_texture_place_tiled(int block, gaddr data) {
    rac4_texture_place(block, data);
    s_places[(unsigned)block % PLACES] |= 1u;
}

void rac4_texture_drawn_into(int block) {
    s_places[(unsigned)block % PLACES] = 0;
    s_rows[(unsigned)block % PLACES] = 0;
    s_drawn[(unsigned)block % PLACES] = 1;
}

/* The places a handle holds. */
static int picture_place(uint64_t texture) {
    return (int)(texture & 0x3FFFu);
}

static int palette_place(uint64_t texture) {
    return (int)((texture >> 37) & 0x3FFFu);
}

int rac4_texture_panel(uint64_t texture) {
    return s_drawn[picture_place(texture)];
}

int rac4_texture_frame(uint64_t texture, float* width, float* height) {
    /* A place in the first buffers (0x001DFCF0, bytes: shown, drawn in), 32-bit texels, 512 a side. */
    const uint64_t shape = texture & ~0x3FFFull;
    const int place = picture_place(texture);

    if (openrac_effect_frame_copy(texture)) {
        *width = (float)(1u << ((texture >> 26) & 0xFu));
        *height = (float)(1u << ((texture >> 30) & 0xFu));
        return 1;
    }

    if (shape == 0x664020000ull
        && (place == RAC4_WORD(int32_t, FRAME_BUFFERS) >> 8
            || place == RAC4_WORD(int32_t, FRAME_BUFFERS + 4u) >> 8)) {
        int screen_width, screen_height;

        rac4_screen_size(&screen_width, &screen_height);
        *width = (float)screen_width;
        *height = (float)screen_height;
        return 1;
    }

    return 0;
}

int rac4_strip_image(uint64_t texture, openrac_game_ui_image* out) {
    float width, height;

    if (rac4_texture_frame(texture, &width, &height)) {
        return OPENRAC_STRIP_PICTURE;
    }

    /* Weather seen through an opening (level 0, 0068E1C0). The game's strip samples
     * a 32-bit copy of this view at the screen positions projected by 004963C8. */
    if ((texture & ~0x3FFFull) == 0x620010000ull) {
        const uint32_t copy = GREF(uint32_t, OPENRAC_LDATA(0, 0x00223084u));

        if (copy && (copy >> 8) == (uint32_t)picture_place(texture)) {
            return OPENRAC_STRIP_PICTURE;
        }
    }

    return rac4_texture_image(texture, out) ? OPENRAC_STRIP_IMAGE : OPENRAC_STRIP_NO_IMAGE;
}

int rac4_texture_image(uint64_t texture, openrac_game_ui_image* out) {
    const gaddr pixels = s_places[picture_place(texture)];
    const gaddr palette = s_places[palette_place(texture)];
    const unsigned kind = (unsigned)(texture >> 20) & 0x3Fu;
    const unsigned width_log2 = (unsigned)(texture >> 26) & 0xFu;
    const unsigned height_log2 = (unsigned)(texture >> 30) & 0xFu;
    const int indexed = kind == KIND_4 || kind == KIND_8 || kind == KIND_8_HIGH;

    /* Nothing noted there, or a side the game has no picture of. */
    if ((pixels & ~1u) == 0 || width_log2 > 10 || height_log2 > 10 || (indexed && palette == 0)) {
        return 0;
    }

    /* The frame's own kinds are not pictures. */
    if (!indexed && kind != 0) {
        return 0;
    }

    out->pixels = pixels & ~1u;
    out->palette = indexed ? palette & ~1u : 0;
    out->width = (uint16_t)(1u << width_log2);
    out->height = (uint16_t)(1u << height_log2);
    out->bits = !indexed ? 32 : kind == KIND_4 ? 4 : 8;
    out->swizzled = out->bits != 8 ? 0 : OPENRAC_UI_SWIZZLED_PALETTE;
    out->reserved[0] = out->reserved[1] = 0;

    if (s_rows[picture_place(texture)] != 0) {
        out->height = s_rows[picture_place(texture)];
    }

    if (indexed && (pixels & 1u) != 0) {
        out->swizzled |= (OPENRAC_UI_SWIZZLED_PIXELS | OPENRAC_UI_SWIZZLED_UPRIGHT);
    }

    return 1;
}

unsigned long long func_00448F98__game(int number);
unsigned long long func_0045EC28__game(int number);
unsigned long long func_00464778__game(gaddr picture);
int func_00449120__game(int data, int width_log2, int height_log2, int kind);
int func_00449298__game(int data, int kind);

/* The round light most effects add to the picture. On the disc its edge texels are not black (up to
 * 29 of 193), so each distant light stands in a faint square. Our choice, not the console's: the
 * edge's level is taken from the whole light, and what is left stretched so that its middle stays as
 * bright. All its texels are grey, and its palette is its own. */
enum { LIGHT = 0x2C, LIGHT_EDGE = 29, LIGHT_MIDDLE = 193, PALETTE_COLOURS = 256 };

/* Changes the light's palette once after each load: the colours the disc has first tell that it is
 * still the disc's. */
static void clear_light_edge(gaddr palette) {
    static const uint32_t disc[4] = {0x80ABABABu, 0x80565656u, 0x80ACACACu, 0x80575757u};

    if (palette > openrac_guest_ram_size - 4u * PALETTE_COLOURS
        || memcmp(G(palette), disc, sizeof disc) != 0) {
        return;
    }

    for (gaddr at = palette; at < palette + 4u * PALETTE_COLOURS; at += 4u) {
        const uint32_t colour = GREF(uint32_t, at), level = colour & 0xFFu;
        const uint32_t above = level > LIGHT_EDGE ? level - LIGHT_EDGE : 0u;
        const uint32_t middle = LIGHT_MIDDLE - LIGHT_EDGE;
        const uint32_t grey = (above * LIGHT_MIDDLE + middle / 2u) / middle;

        GREF(uint32_t, at) = (colour & 0xFF000000u) | grey * 0x010101u;
    }
}

/* The effect texture that shapes a patch of heat haze, and its handle. */
enum { HAZE_MASK = 0x3B };
static uint64_t s_haze_mask;

int rac4_texture_haze_mask(uint64_t texture) {
    return s_haze_mask != 0 && texture == s_haze_mask;
}

/* 0x00448F98: an effect texture's handle by its number. A negative one is a buffer of the frame's. */
unsigned long long func_00448F98(int number) {
    const unsigned long long texture = func_00448F98__game(number);

    if (number >= 0) {
        const gaddr entry = OPENRAC_DATA(EFFECT_TEXTURES) + 16u * (gaddr)number;
        const gaddr data = RAC4_WORD(gaddr, EFFECT_DATA);
        const gaddr palette = data + 64u * GREF(uint16_t, entry + 10u);

        if (number == LIGHT) {
            clear_light_edge(palette);
        }

        /* Another texture may take the mask's place. */
        if (number == HAZE_MASK) {
            s_haze_mask = texture;
        } else if (texture == s_haze_mask) {
            s_haze_mask = 0;
        }

        /* The game sends these texels as they lie, in its own order. */
        rac4_texture_place_tiled(
            picture_place(texture), data + 64u * GREF(uint16_t, entry + 8u)
        );
        rac4_texture_place(palette_place(texture), palette);
    }

    return texture;
}

/* 0x0045EC28: a HUD texture's handle by its number. */
unsigned long long func_0045EC28(int number) {
    const unsigned long long texture = func_0045EC28__game(number);
    const gaddr pair = RAC4_WORD(gaddr, HUD_PAIRS) + 4u * (gaddr)number;
    const gaddr palette = RAC4_WORD(gaddr, HUD_PALETTES) + 8u * (gaddr)GREF(int16_t, pair);
    const gaddr image = RAC4_WORD(gaddr, HUD_IMAGES) + 8u * (gaddr)GREF(int16_t, pair + 2u);

    rac4_texture_place(picture_place(texture), GREF(gaddr, image));
    rac4_texture_place(palette_place(texture), GREF(gaddr, palette));

    return texture;
}

/* 0x00464778: a picture file's handle: its palette and texels follow its header. */
unsigned long long func_00464778(gaddr picture) {
    const unsigned long long texture = func_00464778__game(picture);

    /* Anything else gets the game's stand-in handle. */
    if (GREF(uint32_t, picture) != PICTURE_MARK) {
        return texture;
    }

    const unsigned kind = GREF(uint32_t, picture + 0x10u);
    const gaddr palette = picture + PICTURE_PALETTE;
    const gaddr texels = palette + ((kind & 0x7Fu) == KIND_4 ? 0x40u : 0x400u);

    rac4_texture_place(palette_place(texture), palette);

    if ((kind & KIND_TILED) != 0) {
        rac4_texture_place_tiled(picture_place(texture), texels);
    } else {
        rac4_texture_place(picture_place(texture), texels);
    }

    return texture;
}

/* 0x00449120: a font page's picture given its place. The print's set-up (0x00454060) sends each as a
 * picture of half its sides with wider texels: its texels are in the game's own order. */
int func_00449120(int data, int width_log2, int height_log2, int kind) {
    const int block = func_00449120__game(data, width_log2, height_log2, kind);

    rac4_texture_place_tiled(block, (gaddr)data);

    return block;
}

/* 0x00449298: a font page's palette given its place. */
int func_00449298(int data, int kind) {
    const int block = func_00449298__game(data, kind);

    rac4_texture_place(block, (gaddr)data);

    return block;
}

/* 0x0045F200: a picture put in the place `block` once and drawn from then on (the HUD bank's, from
 * a buffer the game may use again): its bytes are kept as they are now. */
void func_0045F200(int data, int block, int kind, int width_log2, int height_log2, int now) {
    const uint32_t texels = 1u << (width_log2 + height_log2);

    (void)now;
    openrac_game_image_keep((gaddr)data, kind == KIND_4 ? texels / 2u : kind == 0 ? texels * 4u : texels);
    rac4_texture_place(block, (gaddr)data);
}
