/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked: the frame as a whole (libraries.tsv): its start and end, its clear, the covers and
 * fades over it, and the pictures put straight into it.
 *
 * The console's frame is a display list the game builds in one of two buffers while the hardware
 * draws the other, and a drawn frame is copied to the buffer shown. The port records what the game
 * draws as it draws it (openrac/frame.h) and hands the window the recording: the list is not sent,
 * and the copies between the console's buffers do nothing.
 */
#include <stdint.h>
#include <string.h>

#include "../../common/lib/picture_sides.h"
#include "draw_state.h"
#include "kept_picture.h"
#include "menu_backdrop.h"
#include "mp_probe.h"
#include "openrac/frame.h"
#include "openrac/game_host.h"
#include "openrac/ui.h"
#include "render.h"
#include "textures.h"
#include "views.h"

/* The display list: its write pointer, its two buffers, the one being built, their size, and the
 * bytes used last and at most (seen in game code: 0x004E7708). */
#define LIST_CURSOR 0x00221E20u
#define LIST_BUFFERS 0x00221E18u
#define LIST_CURRENT 0x00221E2Cu
#define LIST_USED 0x00221E30u
#define LIST_MOST 0x00221E38u
/* What the game waits for: a bit for the list and for each part the hardware has yet to draw. */
#define LIST_BUSY 0x002206E8u
#define LIST_BUSY_BITS 0x1F
/* The console's drawing channel, which a tick of the port is paced by. */
#define DRAWING_CHANNEL 0x10009000u

/* The view: width, height, and its centre's place from the screen's (0x00449BF8). */
#define VIEW 0x001D3F40u
/* The places of the console's buffers, in bytes: shown, drawn into, depth. */
#define BUFFERS 0x001DFCF0u
/* The colour the frame is cleared to (0x004594C8). */
#define CLEAR_COLOUR 0x0020C428u
/* The texture handle the display setup (0x004588D0) gives the frame copy. */
#define FRAME_COPY_TEXTURE (0x0020BCB0u + 8u * 8u)
/* The frames since the program started. */
#define FRAME_COUNT 0x002211CCu
/* The pictures a second a match with more than one hero is to have, as the game counts them: 30, or
 * 60 for one a field (0x006A9338). */
#define PICTURE_RATE 0x0021DF60u
/* Where the number of heroes of this console is. */
#define HEROES_HERE 0x0021DDA4u
/* The six sound groups' volumes the fade turns down (0x004494E8). */
#define VOLUMES 0x00171FC8u
#define VOLUME_GROUPS 6

void func_004E7638__game(void);
void func_004E7688__game(void);
void func_004E7638(void);
void func_004E7688(void);
void func_004E7708(void);
void func_004E7830(int mask);
void func_00459430(void);
int func_004E0858(void);
void func_004E7990(int name, unsigned long long word, int unused);
void func_0044DE80(int list, int name, unsigned long long word, int always);
int func_00138D70(int mode);

/* 0x004E7638: the list started over in its first buffer. */
void func_004E7638(void) {
    func_004E7638__game();
    openrac_frame_begin();
    rac4_ui_install();
}

/* The game adds up what a match's players, weapons, vehicles and map cost (0x006A9338), and one too
 * dear for the console gets 30 pictures a second: two steps of the game for each picture, which its
 * drawing and a wait on timer 1 stretch over two fields (level 0's 0x00595A20). Neither takes two
 * fields here, so both steps passed in one and the match ran at twice its speed. No match is too
 * dear for the port: every one has a step a field, 59.94 a second (the game's 60), as the small
 * ones on the disc. A split screen (0x005962F8) waits for a field after each of its two steps and
 * is left as it is. */
static void every_field(void) {
    const gaddr heroes = RAC4_WORD(gaddr, HEROES_HERE);

    if (RAC4_WORD(int32_t, PICTURE_RATE) == 30 && heroes && GREF(int32_t, heroes) < 2) {
        RAC4_WORD(int32_t, PICTURE_RATE) = 60;
    }
}

/* 0x004E7688: the other buffer: the next frame's drawing starts. */
void func_004E7688(void) {
    every_field();
    rac4_probe_steps();
    func_004E7688__game();

    /* A split screen's next view: the picture goes on. */
    if (rac4_views_drawing()) {
        return;
    }

    openrac_frame_begin();
    rac4_ui_install();
}

/* 0x004E7708: the frame is drawn. The game's own count of what it wrote is kept; nothing of it is
 * sent, and the parts it would wait for are done. */
void func_004E7708(void) {
    const int current = RAC4_WORD(int32_t, LIST_CURRENT);
    const gaddr buffer = GREF(gaddr, OPENRAC_DATA(LIST_BUFFERS) + 4u * (gaddr)current);
    const int32_t used = (int32_t)(RAC4_WORD(gaddr, LIST_CURSOR) - buffer);

    RAC4_WORD(int32_t, LIST_USED) = used;

    if (RAC4_WORD(int32_t, LIST_MOST) < used) {
        RAC4_WORD(int32_t, LIST_MOST) = used;
    }

    /* No list: the window draws the recording, all the views of a split screen in one. */
    if (!rac4_views_drawing()) {
        rac4_show_loading_page();
        openrac_frame_end();
        openrac_game_dma_send(DRAWING_CHANNEL, 0);
    }

    RAC4_WORD(int32_t, LIST_BUSY) &= ~LIST_BUSY_BITS;
}

/* The view's rectangle on the screen, in pixels; whether it is the whole screen. */
static int view_rect(float rect[4]) {
    const gaddr view = OPENRAC_DATA(VIEW);
    const int w = GREF(int32_t, view), h = GREF(int32_t, view + 4u);
    const int x = GREF(int32_t, view + 8u), y = GREF(int32_t, view + 0xCu);
    int width, height;

    rac4_screen_size(&width, &height);
    rect[0] = (float)x - (float)w * 0.5f;
    rect[1] = (float)y - (float)h * 0.5f;
    rect[2] = rect[0] + (float)w;
    rect[3] = rect[1] + (float)h;

    return w == width && h == height;
}

/* 0x004594C8: the view cleared, its depth too: to the frame's colour, or with `black` to black. */
void func_004594C8(int black) {
    /* With no list open the game leaves the previous picture and its tests alone. */
    if (RAC4_WORD(gaddr, LIST_CURSOR) == 0) {
        return;
    }

    const uint32_t rgba = black ? 0 : RAC4_WORD(uint32_t, CLEAR_COLOUR);
    float rect[4];

    rac4_ui_install();
    rac4_draw_everywhere();

    if (view_rect(rect)) {
        openrac_frame_clear(rgba, OPENRAC_CLEAR_COLOUR | OPENRAC_CLEAR_DEPTH);
        rac4_menu_cleared();
        return;
    }

    /* A split screen's view is cleared where it is, not on the canvas its 2D is laid out on. */
    rac4_view_covers(rect);
    openrac_frame_fill_depth(
        rect,
        rgba,
        OPENRAC_BLEND_OPAQUE,
        0,
        24,
        OPENRAC_DEPTH_ALWAYS,
        OPENRAC_WRITE_COLOUR | OPENRAC_WRITE_DEPTH
    );
}

/* The next cover in black at full strength only clears the frame (below). */
static int s_frame_clear;

/* Covers the view with the current blend or marks the start of a preview (0x00449BF8). */
void func_00449BF8(int red, int green, int blue, int alpha) {
    /* A preview can draw without terrain to mark where the world begins. Mark it at the first
     * full black clear so the labels and fade follow the model (seen in game code:
     * screen_effect_frame_draw and frame_draw_blacked_out). */
    if (s_frame_clear && (red | green | blue) == 0 && alpha >= 0x80) {
        s_frame_clear = 0;
        openrac_frame_world(OPENRAC_DRAW_MOBYS);
        return;
    }

    const uint32_t rgba = ((uint32_t)red & 0xFFu) | ((uint32_t)green & 0xFFu) << 8
                          | ((uint32_t)blue & 0xFFu) << 16 | ((uint32_t)alpha & 0xFFu) << 24;
    const int list = (int)OPENRAC_DATA(0x00221270u);
    const uint32_t depth = 0x31000000u | (RAC4_WORD(uint32_t, BUFFERS + 8u) >> 13);
    float rect[4];

    rac4_ui_install();
    /* The cover keeps the depth beneath it. The next strip can reuse the restored setting. */
    func_0044DE80(list, 0x4E, depth | 0x100000000ull, 0);
    rac4_draw_everywhere();

    if (!rac4_picture_covered(rgba)) {
        return;
    }

    /* A cover of the whole screen is one of the whole window. */
    if (view_rect(rect)) {
        openrac_frame_fill(NULL, rgba, rac4_blend() | OPENRAC_PICTURE_WHOLE);

        if (rgba == 0x80000000u) {
            rac4_menu_covered();
        }
    } else {
        rac4_view_covers(rect);
        openrac_frame_fill(rect, rgba, rac4_blend());
    }

    func_0044DE80(list, 0x4E, depth, 0);
}

/* The frames of mobys alone: a weapon's upgrade (level 0's 0x0067FAE0, game mode 8) and a moby's own
 * screen (0x005AF6F8, mode 7). Each covers the view in black at full strength, which clears the
 * console's buffer, then draws the mobys and the effects. Here that cover lay over the weapon, its
 * card and its noise, and only the words were seen; the window starts such a tick from black by
 * itself (rac3-pal/host/ui2d.c, func_L01_004CA8C8 and func_L01_00403C48). The upgrade's fade, which
 * comes after its frame, is still drawn.
 *
 * The upgrade's picture is made for 4:3: its backdrop is widened here (world_quad.c), its frame's
 * corner pieces go to the sides in the profile (parts_in_wide_picture). */
void func_L00_0067FAE0__game(void);
void func_L00_005AF6F8__game(void);

void func_L00_0067FAE0(void) {
    s_frame_clear = 1;
    rac4_quads_wide = 1;
    func_L00_0067FAE0__game();
    rac4_quads_wide = 0;
    s_frame_clear = 0;
}

void func_L00_005AF6F8(void) {
    s_frame_clear = 1;
    func_L00_005AF6F8__game();
    s_frame_clear = 0;
}

/* 0x004DCCB8: the view's alpha set to full, its colour kept (the blend adds none of the source):
 * what the shadows are marked in. */
void func_004DCCB8(void) {
    openrac_ui_quad quad;
    float rect[4];

    memset(&quad, 0, sizeof quad);
    rac4_ui_install();
    view_rect(rect);

    for (int i = 0; i < 4; ++i) {
        quad.x[i] = rect[(i & 1) != 0 ? 2 : 0];
        quad.y[i] = rect[(i & 2) != 0 ? 3 : 1];
        quad.rgba[i] = 0x80808080u;
    }

    quad.flags = OPENRAC_UI_FLAT | OPENRAC_UI_MASK;
    openrac_ui_draw_quad(&quad);
    /* The settings it was drawn with hold on. */
    func_004E7990(0x42, 0x64, 0);
    func_004E7990(0x47, 0x35001, 0);
}

/* A frame of the fade ends: drawn, shown, and counted. */
static void fade_frame_done(void) {
    func_004E7830(1);
    func_00138D70(0);
    RAC4_WORD(int32_t, FRAME_COUNT) += 1;
}

/* 0x004494E8: the picture faded to black over `frames` frames, the sound too with `sound`. Each frame
 * darkens the picture shown, which the window keeps. */
void func_004494E8(int frames, int sound) {
    const int step = frames != 0 ? 1024 / frames : 0;

    fade_frame_done();
    func_004E7638();

    for (int i = frames - 1; i >= 0; --i) {
        for (gaddr group = 0; sound && group < VOLUME_GROUPS; ++group) {
            int32_t* volume = &GREF(int32_t, OPENRAC_DATA(VOLUMES) + 4u * group);

            *volume = *volume > step ? *volume - step : 0;
        }

        if (sound) {
            func_004E0858();
        }

        func_00459430();
        func_004E7990(0x42, 0x8000000044ull, 0);
        rac4_draw_everywhere();
        openrac_frame_fill(
            NULL,
            (uint32_t)(0x80 - (i << 7) / (i + 1)) << 24,
            OPENRAC_BLEND_MIX | OPENRAC_PICTURE_WHOLE
        );
        /* A blank with no list sent keeps the last picture; this step's is ended here for it. */
        rac4_show_loading_page();
        openrac_frame_end();
        fade_frame_done();
        func_004E7708();
        func_004E7688();
    }

    fade_frame_done();
    func_004E7638();
    func_00459430();
    func_004594C8(1);
}

/* 0x004E7E58: a picture of `width` by `height` 32-bit pixels at `data` put in the place `at` (bytes).
 * In the buffer the frame is drawn in it is drawn at once, over all there is; anywhere else its handle
 * names it. Returns its handle. */
unsigned long long func_004E7E58(gaddr data, int at, int width, int height) {
    unsigned width_log2 = 0, height_log2 = 0;

    while ((1 << width_log2) < width) {
        ++width_log2;
    }

    while ((1 << height_log2) < height) {
        ++height_log2;
    }

    rac4_texture_place_rows(at >> 8, data, height);

    if (at == GREF(int32_t, OPENRAC_DATA(BUFFERS + 4u))) {
        const openrac_game_ui_image image =
            {.pixels = data, .width = (uint16_t)width, .height = (uint16_t)height, .bits = 32};
        const float rect[4] = {0.0f, 0.0f, (float)width, (float)height};
        int screen_width, screen_height;

        rac4_ui_install();
        rac4_screen_size(&screen_width, &screen_height);

        if (width >= screen_width && height >= screen_height) {
            openrac_picture_sides_joined(RAC4_PICTURE_SIDES, G(data & 0x01FFFFFFu), width, height);
        }

        openrac_frame_picture_image(
            &image,
            width == screen_width && height == screen_height ? NULL : rect,
            0x80808080u,
            OPENRAC_BLEND_OPAQUE
        );
    }

    return (unsigned long long)(unsigned)(at >> 8) | ((unsigned long long)(width >> 6) << 14)
           | ((unsigned long long)width_log2 << 26) | ((unsigned long long)height_log2 << 30)
           | (1ull << 34);
}

/* The console's copies of the drawn frame to the one shown, and the environment that points at it:
 * the window shows what was drawn. What they set holds for the drawing after them all the same. */

/* 0x004596E0: the shown buffer drawn into from here on, over the drawn frame's copy: no depth
 * there, so none is tested or written. */
void func_004596E0(void) {
    rac4_whole_screen();
    rac4_draw_everywhere();
    func_004E7990(0x4C, 0, 0);
    func_004E7990(0x4E, 0x100000000ull, 0);
}

/* 0x004597B8: the drawn frame put on the shown one. */
void func_004597B8(int alternate) {
    (void)alternate;
    rac4_after_copy();
}

/* 0x004F5428: the same, by the transitions' own setting. */
void func_004F5428(void) {
    rac4_after_copy();
}

/* 0x00459758: the drawn frame copied where the next one's effects read it. */
void func_00459758(void) {
    /* Its settings (0x0020BCB0) hold on: drawn everywhere with no depth written, the image held at
     * its edges and filtered. */
    func_004E7990(0x47, 0x31001, 0);
    func_004E7990(0x08, 0x5, 0);
    func_004E7990(0x14, 0x100000261ull, 0);
    func_004E7990(6, RAC4_WORD(uint64_t, FRAME_COPY_TEXTURE), 0);
}

/* The levels point at the same prepared settings through their own entry point. */
void func_L00_005C50F8(void) {
    func_00459758();
}

/* The screen glow, as Up Your Arsenal's (rac3-pal/host/screen.c): each frame that something drew
 * with the glow's blend, the console copies the frame at 256 x 256, keeps what its alpha is above
 * 0x80, by how much (the palette 0x004F9D38 makes: alpha less 0x7F), shrinks and blurs it, and adds
 * it back. The window's world marks what glows and adds it (docs/port/SCREEN_EFFECTS.md, The marked
 * glow), from the game's strength. */

/* The room the glow's buffers take in the console's memory, which the effects' own copies of the
 * frame (host/textures.c) look at. */
#define GLOW_ROOM_WORD 0x002209BCu
#define GLOW_STRENGTH 0x002209D0u
#define GLOW_ROOM 0x6000

/* 0x004FA8D0: the copy, shrunk and blurred. */
void func_004FA8D0(void) {
    RAC4_WORD(int32_t, GLOW_ROOM_WORD) = GLOW_ROOM;
}

/* 0x004FAAA8: the glow over the frame. */
void func_004FAAA8(void) {
    RAC4_WORD(int32_t, GLOW_ROOM_WORD) = 0;

    openrac_frame_world_glow(RAC4_WORD(uint32_t, GLOW_STRENGTH));
}

/* Weather (level 0's 0x0068E1C0) and the Colorblind cheat share the end of one view.
 * Keep the game's choice of layers, lightning, wind and two scrolling texture mappings.
 * 0x004FB940 closes this group before the reticle and HUD, even with all effects off. */
#define WEATHER_RECORD GREF(gaddr, OPENRAC_LDATA(0, 0x002202F8u))
#define VIEW_PLANES OPENRAC_DATA(0x00237240u)

static openrac_atmosphere s_air;
static int s_weather_copy;

int func_L00_0068BD20(int layer, gaddr colours, gaddr corners, int scaled);
unsigned long long func_00448F98(int number);
void func_004F8778__game(
    int texture, int width, int height, int add, int distance, int weight, unsigned rgb, unsigned z
);
void func_004FB940__game(void);

/* The current view is the source of both tints. 004F7FD8 builds the blur from record +50. */
void func_L00_0068C370(void) {
    s_weather_copy = 1;
}

/* The part of a whole weather picture that the player sees, including the extra width. */
typedef struct {
    float w, h, wider;
} weather_size;

static weather_size weather_view(void) {
    const float wider = openrac_game_picture_wider();
    weather_size view = {wider, 1.0f, wider};
    float rect[4];

    if (rac4_view_covers(rect)) {
        int width, height;

        rac4_screen_size(&width, &height);
        view.w = (rect[2] - rect[0]) / (float)width;
        view.h = (rect[3] - rect[1]) / (float)height;
    }
    return view;
}

/* 00688B08 gives corners in sixteenths of a texel. 004F8778 reads the view's fraction of the
 * 256 x 208 picture from its top left. Extend that interval symmetrically on wider screens. */
static void weather_uv(float out[8], gaddr corners, const openrac_game_ui_image* image) {
    const weather_size view = weather_view();

    for (gaddr axis = 0; axis < 2; ++axis) {
        const gaddr at = corners + 4u * axis;
        const float unit = 16.0f * (float)(axis == 0 ? image->width : image->height);
        const float left = GREF(float, at), right = GREF(float, at + 8u);
        const float bottom_left = GREF(float, at + 16u), bottom_right = GREF(float, at + 24u);

        for (gaddr i = 0; i < 4; ++i) {
            const float x = view.w * (0.5f / view.wider + ((i & 1) ? 0.5f : -0.5f));
            const float y = (i & 2) ? view.h : 0.0f;
            const float top = left + (right - left) * x;
            const float bottom = bottom_left + (bottom_right - bottom_left) * x;

            out[2 * i + axis] = (top + (bottom - top) * y) / unit;
        }
    }
}

/* Each weather record uses at most one of the two texture slots. The two draws of that
 * texture are weighted and summed. Their order depends on the phase but their sum does not. */
void func_L00_0068BEE0(gaddr cursor, int layer) {
    (void)cursor;
    const int number = GREF(uint8_t, WEATHER_RECORD + 0x68u + (gaddr)layer);

    if (!number) {
        return;
    }

    GFRAME(words, 16u + 64u);
    const gaddr corners = words + 16u;

    if (!func_L00_0068BD20(layer, words, corners, 1)
        || !rac4_texture_image(func_00448F98(number), &s_air.veil)) {
        return;
    }

    /* When only slot one is present (Ghost Station), 0068E1C0 skips 0068C840.
     * The blend then reads the world's original alpha, still subject to the depth test. */
    s_air.veil_uses_alpha = layer == 1 && !s_weather_copy;
    for (gaddr i = 0; i < 2; ++i) {
        s_air.colour[i] = GREF(uint32_t, words + i * 4u);
        weather_uv(s_air.uv[i], corners + i * 32u, &s_air.veil);
    }
}

/* Mode 1 uses the eased depth ramp (004F7ED8), mode 0 the supplied fixed weight. Glow
 * has its own native call. Leave the unrelated dormant soften route with the game. */
void func_004F8778(
    int texture, int width, int height, int add, int distance, int weight, unsigned rgb, unsigned z
) {
    if (height == 208) {
        s_air.veil_add = add;
    } else if (s_weather_copy) {
        if (distance) {
            s_air.distance_tint = rgb | 0x80000000u;
            s_air.distance_add = add;
        } else {
            s_air.fixed_tint = rgb | ((uint32_t)weight << 24);
            s_air.fixed_add = add;
        }
    } else {
        func_004F8778__game(texture, width, height, add, distance, weight, rgb, z);
    }
}

/* Colorblind and Sepia Tone: the strips put green in alpha. The last rectangle multiplies
 * its RGB by that alpha. The two settings are still current for what follows. */
void func_L00_0068AC58(int red, int green, int blue) {
    s_air.monochrome = (unsigned)red | (unsigned)green << 8 | (unsigned)blue << 16 | 0x80000000u;
    func_004E7990(0x47, 0x30000, 0);
    func_004E7990(0x42, 0x8000000098ull, 0);
}

void func_004FB940(void) {
    if (s_air.distance_tint || s_air.fixed_tint || s_air.veil.pixels || s_air.monochrome) {
        openrac_screen_effect effect = {0};

        effect.kind = OPENRAC_SCREEN_ATMOSPHERE;
        effect.atmosphere = &s_air;
        if (s_weather_copy) {
            s_air.view_height = weather_view().h;
            effect.blur = GREF(uint32_t, WEATHER_RECORD + 0x50u);
        }
        if (s_air.distance_tint || s_air.veil.pixels) {
            effect.depth = 0xFFFFu;
            effect.near_plane = GREF(float, VIEW_PLANES + 0xA0u) / 1024.0f;
            effect.far_plane = GREF(float, VIEW_PLANES + 0xA4u) / 1024.0f;
        }
        openrac_frame_screen_effect(&effect);
    }
    s_air = (openrac_atmosphere){0};
    s_weather_copy = 0;
    func_004FB940__game();
}
