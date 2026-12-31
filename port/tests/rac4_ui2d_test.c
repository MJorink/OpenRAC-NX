/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked's 2D layer with no disc and no window: its draw routines are called as the game calls
 * them, on game memory laid out as the game lays it, and what reaches the shared 2D layer and the
 * recorder is checked.
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../game/common/lib/strip_state.h"
#include "../game/common/lib/ui_state.h"
#include "../game/rac4-ntsc/host/menu_backdrop.h"
#include "../game/rac4-ntsc/host/menu_font.h"
#include "../game/rac4-ntsc/host/mp_front_live.h"
#include "../game/rac4-ntsc/host/rac4_game.h"
#include "../game/rac4-ntsc/host/render.h"
#include "../game/rac4-ntsc/host/textures.h"
#include "../game/rac4-ntsc/host/views.h"
#include "game/rac4-ntsc/host/draw_state.h"
#include "openrac/frame.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/ui.h"

/* The routines under test, by the game's names. */
void func_00449E98(int y0, int y1, int x0, int x1, unsigned long long rgba);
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
);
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
);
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
);
void func_0044B278(gaddr points, gaddr colours, unsigned long long texture);
void func_0044B800(gaddr points, gaddr colours, unsigned long long texture);
void func_0045EE90(
    float x, float y, float w, float h, float angle, int tw, int th, unsigned long long texture
);
void func_L00_005B1D30(
    float x,
    float y,
    float width,
    float height,
    float angle,
    int columns,
    int rows,
    long long texture,
    long long z,
    int rgba,
    unsigned char flip_u,
    unsigned char flip_v,
    float pivot_u,
    float pivot_v
);
void func_L00_005B2130(gaddr corners, gaddr uv, gaddr colours, long long texture, int clamp);
void func_L00_005CAD80(int index, int x, int y, int w, int h, int alpha);
void func_004EE5C0(gaddr shape, unsigned rgba, int lines);
void func_004E7990(int name, unsigned long long word, int unused);
void func_004E7A70(int x0, int x1, int y0, int y1);
void func_004E7708(void);
void func_004594C8(int black);
void func_00449BF8(int red, int green, int blue, int alpha);
void func_00459430(void);
void func_0044DB58(gaddr list, gaddr record, gaddr matrix, int flags);
void func_005002A8(gaddr page);
void func_L00_005B0A10(void);
void func_L00_005940A0(void);
int func_00448A68(int player);
gaddr func_00448A20(int layout);
void func_004FA8D0(void);
void func_004FAAA8(void);
void func_L00_0068C370(void);
void func_L00_0068BEE0(gaddr cursor, int layer);
void func_004F8778(
    int texture, int width, int height, int add, int distance, int weight, unsigned rgb, unsigned z
);
void func_L00_0068AC58(int red, int green, int blue);
void func_004FB940(void);
void func_0050C2B0(gaddr element, gaddr rect, int arg, float opacity);
void func_0044DE80(int list, int name, unsigned long long word, int always);
void func_004597B8(int alternate);
void func_00459758(void);
void func_L00_005C50F8(void);
unsigned long long func_004E7E58(gaddr data, int at, int width, int height);
unsigned long long func_00448F98(int number);
unsigned long long func_0045EC28(int number);

/* No panel is open here (host/render_panel.c). */
void openrac_panel_close(gaddr cursor) {
    (void)cursor;
}

/* No draw callback runs here (host/wide_view.c, host/render.c). */
/* mp_probe.c counts the steps of the game; nothing here looks at them. */
void rac4_probe_steps(void);

void rac4_probe_steps(void) {}

gaddr rac4_draw_owner;
gaddr rac4_draw_callback;
unsigned rac4_draw_ordinal;
int rac4_in_world_quad;
int rac4_in_corner_quad;

void func_0044DAB0__game(gaddr arrays, int flags) {
    (void)arrays;
    (void)flags;
}

void func_L01_0054FF10__game(gaddr arrays, gaddr matrix, int flags) {
    (void)arrays;
    (void)matrix;
    (void)flags;
}

static uint8_t* memory;
uint8_t* openrac_guest_base;
uint32_t openrac_guest_ram_size = 0x02000000u;
gaddr openrac_relocate_low, openrac_relocate_high;
gaddr openrac_guest_sp = 0x01F00000u;

gaddr openrac_relocate_data(gaddr address) {
    return address;
}

gaddr openrac_guest_frame(uint32_t size) {
    openrac_guest_sp -= (size + 15u) & ~15u;
    return openrac_guest_sp;
}

static void check(int ok, int line) {
    if (!ok) {
        fprintf(stderr, "rac4 2D check failed at line %d\n", line);
        exit(1);
    }
}

#define CHECK(value) check((value), __LINE__)
#define NEAR(a, b) (fabsf((a) - (b)) < 0.001f)

/* The frame's own picture: how often it was kept and drawn, and how last. */
static float frame_rect[4], frame_cut[4];
static int side_pictures, side_size[2];
static uint8_t side_pixel[4], side_seam;
static int snapshots, frame_pictures, frame_whole, frame_blend, cut_on;
static openrac_game_quad world_quad;
static int world_quads;

/* What reached the shared layer and the recorder last, and how often. */
static openrac_ui_quad quad;
/* The one before it. */
static openrac_ui_quad quad_before;
static openrac_ui_glyph glyph;

/* Enough to keep both lines of the longest label. */
enum {
    KEY_LETTERS = 12
};

static openrac_ui_glyph key_letters[KEY_LETTERS];
static float key_edge[4]; /* Outer rectangle of the last replacement key. */
static openrac_game_ui_image picture;
static float scissor[4];
static int rects, quads, glyphs, fills, clears, pictures, scissors, whole_scissors, sends, ends;
static uint32_t fill_colour, clear_colour, sent_chain = 1;
static int fill_blend;

/* The whole window drawn over, the split screen's view, and the switch of the wide corners. */
static int wide_now, wides, quads_wide, views, ended_views;
static openrac_ui_split_view view_drawn;
static const unsigned char fix_on = 1;

void openrac_frame_wide(int asked) {
    wides += asked && !wide_now;
    wide_now = asked;
}

/* The split frame holds the window wide across its draws until the HUD releases it. */
static int wide_held;

void rac4_wide_holds(int on) {
    wide_held = on;
    openrac_frame_wide(on);
}

void rac4_wide(int on) {
    openrac_frame_wide(on || wide_held);
}

int rac4_wide_held(void) {
    return wide_held;
}

void openrac_ui_view(const openrac_ui_split_view* view) {
    CHECK(!wide_now);

    if (view == NULL) {
        ++ended_views;
        return;
    }

    view_drawn = *view;
    ++views;
}

const unsigned char* openrac_game_fix(const char* key) {
    CHECK(strcmp(key, "fix_wide_scope") == 0);
    return &fix_on;
}

int openrac_ui_draw_quad(const openrac_ui_quad* q) {
    quads_wide += wide_now;
    quad_before = quad;
    quad = *q;
    ++quads;
    return 1;
}

int openrac_ui_draw_glyph(const openrac_ui_glyph* g) {
    glyph = *g;
    key_letters[glyphs % KEY_LETTERS] = *g;
    ++glyphs;
    return 1;
}

void openrac_ui_scissor(const float* rect) {
    cut_on = rect != NULL;
    if (rect != NULL) {
        memcpy(scissor, rect, sizeof scissor);
        ++scissors;
    } else {
        ++whole_scissors;
    }
}

void openrac_frame_snapshot(uint32_t id) {
    CHECK(id == 0x52340010u);
    ++snapshots;
}

/* The last world must be drawn before its missing quarter. */
static unsigned programs;
static int world_kept, world_at;

void openrac_frame_snapshot_world(uint32_t id) {
    CHECK(id == 0x52340014u);
    ++world_kept;
}

void openrac_frame_picture(uint32_t id, const float* rect, uint32_t rgba, int blend) {
    /* GAME SCORE darkens the match over the whole window. */
    if (id == 0x52340014u) {
        CHECK(rect == NULL && rgba == 0x80202020u);
        world_at = quads;
        return;
    }

    /* The sides beside a full-screen picture. */
    if (id == 0x52340011u) {
        CHECK(rect == NULL && blend == (OPENRAC_BLEND_OPAQUE | OPENRAC_PICTURE_WHOLE));
        ++side_pictures;
        return;
    }

    CHECK(id == 0x52340010u && rgba != 0);
    frame_whole = rect == NULL;
    frame_blend = blend;

    if (rect != NULL) {
        CHECK(cut_on);
        memcpy(frame_rect, rect, sizeof frame_rect);
        memcpy(frame_cut, scissor, sizeof frame_cut);
    }

    ++frame_pictures;
}

/* The sides' picture as it was given: its size, its first pixel, and the last before the picture's edge. */
void openrac_frame_picture_set(uint32_t id, const uint8_t* rgba, int width, int height) {
    CHECK(id == 0x52340011u);
    side_size[0] = width;
    side_size[1] = height;
    memcpy(side_pixel, rgba, sizeof side_pixel);
    side_seam = rgba[4 * ((width - 512) / 2 - 1)];
}

static float wider_now = 1.0f;

float openrac_game_picture_wider(void) {
    return wider_now;
}

static openrac_game_quad earlier_quad; /* The one before the last. */

void openrac_game_effect_quad(const openrac_game_quad* q) {
    earlier_quad = world_quad;
    world_quad = *q;
    ++world_quads;
}

void func_0044DB58__game(gaddr list, gaddr record, gaddr matrix, int flags) {
    (void)list, (void)record, (void)matrix, (void)flags;
}

static uint64_t cached_texture;
static uint64_t cached_depth;

int func_0044DF08(int list, unsigned int name, long long word) {
    if (name == 6) {
        CHECK(list == 0x00221270);
        cached_texture = (uint64_t)word;
    } else if (name == 0x4E) {
        CHECK(list == 0x00221270);
        cached_depth = (uint64_t)word;
    }
    return 1;
}

void openrac_ui_set_adapter(const openrac_ui_adapter* adapter) {
    float width = 0.0f, height = 0.0f;

    adapter->screen(&width, &height);
    CHECK(width == 512.0f && height == 416.0f);
}

void openrac_frame_screen(float width, float height) {
    CHECK(width == 512.0f && height == 416.0f);
}

static int campaign_online;

int rac4_coop_on(void) {
    return campaign_online;
}

void openrac_frame_begin(void) {}

void openrac_frame_end(void) {
    ++ends;
}

static uint64_t depth_at_fill;
/* The area of the last fill that was not the whole window's. */
static float fill_rect[4];

void openrac_frame_fill(const float* rect, uint32_t rgba, int blend) {
    depth_at_fill = openrac_strip_state_now().depth;
    CHECK((rect == NULL) == ((blend & OPENRAC_PICTURE_WHOLE) != 0));

    if (rect != NULL) {
        memcpy(fill_rect, rect, sizeof fill_rect);
    }

    fill_colour = rgba;
    fill_blend = blend;
    ++fills;
}

int openrac_frame_fill_depth(
    const float* rect,
    uint32_t rgba,
    int blend,
    uint32_t depth,
    int depth_bits,
    int depth_test,
    unsigned writes
) {
    (void)rect, (void)rgba, (void)blend, (void)depth, (void)depth_bits, (void)depth_test,
        (void)writes;
    return 1;
}

void openrac_frame_clear(uint32_t rgba, int what) {
    CHECK(what == (OPENRAC_CLEAR_COLOUR | OPENRAC_CLEAR_DEPTH));
    clear_colour = rgba;
    ++clears;
}

void openrac_frame_picture_image(
    const openrac_game_ui_image* image, const float* rect, uint32_t rgba, int blend
) {
    CHECK(rgba == 0x80808080u && blend == OPENRAC_BLEND_OPAQUE);
    CHECK((rect == NULL) == (image->height == 416));
    picture = *image;
    ++pictures;
}

void openrac_game_dma_send(gaddr channel, gaddr chain) {
    CHECK(channel == 0x10009000u);
    sent_chain = chain;
    ++sends;
}

/* No strip is drawn here: only the settings it would be drawn with are followed. */
int openrac_frame_strip(const openrac_frame_strip_desc* strip) {
    (void)strip;
    return 0;
}

void openrac_game_image_keep(gaddr data, uint32_t bytes) {
    (void)data, (void)bytes;
}

/* The game's own routines the replacements run or call. */
float func_00453928(float angle) {
    return cosf(angle);
}

float func_00453940(float angle) {
    return sinf(angle);
}

/* The interface's part of the screen: all of it. */
void func_00501E20(gaddr left, gaddr right, gaddr top, gaddr bottom) {
    GREF(int32_t, left) = 0;
    GREF(int32_t, right) = 512;
    GREF(int32_t, top) = 0;
    GREF(int32_t, bottom) = 416;
}

void func_00448B40(int view, gaddr left, gaddr top, gaddr right, gaddr bottom) {
    (void)view, (void)right, (void)bottom;
    GREF(int32_t, left) = 0;
    GREF(int32_t, top) = 0;
}

/* The handle of a page at places 0x100 and 0x200: 8 bits, 64 by 32. */
#define PAGE                                                                                       \
    (0x100ull | (1ull << 14) | (0x13ull << 20) | (6ull << 26) | (5ull << 30) | (1ull << 34)        \
     | (0x200ull << 37))

/* A print of one glyph. */
/* A split screen's view (views.c). */
static int in_split;

int rac4_split_canvas(rac4_view_canvas* canvas) {
    (void)canvas;
    return in_split;
}

/* A full page of the online match's HUD (mp_hud.c). */
static int covered_player = -1;

int rac4_match_hud_covered(int local) {
    return local == covered_player;
}

int func_00497810(unsigned player) {
    (void)player;
    return 0;
}

/* A view's area in the wide picture (views.c). */
static const float* view_area;

int rac4_view_covers(float rect[4]) {
    if (!view_area) {
        return 0;
    }
    memcpy(rect, view_area, 4 * sizeof(float));
    return 1;
}

int rac4_views_beside(void) {
    return 0;
}

int rac4_beside_hud(rac4_hud_beside* hud) {
    (void)hud;
    return 0;
}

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
) {
    (void)scale_x, (void)scale_y, (void)text, (void)length, (void)align, (void)shadow;
    (void)shadow_colour, (void)shadow_x, (void)shadow_y;
    CHECK(func_0044A410(8, 4, 10, 12, colour, PAGE, 0, x, y, 10.0f, 12.0f) == 1);
}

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
) {
    (void)colours, (void)text, (void)length, (void)align, (void)shadow, (void)shadow_colour;
    (void)x, (void)y, (void)scale_x, (void)scale_y, (void)shadow_x, (void)shadow_y;
}

unsigned long long func_00448F98__game(int number) {
    return number < 0 ? 0x27020000ull : PAGE;
}

unsigned long long func_0045EC28__game(int number) {
    (void)number;
    return PAGE;
}

unsigned long long func_00464778__game(gaddr header) {
    (void)header;
    return PAGE;
}

int func_00449120__game(int data, int width_log2, int height_log2, int kind) {
    (void)data, (void)width_log2, (void)height_log2, (void)kind;
    return 0x100;
}

int func_00449298__game(int data, int kind) {
    (void)data, (void)kind;
    return 0x200;
}

void func_00448788__game(void) {}

void func_0044CFE8__game(gaddr a) {
    (void)a;
}

void func_0044D1B8__game(gaddr a) {
    (void)a;
}

void func_L00_005B5040__game(gaddr a) {
    (void)a;
}

void func_L00_005B50C0__game(gaddr a) {
    (void)a;
}

void func_0044D238__game(gaddr a) {
    (void)a;
}

void func_0044D2B8__game(gaddr a, int blend, int wrap, int b) {
    (void)a, (void)blend, (void)wrap, (void)b;
}

void func_0044D6D0__game(gaddr a, int wrap) {
    (void)a, (void)wrap;
}

void func_004E7638__game(void) {}

void func_004E7688__game(void) {}

/* The split screen's views (tests/rac4_views_test.c): whether they are being drawn. */
static int views_drawing;

int rac4_views_drawing(void) {
    return views_drawing;
}

float rac4_view_below_hud(void) {
    return 0.0f;
}

void rac4_view_interface(int on) {
    (void)on;
}

int rac4_view_line(int* y0, int* y1, int* x0, int* x1) {
    (void)y0, (void)y1, (void)x0, (void)x1;

    return 1;
}

void rac4_view_lines(int on) {
    (void)on;
}

void func_004E7830(int mask) {
    (void)mask;
}

int func_004E0858(void) {
    return 0;
}

int func_00138D70(int mode) {
    return mode;
}

/* How the shared 2D layer places what is drawn now. */
static int side_now;
static float toward_now;

int openrac_game_hud_side(void) {
    return 85;
}

void openrac_ui_place_whole(int side, float toward) {
    side_now = side;
    toward_now = toward;
}

void openrac_ui_place_end(void) {
    side_now = 0;
    toward_now = 0;
}

/* A page with one element in each slot, the elements numbered as the slots, whose sixth is a group
 * of one part. */
#define PAGE_AT 0x00300000u
#define ELEMENT(slot) (0x00310000u + 0x100u * (slot))
#define PART 0x00320000u

static uint64_t slots_left, slots_right;
static int part_side;

void func_0050C2B0__game(gaddr element, gaddr rect, int arg, float opacity) {
    CHECK(rect == 0 && arg == 0);
    CHECK(opacity == 1.0f);

    if (element == PART) {
        part_side = side_now;
        return;
    }

    const unsigned slot = (element - ELEMENT(0)) / 0x100u;

    slots_left |= (uint64_t)(side_now == 85 && toward_now == -1.0f) << slot;
    slots_right |= (uint64_t)(side_now == 85 && toward_now == 1.0f) << slot;

    if (slot == 6) {
        func_0050C2B0(PART, 0, 0, opacity);
    }
}

void func_005002A8__game(gaddr page) {
    for (unsigned i = 0; i < 0x23; ++i) {
        func_0050C2B0(GREF(gaddr, GREF(gaddr, page) + 0x58 + 4 * i), 0, 0, 1.0f);
    }
}

/* The usual settings of the front end: mixed by alpha, nothing masked. */
static void usual(void) {
    func_004E7990(0x42, 0x8000000044ull, 0);
    func_004E7990(0x47, 0x33001ull, 0);
    func_004E7990(0x4C, 0, 0);
    func_004E7990(0x08, 5, 0);
}

/* The screen as the front end sets it: 512 x 416, its middle at 2048. */
static void set_screen(void) {
    GREF(int16_t, 0x00206A40u + 0x150u) = 512;
    GREF(int16_t, 0x00206A40u + 0x152u) = 416;
    GREF(int32_t, 0x001D3F40u) = 512;
    GREF(int32_t, 0x001D3F44u) = 416;
    GREF(int32_t, 0x001D3F48u) = 256;
    GREF(int32_t, 0x001D3F4Cu) = 208;
    GREF(int32_t, 0x001D3F50u) = (2048 - 256) * 16;
    GREF(int32_t, 0x001D3F54u) = (2048 - 208) * 16;
}

/* An effect texture (number 2): its texels 64 bytes a step after the data's start, in the game's
 * own order, and its palette. */
static void test_textures(void) {
    GREF(gaddr, 0x0022120Cu) = 0x00400000u;
    GREF(uint16_t, 0x00237D40u + 32u + 8u) = 3;
    GREF(uint16_t, 0x00237D40u + 32u + 10u) = 1;
    usual();
    func_0044A080(10, 20, 30, 40, 0, 0, 64, 32, 0x80402010u, func_00448F98(2));
    CHECK(openrac_strip_state_now().texture == func_00448F98(2));
    CHECK(quads == 1 && quad.image.pixels == 0x004000C0u && quad.image.palette == 0x00400040u);
    CHECK(quad.image.width == 64 && quad.image.height == 32 && quad.image.bits == 8);
    CHECK(
        quad.image.swizzled
        == (OPENRAC_UI_SWIZZLED_PALETTE | OPENRAC_UI_SWIZZLED_PIXELS | OPENRAC_UI_SWIZZLED_UPRIGHT)
    );
    CHECK(NEAR(quad.x[0], 9.5f) && NEAR(quad.y[0], 19.5f));
    CHECK(NEAR(quad.x[3], 39.5f) && NEAR(quad.y[3], 59.5f));
    CHECK(quad.u[1] == 64.0f && quad.v[2] == 32.0f && quad.rgba[3] == 0x80402010u);
    CHECK(quad.flags == 0);

    /* A HUD texture's are plain; its tables lead to it. */
    GREF(gaddr, 0x0023F444u) = 0x00500000u;
    GREF(gaddr, 0x0023F448u) = 0x00501000u;
    GREF(gaddr, 0x0023F44Cu) = 0x00502000u;
    GREF(int16_t, 0x00500000u + 4u) = 1;
    GREF(int16_t, 0x00500000u + 6u) = 2;
    GREF(gaddr, 0x00501000u + 16u) = 0x00600000u;
    GREF(gaddr, 0x00502000u + 8u) = 0x00610000u;
    func_0044A080(0, 0, 8, 8, 0, 0, 8, 8, 0x80808080u, func_0045EC28(1));
    CHECK(quads == 2 && quad.image.pixels == 0x00600000u && quad.image.palette == 0x00610000u);
    CHECK(quad.image.swizzled == OPENRAC_UI_SWIZZLED_PALETTE);

    /* A buffer of the frame's is no image. */
    func_0044A080(0, 0, 8, 8, 0, 0, 8, 8, 0x80808080u, func_00448F98(-5));
    CHECK(quads == 2);

    /* The picture behind the spinner. Its source can differ in size from its screen rectangle. */
    GREF(uint8_t, 0x00239540u) = 1;
    cached_texture = 0;
    func_004E7990(6, 0, 0);
    func_L00_005CAD80(1, 425, 250, 64, 64, 0x60);
    CHECK(quads == 3 && quad.image.pixels == 0x00600000u && quad.image.palette == 0x00610000u);
    CHECK(quad.x[0] == 424.5f && quad.y[0] == 249.5f && quad.x[3] == 488.5f && quad.y[3] == 313.5f);
    CHECK(quad.u[3] == 64 && quad.v[3] == 32 && quad.rgba[3] == 0x607F7F7Fu);
    CHECK(cached_texture == 0 && openrac_strip_state_now().texture == PAGE);
    GREF(uint8_t, 0x00239540u) = 0;
}

/* A clamped sprite is text only inside a print; off the console's window it is not drawn. */
static void test_glyphs(void) {
    const int before = quads;

    GREF(uint8_t, 0x00239540u) = 1;
    CHECK(func_0044A410(8, 4, 10, 12, 0x80808080u, PAGE, 0, 5.0f, 6.0f, 10.0f, 12.0f) == 1);
    CHECK(cached_texture == PAGE && openrac_strip_state_now().texture == PAGE);
    CHECK(quads == before + 1 && glyphs == 0 && quad.u[0] == 8.0f && quad.v[3] == 16.0f);
    func_00454A70(5.0f, 6.0f, 1.0f, 1.0f, 0x80112233u, 0, -1, 0, 0, 0, 0.0f, 0.0f);
    CHECK(quads == before + 1 && glyphs == 1 && glyph.rgba[2] == 0x80112233u);
    CHECK(glyph.cell[0] == 8.0f && glyph.cell[1] == 4.0f && glyph.cell[2] == 18.0f);
    CHECK(NEAR(glyph.rect[0], 4.5f) && NEAR(glyph.rect[3], 17.5f));
    CHECK(func_0044A410(0, 0, 8, 8, 0x80808080u, PAGE, 0, 9000.0f, 0.0f, 8.0f, 8.0f) == 0);
    CHECK(func_0044A410(0, 0, 8, 8, 0x80808080u, PAGE + 1, 0, 9000.0f, 0.0f, 8.0f, 8.0f) == 0);
    CHECK(cached_texture == PAGE && openrac_strip_state_now().texture == PAGE);
    GREF(uint8_t, 0x00239540u) = 0;

    /* Text goes on into a wide picture's margins, as far as they are shown. */
    CHECK(func_0044A410(0, 0, 8, 8, 0x80808080u, PAGE, 0, -60.0f, 0.0f, 8.0f, 8.0f) == 0);
    wider_now = 4.0f / 3.0f;
    CHECK(func_0044A410(0, 0, 8, 8, 0x80808080u, PAGE, 0, -60.0f, 0.0f, 8.0f, 8.0f) == 1);
    CHECK(func_0044A410(0, 0, 8, 8, 0x80808080u, PAGE, 0, 580.0f, 0.0f, 8.0f, 8.0f) == 1);
    CHECK(func_0044A410(0, 0, 8, 8, 0x80808080u, PAGE, 0, -100.0f, 0.0f, 8.0f, 8.0f) == 0);
    wider_now = 1.0f;
    CHECK(func_0044A410(0, 0, 8, 8, 0x80808080u, PAGE, 0, 580.0f, 0.0f, 8.0f, 8.0f) == 0);

    /* An element drawn out: each corner goes to its side, text whole with the element's text. A shape is
     * two halves that meet, so that none runs from side to side as a cover does. */
    const rac4_spread spread =
        {.split = 100.0f, .left = -85.0f, .right = 85.0f, .text = -85.0f, .down = 7.0f};

    rac4_spread_set(&spread);
    func_00449E98(10, 20, 50, 200, 0x80112233u);
    CHECK(NEAR(quad_before.y[0], 9.5f + 7.0f) && NEAR(quad.y[3], 19.5f + 7.0f));
    CHECK(NEAR(quad_before.x[0], 49.5f - 85.0f) && NEAR(quad.x[3], 199.5f + 85.0f));
    CHECK(NEAR(quad_before.x[1], 124.5f) && NEAR(quad_before.x[3], 124.5f));
    CHECK(NEAR(quad.x[0], 124.5f) && NEAR(quad.x[2], 124.5f));
    CHECK(NEAR(quad.y[0], quad_before.y[0]) && NEAR(quad.y[3], quad_before.y[3]));
    func_00454A70(5.0f, 6.0f, 1.0f, 1.0f, 0x80112233u, 0, -1, 0, 0, 0, 0.0f, 0.0f);
    CHECK(NEAR(glyph.rect[1], 5.5f + 7.0f));
    CHECK(NEAR(glyph.rect[0], 4.5f - 85.0f) && NEAR(glyph.rect[2], 14.5f - 85.0f));
    rac4_spread_set(NULL);
    func_00449E98(10, 20, 50, 200, 0x80112233u);
    CHECK(NEAR(quad.x[0], 49.5f) && NEAR(quad.x[3], 199.5f));

    /* A split screen's view is cut by the layer. */
    in_split = 1;
    CHECK(func_0044A410(0, 0, 8, 8, 0x80808080u, PAGE, 0, -60.0f, 0.0f, 8.0f, 8.0f) == 1);
    in_split = 0;
}

/* A page of the font. */
unsigned long long func_00449350(int image, int palette, int width, int height, int format) {
    CHECK(image == 7 && palette == 9 && width == 6 && height == 5 && format == 0x13);
    return PAGE;
}

void func_00497AE0(unsigned track, unsigned fill, unsigned way, float value, float margin);

void func_00497AE0__game(unsigned track, unsigned fill, unsigned way, float value, float margin) {
    CHECK(fill == track + 1 && way <= 1 && value <= 1.5f && margin == 0.0f);
}

/* Element n's track: a tenth of the screen lower for each. */
int func_00505118(unsigned element, int left, int top, int right, int bottom) {
    GREF(float, left) = 0.5f;
    GREF(float, top) = 0.1f * (float)element;
    GREF(float, right) = 0.75f;
    GREF(float, bottom) = 0.1f * (float)element + 0.02f;
    return 1;
}

/* The sliders filled are kept, the newest last, one for each track. */
static void test_sliders(void) {
    openrac_rac4_menu_slider sliders[OPENRAC_RAC4_SLIDERS_MAX];

    CHECK(openrac_rac4_menu_sliders(sliders) == 0);
    func_00497AE0(1, 2, 0, 0.5f, 0.0f);
    func_00497AE0(2, 3, 0, 1.5f, 0.0f);
    func_00497AE0(3, 4, 1, 0.5f, 0.0f);
    func_00497AE0(1, 2, 0, 0.6f, 0.0f);
    CHECK(openrac_rac4_menu_sliders(sliders) == 2);
    CHECK(sliders[0].value == 1.0f && NEAR(sliders[0].y0, 83.2f));
    CHECK(NEAR(sliders[1].value, 0.6f) && NEAR(sliders[1].x0, 256.0f));
    CHECK(NEAR(sliders[1].x1, 384.0f));

    for (unsigned i = 3; i < 12; ++i) {
        func_00497AE0(i, i + 1, 0, 0.0f, 0.0f);
    }

    CHECK(openrac_rac4_menu_sliders(sliders) == OPENRAC_RAC4_SLIDERS_MAX);
    CHECK(NEAR(sliders[OPENRAC_RAC4_SLIDERS_MAX - 1].y0, 1.1f * 416.0f));
    CHECK(NEAR(sliders[0].y0, 0.4f * 416.0f));
}

/* Sets up a font with one button cell and the letters for its key. */
static void set_button_font(unsigned code) {
    const gaddr font = 0x00730000u;
    const gaddr cells = 0x00731000u;
    const gaddr places = 0x00732000u;

    /* The current font and its page tables (seen in game code: func_00454350). */
    GREF(gaddr, 0x0021DE88u) = font;
    GREF(gaddr, 0x0021DE8Cu) = cells;
    GREF(gaddr, 0x0021ECE4u) = places;
    GREF(gaddr, 0x0021ECE8u) = places + 0x100u;
    GREF(uint8_t, font + 0x12u) = 1;
    GREF(uint8_t, font + 0x13u) = 2;
    GREF(uint8_t, font + 0x41u) = 0x13;
    GREF(int16_t, font + 0x54u) = 6;
    GREF(int16_t, font + 0x56u) = 5;
    GREF(int32_t, places + 4u) = 7;
    GREF(int32_t, places + 0x108u) = 9;

    /* The print draws a 10 by 12 cell at (8, 4) on page 1 (seen in game code: func_00454A70). */
    memset(G(cells), 0, 8u * ('Z' + 1));
    GREF(uint32_t, cells + 8u * code) = 8u << 16 | 1u;
    GREF(uint32_t, cells + 8u * code + 4u) = 10u << 23 | 12u << 17 | 4u;

    /* Give the decimal point a separate cell with only two rows of ink. */
    GREF(uint32_t, cells + 8u * '.') = 48u << 16 | 1u;
    GREF(uint32_t, cells + 8u * '.' + 4u) = 8u << 23 | 10u << 17 | 20u;

    /* Every letter is 8 by 10 on page 1. */
    for (gaddr c = '0'; c <= 'Z'; ++c) {
        GREF(uint32_t, cells + 8u * c) = 40u << 16 | 1u;
        GREF(uint32_t, cells + 8u * c + 4u) = 8u << 23 | 10u << 17 | 20u;
    }
}

/* Checks that a masked quick select prompt keeps the mask on the key and its letter. */
static void test_masked_page_key(void) {
    /* Square is quick select's page button (seen in game code: func_004A9568). */
    const uint8_t square = 0x13;
    const char* labels[RAC4_ICONS] = {0};
    const gaddr text = 0x00733000u;
    const int before = quads;
    const int boxes = rects;
    const int letters = glyphs;

    set_button_font(square);
    labels[square - RAC4_FIRST_ICON] = "F";
    openrac_rac4_key_icons(labels);
    GREF(uint8_t, text) = square;
    GREF(uint8_t, text + 1) = 0;
    cached_texture = 0;
    GREF(uint8_t, 0x00239540u) = 1;

    /* Shape and outside passes of a masked group (seen in game code: func_0050CE70). */
    func_004E7990(0x4C, 0xFFFFFFFF00080000ull, 0);
    func_00454A70(5.0f, 6.0f, 1.0f, 1.0f, 0x40112233u, text, -1, 0, 0, 0, 0.0f, 0.0f);
    CHECK(quads == before && rects == boxes + 3 && glyphs == letters);
    CHECK(quad.flags == OPENRAC_UI_SHAPE && cached_texture == PAGE);
    func_004E7990(0x4C, 0x80000ull, 0);
    func_004E7990(0x47, 0x7000Dull, 0);
    func_00454A70(5.0f, 6.0f, 1.0f, 1.0f, 0x40112233u, text, -1, 0, 0, 0, 0.0f, 0.0f);
    CHECK(quads == before && rects == boxes + 6 && glyphs == letters);
    CHECK(quad.flags == OPENRAC_UI_OUTSIDE);
    GREF(uint8_t, 0x00239540u) = 0;
    usual();
    openrac_rac4_key_icons(NULL);
}

/* Checks that only the font's complete button cell turns into a key outside a print. */
static void test_sprite_key(void) {
    const char* labels[RAC4_ICONS] = {"F"};
    const int before = quads;
    const int boxes = rects;
    const int letters = glyphs;

    set_button_font(RAC4_FIRST_ICON);
    openrac_rac4_key_icons(labels);

    /* Draw the test button once as a clamped glyph and once as a whole-pixel sprite. */
    CHECK(func_0044A410(8, 4, 10, 12, 0x40E0E0E0u, PAGE, 0, 5, 6, 10, 12) == 1);
    func_0044A080(5, 6, 10, 12, 8, 4, 10, 12, 0x40E0E0E0u, PAGE);
    CHECK(quads == before && rects == boxes + 4 && glyphs == letters + 2);
    CHECK(glyph.cell[0] == 40.0f && glyph.rgba[0] == 0x40E0E0E0u);

    /* A different picture, a different palette and a crop of the button all stay sprites. */
    rac4_texture_place(0x101, 0x00620000u);
    func_0044A080(5, 6, 10, 12, 8, 4, 10, 12, 0x40E0E0E0u, PAGE + 1);
    CHECK(quads == before + 1 && quad.image.pixels == 0x00620000u);
    rac4_texture_place(0x201, 0x00630000u);
    func_0044A080(5, 6, 10, 12, 8, 4, 10, 12, 0x40E0E0E0u, PAGE + (1ull << 37));
    CHECK(quads == before + 2 && quad.image.palette == 0x00630000u);
    func_0044A080(5, 6, 10, 12, 8, 4, 9, 12, 0x40E0E0E0u, PAGE);
    CHECK(quads == before + 3);
    openrac_rac4_key_icons(NULL);
    func_0044A080(5, 6, 10, 12, 8, 4, 10, 12, 0x40E0E0E0u, PAGE);
    CHECK(quads == before + 4);
}

/* The test letters have ink from (0,1) to (6,7) in an 8 by 10 cell. */
int openrac_frame_glyph_ink(const openrac_game_ui_image* page, const float cell[4], float ink[4]) {
    CHECK(page->pixels != 0 && (cell[0] == 40 || cell[0] == 48) && cell[1] == 20);
    ink[0] = 0;
    /* The decimal point occupies only the bottom two rows of the stroke. */
    ink[1] = cell[0] == 48 ? 5 : 1;
    ink[2] = 6;
    ink[3] = 7;

    return 1;
}

/* Checks a key drawn twice the font's size, in text and as a sprite. */
static void test_key_centres(void) {
    const char* labels[RAC4_ICONS] = {"F"};
    const float cell[] = {8, 4, 18, 16};
    const float rect[] = {10, 20, 30, 44};

    set_button_font(RAC4_FIRST_ICON);
    openrac_rac4_key_icons(labels);

    /* The sprite keeps its centre at 32. The capital's centre is four texels below the top. */
    for (int printed = 0; printed <= 1; ++printed) {
        const float middle = printed ? 20 + 2 * 4 : 32;

        CHECK(rac4_key_cap(PAGE, cell, rect, 0x40, printed));
        CHECK(NEAR((key_edge[1] + key_edge[3]) * 0.5f, middle));
        CHECK(NEAR(glyph.rect[0] + (glyph.rect[2] - glyph.rect[0]) * 3 / 8, 20));
        CHECK(NEAR(glyph.rect[1] + (glyph.rect[3] - glyph.rect[1]) * 4 / 10, middle));
    }

    openrac_rac4_key_icons(NULL);
}

/* Checks each line horizontally and the pair vertically, even for the short decimal point. */
static void check_key_lines(const char* text, int start, float w, float h) {
    const openrac_ui_glyph* upper = &key_letters[start % KEY_LETTERS];
    const float top = upper->rect[1] + (upper->rect[3] - upper->rect[1]) / 10;
    const float bottom = glyph.rect[1] + (glyph.rect[3] - glyph.rect[1]) * 7 / 10;

    CHECK(top > 0 && bottom < h);
    CHECK(NEAR(top + bottom, h));

    /* The first and last strokes should leave equal room on each side. */
    while (*text) {
        const int count = (int)strcspn(text, "\n");
        const openrac_ui_glyph* first = &key_letters[start % KEY_LETTERS];
        const openrac_ui_glyph* last = &key_letters[(start + count - 1) % KEY_LETTERS];
        const float right = last->rect[0] + (last->rect[2] - last->rect[0]) * 6 / 8;

        CHECK(first->rect[0] > 0 && right < w);
        CHECK(NEAR(first->rect[0] + right, w));
        start += count;
        text += count;

        /* A line break takes no glyph. */
        if (*text) {
            ++text;
        }
    }

    CHECK(glyphs == start);
}

/* A long name must fit the cap at both scales. A missing letter keeps the original button. */
static void test_wide_keys(void) {
    const float cell[] = {8, 4, 18, 16};
    const char* names[] = {"ENTER", "SPACE", "BACK\nSPACE", "NUM\n.", "RIGHT", "LMB", "MMB", "RMB"};

    set_button_font(RAC4_FIRST_ICON);

    /* The font's button is ten by twelve, drawn small and large. */
    for (int size = 1; size <= 4; size *= 4) {
        const float w = 5.0f * (float)size;
        const float h = 6.0f * (float)size;
        const float rect[] = {0, 0, w, h};

        /* Each line has the same asymmetric ink as the single-letter test. */
        for (size_t n = 0; n < sizeof names / sizeof *names; ++n) {
            const char* labels[RAC4_ICONS] = {names[n]};
            const int start = glyphs;

            openrac_rac4_key_icons(labels);
            CHECK(rac4_key_cap(PAGE, cell, rect, 0x40, 0));
            check_key_lines(names[n], start, w, h);
        }
    }

    /* The test font has no exclamation mark. Never draw a partial name or a blank key. */
    const char* missing[RAC4_ICONS] = {"F\n!"};
    const int boxes = rects;
    const int before = glyphs;

    openrac_rac4_key_icons(missing);
    CHECK(!rac4_key_cap(PAGE, cell, cell, 0x40, 0));
    CHECK(rects == boxes && glyphs == before);
    openrac_rac4_key_icons(NULL);
}

/* Checks the mouse's button boxes, key labels and selected menu row. */
static void test_keys(void) {
    const gaddr text = 0x00733000u;
    openrac_menu_text texts[OPENRAC_MENU_TEXTS_MAX];
    openrac_menu_icon icons[OPENRAC_MENU_ICONS_MAX];
    const char* labels[RAC4_ICONS] = {"NUM\n4"};
    int boxes, before = glyphs;

    set_button_font(RAC4_FIRST_ICON);

    /* A letter of two bytes whose second is Cross's code, then Cross. */
    memcpy(G(text), "\x80\x10\x10 Back", 9);
    openrac_take_menu_texts(texts);
    openrac_take_menu_icons(icons);
    func_00454A70(5.0f, 6.0f, 1.0f, 1.0f, 0x80112233u, text, -1, 0, 0, 0, 0.0f, 0.0f);
    CHECK(openrac_take_menu_texts(texts) == 1 && texts[0].has_icon);
    CHECK(openrac_take_menu_icons(icons) == 1 && icons[0].code == 0x10);
    CHECK(NEAR(icons[0].x0, 4.5f) && NEAR(icons[0].y1, 17.5f) && glyphs == before + 1);

    /* The key: its edge and its face, and the four characters inside it. */
    openrac_rac4_key_icons(labels);
    boxes = rects;
    before = glyphs;
    func_00454A70(5.0f, 6.0f, 1.0f, 1.0f, 0x40112233u, text, -1, 0, 0, 0, 0.0f, 0.0f);
    CHECK(rects == boxes + 2 && glyphs == before + 4);
    CHECK(glyph.cell[0] == 40.0f && glyph.rgba[0] == 0x40E0E0E0u);
    CHECK(glyph.rect[0] > 4.5f && glyph.rect[2] < 14.5f && glyph.rect[3] < 17.5f);
    CHECK(openrac_take_menu_icons(icons) == 1);
    openrac_rac4_key_icons(NULL);
    func_00454A70(5.0f, 6.0f, 1.0f, 1.0f, 0x80112233u, text, -1, 0, 0, 0, 0.0f, 0.0f);
    CHECK(rects == boxes + 2);

    /* No frame, then the first player's on its way down, then the shared one. */
    float bar[4];
    const gaddr frame = 0x003070D8u, shared = 0x00306F2Cu;
    const float values[8] = {0.0f, 0.1f, 0.0f, 0.0f, 0.5f, 0.4f, 0.5f, 0.1f};

    CHECK(!openrac_rac4_menu_bar(bar));
    memcpy(G(frame + 4u), values, sizeof values);
    GREF(uint8_t, frame + 0x24u) = 1;
    GREF(float, frame + 0x28u) = 1.0f;
    CHECK(openrac_rac4_menu_bar(bar));
    CHECK(NEAR(bar[0], 128.0f) && NEAR(bar[2], 384.0f) && NEAR(bar[1], 187.2f));

    /* A question over the list takes frame 3, each frame 0x34 bytes (seen in game code:
     * ui_message_box_open, ui_box_show). Move its centre to a quarter of the screen. */
    const gaddr button = frame + 3 * 0x34u;
    GREF(uint8_t, OPENRAC_PLAYER_MESSAGE) = 1;
    CHECK(!openrac_rac4_menu_bar(bar));
    memcpy(G(button), G(frame), 0x34u);
    GREF(float, button + 0x14u) = 0.25f;
    CHECK(openrac_rac4_menu_bar(bar) && NEAR(bar[0], 0.0f));
    GREF(uint8_t, OPENRAC_PLAYER_MESSAGE) = 0;
    CHECK(openrac_rac4_menu_bar(bar) && NEAR(bar[0], 128.0f));

    GREF(int32_t, 0x00306F28u) = 1;
    CHECK(!openrac_rac4_menu_bar(bar));
    memcpy(G(shared + 4u), values, sizeof values);
    GREF(uint8_t, shared + 0x24u) = 1;
    GREF(float, shared + 0x28u) = 1.0f;
    CHECK(openrac_rac4_menu_bar(bar));
}

/* Boxes: a cover of the screen fills the window by the blend that holds; any other is a flat quad. */
static void test_boxes(void) {
    const int before = quads;

    func_00449E98(0, 416, 0, 512, 0x40000000u);
    CHECK(fills == 1 && fill_colour == 0x40000000u);
    CHECK(fill_blend == (OPENRAC_BLEND_MIX | OPENRAC_PICTURE_WHOLE));
    func_004E7990(0x42, 0x8000000048ull, 0);
    func_00449E98(0, 416, 0, 512, 0x80202020u);
    CHECK(fills == 2 && fill_blend == (OPENRAC_BLEND_ADD | OPENRAC_PICTURE_WHOLE));
    /* In a split screen it covers the view being drawn, not the other player's. */
    static const float lower[4] = {-90.0f, 208.0f, 602.0f, 416.0f};

    view_area = lower;
    func_00449E98(0, 416, 0, 512, 0x80FFFFFFu);
    view_area = NULL;
    CHECK(fills == 3 && fill_blend == OPENRAC_BLEND_ADD);
    CHECK(memcmp(fill_rect, lower, sizeof lower) == 0);
    func_00449E98(10, 20, 30, 50, 0x80202020u);
    CHECK(quads == before + 1 && quad.flags == (OPENRAC_UI_FLAT | OPENRAC_UI_ADD));
    CHECK(NEAR(quad.x[1], 49.5f) && NEAR(quad.y[2], 19.5f));
    CHECK(quads_wide == 0);

    /* An alpha over 0x80 brightens a mixed colour as the console's sum does; an added one stays. */
    func_004E7990(0x42, 0x8000000044ull, 0);
    func_00449E98(10, 20, 30, 50, 0xB4787878u);
    CHECK(quad.rgba[0] == 0x80A8A8A8u);
    func_00449E98(10, 20, 30, 50, 0xFFFF8010u);
    CHECK(quad.rgba[3] == 0x80FFFF1Fu);
    func_004E7990(0x42, 0x8000000048ull, 0);
    func_00449E98(10, 20, 30, 50, 0xB4787878u);
    CHECK(quad.rgba[0] == 0xB4787878u);

    /* A line from side to side, and a corner of the screen drawn to its middle, reach the window's. */
    func_00449E98(207, 208, 0, 512, 0x80000000u);
    CHECK(quads_wide == 1 && !wide_now);
    func_0044A080(512, 416, -256, -208, 0, 0, 0xFF, 0xFF, 0x607F7F7Fu, PAGE);
    CHECK(quads_wide == 2 && !wide_now);
    func_0044A080(256, 0, 256, 208, 0, 0, 0xFF, 0xFF, 0x607F7F7Fu, PAGE);
    CHECK(quads_wide == 2);
    usual();
}

/* The interface's quad, its masks and its cut. */
static void test_interface(void) {
    const gaddr points = 0x00700000u, colours = 0x00700100u;
    const float corners[8] = {10.0f, 10.0f, 110.0f, 10.0f, 10.0f, 60.0f, 110.0f, 60.0f};

    memcpy(G(points), corners, sizeof corners);

    for (gaddr i = 0; i < 4; ++i) {
        GREF(uint32_t, colours + 4u * i) = 0x80000000u + i;
    }

    func_0044B278(points, colours, PAGE);
    CHECK(quad.flags == OPENRAC_UI_SHADED && quad.rgba[2] == 0x80000002u);
    CHECK(quad.u[3] == 64.0f && quad.v[3] == 32.0f && NEAR(quad.x[3], 109.5f));

    /* A selection box without a size goes, its corner pieces too; what comes after it stays. */
    const float piece[8] = {-7.5f, -8.5f, -2.5f, -8.5f, -7.5f, -2.5f, -2.5f, -2.5f};

    for (int i = 0; i < 8; ++i) {
        GREF(float, points + 4u * i) = -0.5f;
    }

    memset(&quad, 0, sizeof quad);
    func_0044B278(points, colours, 0);
    memcpy(G(points), piece, sizeof piece);
    func_0044B278(points, colours, PAGE);
    CHECK(quad.flags == 0);
    memcpy(G(points), corners, sizeof corners);
    func_0044B278(points, colours, PAGE);
    CHECK(quad.flags == OPENRAC_UI_SHADED);
    memcpy(G(points), piece, sizeof piece);
    func_0044B278(points, colours, PAGE);
    CHECK(quad.x[3] < 0.0f);
    memcpy(G(points), corners, sizeof corners);

    /* No colour written: a shape. Then only nearer: outside it. */
    func_004E7990(0x4C, 0xFFFFFFFF00080000ull, 0);
    func_0044B278(points, colours, 0);
    CHECK(quad.flags == (OPENRAC_UI_SHADED | OPENRAC_UI_FLAT | OPENRAC_UI_SHAPE));
    func_004E7990(0x4C, 0x80000ull, 0);
    func_004E7990(0x47, 0x7000Dull, 0);
    func_0044B278(points, colours, 0);
    CHECK(quad.flags == (OPENRAC_UI_SHADED | OPENRAC_UI_FLAT | OPENRAC_UI_OUTSIDE));
    usual();

    /* A picture lying on the same rectangle, drawn over the whole screen: its texels run on. */
    func_0044B800(points, colours, PAGE);
    CHECK(NEAR(quad.x[0], -0.5f) && NEAR(quad.y[3], 415.5f));
    CHECK(NEAR(quad.u[0], -6.4f) && NEAR(quad.v[0], -6.4f));
    CHECK(NEAR(quad.u[3], (512.0f - 10.0f) / 100.0f * 64.0f));

    /* The cut, and the whole screen again. */
    func_004E7A70(16, 99, -5, 1000);
    CHECK(scissors == 1 && scissor[0] == 16.0f && scissor[1] == 0.0f && scissor[2] == 100.0f);
    CHECK(scissor[3] == 416.0f);
    func_004E7A70(0, 0, 2, 9);
    CHECK(cut_on && scissor[2] == 1.0f && scissor[1] == 2.0f && scissor[3] == 10.0f);
    func_004E7A70(0, 0, 0, 0);
    CHECK(cut_on && scissor[2] == 1.0f && scissor[3] == 1.0f);
    func_004E7A70(0, 511, 0, 415);
    CHECK(whole_scissors >= 1);
}

/* A turned sprite with no turn and after a quarter turn. */
static void test_turned(void) {
    func_0045EE90(160.0f, 320.0f, 32.0f, 64.0f, 0.0f, 64, 32, PAGE);
    CHECK(NEAR(quad.x[0], 11.5f) && NEAR(quad.y[0], 23.5f));
    CHECK(NEAR(quad.x[3], 7.5f) && NEAR(quad.y[3], 15.5f));
    func_0045EE90(160.0f, 320.0f, 32.0f, 64.0f, 1.5707963f, 64, 32, PAGE);
    CHECK(NEAR(quad.x[0], 10.0f + 4.0f - 0.5f) && NEAR(quad.y[0], 20.0f - 2.0f - 0.5f));
    CHECK(NEAR(quad.x[3], 10.0f - 4.0f - 0.5f) && NEAR(quad.y[3], 20.0f + 2.0f - 0.5f));
    CHECK(quad.u[0] == 64.0f && quad.v[0] == 0.0f && quad.u[3] == 0.0f && quad.v[3] == 32.0f);
}

static void test_reticle(void) {
    const int before = quads;
    const gaddr xy = 0x00700000u, uv = xy + 32u, colours = uv + 16u;

    usual();
    GREF(uint8_t, 0x00239540u) = 1;
    cached_texture = 0;
    func_L00_005B1D30(100, 80, 32, 16, 0, 63, 31, PAGE, 0xFFFFF3, 0x60223344, 1, 0, 0, 0);
    CHECK(quads == before + 1 && cached_texture == PAGE && quad.rgba[0] == 0x60223344);
    CHECK(quad.x[0] == 67.5f && quad.y[0] == 95.5f && quad.x[3] == 99.5f && quad.y[3] == 79.5f);
    CHECK(quad.u[0] == 63 && quad.u[3] == 1 && quad.v[0] == 1 && quad.v[3] == 31);
    func_L00_005B1D30(100, 80, 32, 16, 1.5707963f, 63, 31, PAGE, 0xFFFFF3, 0, 0, 1, 0.5f, 0.5f);
    CHECK(quads == before + 2 && quad.x[0] == 107.5f && quad.y[0] == 95.5f);
    CHECK(quad.x[3] == 91.5f && quad.y[3] == 63.5f);
    CHECK(quad.u[0] == 1 && quad.u[3] == 63 && quad.v[0] == 31 && quad.v[3] == 1);

    for (gaddr i = 0; i < 4; ++i) {
        GREF(uint64_t, xy + 8u * i) = 0xFFFFF000000000ull | ((0x7300u + i) << 16) | (0x7100u + i);
        GREF(uint32_t, uv + 4u * i) = ((64u + i) << 16) | (8u + i);
        GREF(uint32_t, colours + 4u * i) = 0x80112230u + i;
    }
    cached_texture = 0;
    func_L00_005B2130(xy, uv, colours, PAGE, 0);
    CHECK(quads == before + 3 && quad.flags == OPENRAC_UI_REPEAT && cached_texture == PAGE);
    CHECK(quad.x[0] == 16.0f && quad.y[3] == 3.0f / 16.0f);
    CHECK(quad.u[2] == 10.0f / 16.0f && quad.v[3] == 67.0f / 16.0f);
    CHECK(quad.rgba[2] == 0x80112232u && quad.rgba[3] == 0x80112233u);
    func_L00_005B2130(xy, uv, colours, PAGE, 1);
    CHECK(quads == before + 4 && quad.flags == 0 && openrac_ui_state_now()->wrap == 5);
    GREF(uint8_t, 0x00239540u) = 0;
}

/* A sprite file's shape: one quad of four numbered points of the scratchpad, then its outline. */
static void test_shapes(void) {
    const gaddr shape = 0x00710000u, numbers = 0x00710100u;
    const int before = quads;

    GREF(gaddr, shape + 0xCu) = numbers;
    GREF(uint16_t, shape + 0x12u) = 1;

    for (gaddr i = 0; i < 4; ++i) {
        const uint32_t x = (2048u - 256u + 8u * i) * 16u, y = (2048u - 208u + 4u) * 16u;

        GREF(uint8_t, numbers + i) = (uint8_t)(3u - i);
        GREF(uint32_t, GUEST_SCRATCHPAD + 4u * i) = x | y << 16;
    }

    func_004EE5C0(shape, 0x80FF0000u, 0);
    CHECK(quads == before + 1 && quad.x[0] == 24.0f && quad.x[3] == 0.0f && quad.y[0] == 4.0f);
    func_004EE5C0(shape, 0x80FF0000u, 1);
    CHECK(quads == before + 2 && NEAR(quad.x[0], 24.0f) && NEAR(quad.x[2], 16.0f));
    CHECK(NEAR(fabsf(quad.y[0] - quad.y[1]), 1.0f));
}

/* The frame: its clear, a picture put straight into it, and its end, which sends no list. */
static void test_frame(void) {
    GREF(uint32_t, 0x0020C428u) = 0x80332211u;
    /* Before a list is open the game leaves the picture and drawing state alone. */
    GREF(gaddr, 0x00221E20u) = 0;
    func_00459430();
    func_004594C8(1);
    CHECK(clears == 0);
    CHECK(openrac_ui_state_now()->material.depth_test == OPENRAC_MATERIAL_DEPTH_NEARER);

    GREF(gaddr, 0x00221E18u) = 0x01000000u;
    GREF(gaddr, 0x00221E20u) = 0x01000000u;
    func_004594C8(0);
    CHECK(clears == 1 && clear_colour == 0x80332211u);
    func_004594C8(1);
    CHECK(clears == 2 && clear_colour == 0);

    GREF(uint8_t, 0x00239540u) = 1;
    GREF(uint32_t, 0x001DFCF8u) = 0x00100000u;
    func_00449BF8(1, 2, 3, 0x60);
    CHECK(fill_colour == 0x60030201u && depth_at_fill == 0x131000080ull);
    CHECK(cached_depth == 0x31000080u && openrac_strip_state_now().depth == cached_depth);
    GREF(uint8_t, 0x00239540u) = 0;

    GREF(int32_t, 0x001DFCF4u) = 0x00080000;

    const unsigned long long handle = func_004E7E58(0x00900010u, 0x00080000, 512, 416);

    CHECK(pictures == 1 && picture.pixels == 0x00900010u && picture.bits == 32);
    CHECK(picture.width == 512 && picture.height == 416);
    CHECK(handle == (0x800ull | (8ull << 14) | (9ull << 26) | (9ull << 30) | (1ull << 34)));

    /* Put elsewhere it is an image of its own rows. */
    func_0044A080(
        0, 0, 512, 416, 0, 0, 512, 416, 0x80808080u, func_004E7E58(0x00900010u, 0x300000, 512, 416)
    );
    CHECK(pictures == 1 && quad.image.height == 416 && quad.image.pixels == 0x00900010u);

    GREF(int32_t, 0x002206E8u) = 0x7F;
    func_004E7708();
    CHECK(sends == 1 && sent_chain == 0 && ends == 1 && GREF(int32_t, 0x002206E8u) == 0x60);

    /* A split screen's view that is not the last one: the picture goes on. */
    views_drawing = 1;
    func_004E7708();
    views_drawing = 0;
    CHECK(sends == 1 && ends == 1);
}

/* Quads of the frame itself: the frame so far kept and put back so that the texels asked for lie on
 * the quad, cut to it, then the game's own cut again. */
static void test_frame_quads(void) {
    const unsigned long long drawn = 0x800ull | 0x664020000ull, copy = 0x900ull | 0x620210000ull;
    const int before = quads;

    usual();
    func_004E7A70(0, 511, 0, 415);
    GREF(int32_t, 0x001DFCF4u) = 0x00080000;

    /* The middle of the frame, 128 x 104 pixels of it, twice as large. */
    func_0044A080(100, 50, 256, 208, 192, 156, 128, 104, 0x80808080u, drawn);
    CHECK(quads == before && snapshots == 1 && frame_pictures == 1);
    CHECK(NEAR(frame_rect[0], 99.5f - 384.0f) && NEAR(frame_rect[2], 99.5f + 640.0f));
    CHECK(NEAR(frame_rect[1], 49.5f - 312.0f) && NEAR(frame_rect[3], 49.5f + 520.0f));
    CHECK(NEAR(frame_cut[0], 99.5f) && NEAR(frame_cut[2], 355.5f) && !cut_on);
    CHECK(frame_blend == OPENRAC_BLEND_MIX);

    /* Through the game's own cut. */
    func_004E7A70(0, 199, 0, 415);
    func_0044A080(100, 50, 256, 208, 192, 156, 128, 104, 0x80808080u, drawn);
    CHECK(NEAR(frame_cut[0], 99.5f) && NEAR(frame_cut[2], 200.0f));
    CHECK(cut_on && scissor[0] == 0.0f && scissor[2] == 200.0f);
    func_004E7A70(0, 511, 0, 415);

    /* The whole of the small copy over the screen: the whole window. */
    func_0044A080(0, 0, 512, 416, 0, 0, 256, 256, 0x40E0E0E0u, copy);
    CHECK(snapshots == 3 && frame_pictures == 3 && frame_whole);
    CHECK(frame_blend == (OPENRAC_BLEND_MIX | OPENRAC_PICTURE_WHOLE));

    /* A turned one is left out. */
    func_0045EE90(160.0f, 320.0f, 32.0f, 64.0f, 0.5f, 64, 32, drawn);
    CHECK(snapshots == 3 && quads == before);
}

/* The world's quad: with an image, and with the frame behind it, its texels a part of the whole. */
static void test_world_quads(void) {
    const gaddr record = 0x00720000u;
    const float st[8] = {0.0f, 0.0f, 0.5f, 0.0f, 0.0f, 0.40625f, 0.5f, 0.40625f};

    usual();
    memset(G(record), 0, 0x90);
    memcpy(G(record + 0x50u), st, sizeof st);
    GREF(uint64_t, record + 0x78u) = 0x664020800ull;
    func_0044DB58(0, record, 0, 0);
    CHECK(world_quads == 1 && world_quad.flags == OPENRAC_QUAD_FRAME_COPY);
    CHECK(NEAR(world_quad.st[3][0], 0.5f) && NEAR(world_quad.st[3][1], 0.5f));
    CHECK(world_quad.material.source_k == 1 && world_quad.material.dest_k == -1);

    GREF(uint64_t, record + 0x78u) = func_00448F98(2);
    func_0044DB58(0, record, 0, 0);
    CHECK(world_quads == 2 && world_quad.flags == OPENRAC_QUAD_IMAGE);
    CHECK(world_quad.image.pixels == 0x004000C0u && NEAR(world_quad.st[3][1], 0.40625f));

    /* A scene's monitor: the panel at a place the game drew into, by four corners as a strip has them. */
    {
        const gaddr at = 0x00721000u;
        const uint64_t panel = 0x664020800ull;
        const int before = world_quads;

        rac4_texture_drawn_into((int)(panel & 0x3FFFu));
        CHECK(rac4_texture_panel(panel) && !rac4_texture_panel(func_00448F98(2)));
        for (int i = 0; i < 16; ++i) {
            GREF(float, at + (gaddr)i * 4u) = (float)i;
            GREF(uint32_t, at + 0x100u + (gaddr)(i / 4) * 4u) = 0x80383838u;
        }
        memcpy(G(at + 0x200u), st, sizeof st);
        CHECK(rac4_corner_quad(at, at + 0x100u, at + 0x200u) == 0);
        openrac_strip_state_set(6, panel);
        CHECK(rac4_corner_quad(at, at + 0x100u, at + 0x200u) == 1);
        CHECK(world_quads == before + 1 && NEAR(world_quad.corner[3][2], 14.0f));
        CHECK(NEAR(world_quad.st[1][0], 0.5f) && memcmp(world_quad.rgba, G(at + 0x100u), 16) == 0);
        rac4_texture_place((int)(panel & 0x3FFFu), 0x00400000u);
        CHECK(!rac4_texture_panel(panel));

        /* The lines over it, (Cd - Cs) As + Cd: Cd (As + 1), then Cs As taken from it. */
        openrac_strip_state_set(6, func_00448F98(2));
        openrac_strip_state_set(0x42, 0x41);
        CHECK(rac4_corner_quad(at, at + 0x100u, at + 0x200u) == 1 && world_quads == before + 3);
        CHECK(earlier_quad.material.source_k == 0 && earlier_quad.material.dest_k == 1);
        CHECK(earlier_quad.material.dest_m == 1 && earlier_quad.flags == OPENRAC_QUAD_IMAGE);
        CHECK(world_quad.material.source_k == -1 && world_quad.material.dest_k == 0);
        CHECK(world_quad.material.dest_m == 1 && world_quad.flags == OPENRAC_QUAD_IMAGE);

        /* A screen that shows a picture of the game's: one quad with it, blended as set. */
        openrac_strip_state_set(0x42, 0x8000000044ull);
        CHECK(rac4_corner_quad(at, at + 0x100u, at + 0x200u) == 1 && world_quads == before + 4);
        CHECK(world_quad.flags == OPENRAC_QUAD_IMAGE && world_quad.image.pixels == 0x004000C0u);
        CHECK(world_quad.material.source_k == 1 && world_quad.material.dest_k == -1);

        /* The mask of a patch of heat haze stays a strip, until another texture is in its place. */
        CHECK(rac4_texture_haze_mask(func_00448F98(0x3B)));
        CHECK(rac4_corner_quad(at, at + 0x100u, at + 0x200u) == 0 && world_quads == before + 4);
        CHECK(!rac4_texture_haze_mask(func_00448F98(2)));

        /* The weapon upgrade's colour field, square to the view: to the sides of a wide picture. */
        for (int i = 0; i < 4; ++i) {
            GREF(float, at + (gaddr)i * 16u) = 10.0f;
            GREF(float, at + (gaddr)i * 16u + 4u) = i & 1 ? -7.0f : 7.0f;
            GREF(float, at + (gaddr)i * 16u + 8u) = i & 2 ? -7.0f : 7.0f;
        }
        for (int i = 0; i < 3; ++i) {
            GREF(float, 0x00229BC0u + (gaddr)i * 4u) = 0.0f;
            GREF(float, 0x00229BE0u + (gaddr)i * 4u) = i == 0 ? 1.0f : 0.0f;
            GREF(float, 0x00229BF0u + (gaddr)i * 4u) = i == 1 ? 1.0f : 0.0f;
        }
        wider_now = 4.0f / 3.0f;
        CHECK(rac4_corner_quad(at, at + 0x100u, at + 0x200u) == 1);
        CHECK(NEAR(world_quad.corner[0][1], 7.0f));
        rac4_quads_wide = 1;
        CHECK(rac4_corner_quad(at, at + 0x100u, at + 0x200u) == 1);
        CHECK(NEAR(world_quad.corner[0][1], 28.0f / 3.0f));
        CHECK(NEAR(world_quad.corner[3][1], -28.0f / 3.0f) && NEAR(world_quad.corner[3][2], -7.0f));
        rac4_quads_wide = 0;
        wider_now = 1.0f;
        usual();
    }

    /* A setting keeps its whole word: a constant weight is in the upper half. */
    func_0044DE80(0, 0x42, 0x4000000068ull, 0);
    CHECK(openrac_strip_state_now().blend == 0x4000000068ull);
    usual();
}

/* The drawing environment draws only nearer, which is outside the shapes, and leaves the blend; the
 * clear after it, and the copy at a frame's end, draw everywhere again. */
static void test_environment(void) {
    usual();
    GREF(gaddr, 0x00221E20u) = 0x01000000u;
    func_004E7990(0x42, 0x8000000048ull, 0);
    func_004E7990(0x4C, 0xFFFFFFFF00080000ull, 0);
    func_004E7A70(16, 99, 0, 100);

    const int before = whole_scissors;

    func_00459430();
    CHECK(whole_scissors == before + 1);
    func_00449E98(10, 20, 30, 50, 0x80202020u);
    CHECK(quad.flags == (OPENRAC_UI_FLAT | OPENRAC_UI_ADD | OPENRAC_UI_OUTSIDE));
    func_004594C8(0);
    func_00449E98(10, 20, 30, 50, 0x80202020u);
    CHECK(quad.flags == (OPENRAC_UI_FLAT | OPENRAC_UI_ADD));
    func_00459430();
    func_004597B8(0);
    func_00449E98(10, 20, 30, 50, 0x80202020u);
    CHECK(quad.flags == OPENRAC_UI_FLAT);

    /* The levels and the front end copy from the same texture, set by the display mode. */
    for (int level = 0; level <= 1; ++level) {
        const uint64_t source = 0xEA8020000ull + (unsigned)level;

        GREF(uint64_t, 0x0020BCF0u) = source;
        func_004E7990(0x47, 0x70000, 0);
        func_004E7990(0x08, 0, 0);
        func_004E7990(0x14, 0, 0);
        if (level) {
            func_L00_005C50F8();
        } else {
            func_00459758();
        }

        const openrac_strip_settings state = openrac_strip_state_now();

        CHECK(state.texture == source && state.tests == 0x31001 && state.clamp == 5);
        CHECK(state.filter == 0x100000261ull);
    }
    usual();
}

/* The HUD's corners go to a wide picture's edges, each slot its way; the health, menus, results and
 * messages stay (tests/rac4_hud_layout_test.cpp lays the groups out). */
int func_00448A68(int player) {
    CHECK(player == 1);
    return 4;
}

gaddr func_00448A20(int layout) {
    return 0x002F0200u + 0x10u * (gaddr)layout;
}

/* The split screen's frame: a line across, then the page over the views. */
void func_L00_005940A0__game(void) {
    CHECK(wide_now);
    func_005002A8(0x002F0000u);
    CHECK(wide_now);
}

static void test_hud(void) {
    GREF(gaddr, 0x002F0000u) = PAGE_AT;

    for (unsigned i = 0; i < 0x23; ++i) {
        GREF(gaddr, PAGE_AT + 0x58 + 4 * i) = ELEMENT(i);
    }

    func_005002A8(0x002F0000u);
    CHECK(slots_left == (1u << 6 | 1u << 0xB));
    CHECK(slots_right == (1u << 5 | 1u << 7 | 1u << 0xA));
    CHECK(part_side == 85);

    /* Under a full page of the online match's, the HUD's slots are not drawn; the messages are. */
    GREF(gaddr, 0x0022203Cu) = 0x002F0100u;
    GREF(int32_t, 0x002F0114u) = 1;
    covered_player = 1;
    slots_left = slots_right = 0;
    func_005002A8(0x002F0000u);
    CHECK((slots_left | slots_right) == 0);
    covered_player = 0;
    func_005002A8(0x002F0000u);
    CHECK((slots_left | slots_right) != 0);
    GREF(gaddr, 0x0022203Cu) = 0;

    /* Outside a page nothing is placed. */
    slots_left = slots_right = 0;
    func_0050C2B0(ELEMENT(5), 0, 0, 1.0f);
    CHECK(slots_left == 0 && slots_right == 0);
    CHECK(views == 0);

    /* The second of three players: his view is the lower left quarter, and reaches the window's side;
     * over the split screen's own frame the page is drawn as any other. */
    const float place[4] = {0.0f, 0.5f, 0.5f, 1.0f};
    const float wide = 4.0f / 3.0f;

    wider_now = wide;

    GREF(gaddr, 0x0022203Cu) = 0x002F0100u;
    GREF(int32_t, 0x002F0114u) = 1;
    GREF(int32_t, 0x0021EDC8u) = 2;
    memcpy(G(0x002F0200u + 4u * 0x10u), place, sizeof place);
    wides = 0;
    func_L00_005940A0();
    CHECK(views == 1 && ended_views == 1 && wides == 2 && !wide_now);
    CHECK(NEAR(view_drawn.rect[0], 256.0f - 256.0f * wide) && NEAR(view_drawn.rect[2], 256.0f));
    CHECK(NEAR(view_drawn.rect[1], 208.0f) && NEAR(view_drawn.rect[3], 416.0f));
    CHECK(NEAR(view_drawn.canvas[0], 0.0f) && NEAR(view_drawn.canvas[2], 256.0f));
    CHECK(NEAR(view_drawn.side, 42.5f) && view_drawn.scale == 1.0f && view_drawn.down == 0.0f);

    /* The page over all of them has none. */
    GREF(int32_t, 0x002F0114u) = 4;
    func_005002A8(0x002F0000u);
    CHECK(views == 1);
    GREF(int32_t, 0x0021EDC8u) = 0;
    wider_now = 1.0f;
}

/* The cutscenes' bars, and how the window is told to crop instead. */
static float bars[2][4];
static int bar_count, framed_now, crop_wanted;
static openrac_screen_effect effect_drawn;

int openrac_game_cutscenes_framed(void) {
    return framed_now;
}

void openrac_game_scene_crop(int wanted) {
    crop_wanted = wanted;
}

int openrac_ui_draw_rect(
    const openrac_game_ui_image* image,
    const float rect[4],
    const float cell[4],
    const uint32_t rgba[4],
    uint32_t flags
) {
    /* A masked label uses textured rectangles so the letters obey the same cut as the key. */
    if (image != NULL) {
        CHECK(cell != NULL && cell[0] == 40.0f && rgba[0] == 0x40E0E0E0u);
        CHECK(quad.flags == (OPENRAC_UI_FLAT | flags));
    } else {
        const uint32_t mask = OPENRAC_UI_SHAPE | OPENRAC_UI_OUTSIDE;

        CHECK(cell == NULL && (flags & ~mask) == OPENRAC_UI_FLAT);

        /* Only the key's outer rectangle has the light edge colour. */
        if ((rgba[0] & 0xFFFFFFu) == 0x505050u) {
            memcpy(key_edge, rect, sizeof key_edge);
        }
    }
    quad.flags = flags;
    ++rects;

    /* A key's boxes; the letterbox's are black. */
    if (rgba[0] != 0x80000000u) {
        return 1;
    }

    memcpy(bars[bar_count++ & 1], rect, sizeof bars[0]);
    return 1;
}

gaddr openrac_relocate_level_data(int from, gaddr address) {
    CHECK(from == 0);
    return address;
}

void func_L00_005B0A10__game(void) {}

static openrac_atmosphere air;
static int effects, finished;

/* The dedicated recorder call identifies the effect by its entry point and passes only strength. */
void openrac_frame_world_glow(uint32_t strength) {
    effect_drawn = (openrac_screen_effect){.kind = OPENRAC_SCREEN_GLOW, .strength = strength};
}

/* Records post effects. A glow sent here would cover the HUD instead of the world alone. */
void openrac_frame_screen_effect(const openrac_screen_effect* effect) {
    CHECK(effect->kind != OPENRAC_SCREEN_GLOW);
    effect_drawn = *effect;

    /* The atmosphere's layers belong to the caller and expire on return. */
    if (effect->kind == OPENRAC_SCREEN_ATMOSPHERE) {
        CHECK(effect->atmosphere != NULL);
        air = *effect->atmosphere;
        ++effects;
    }
}

void func_004FB940__game(void) {
    ++finished;
}

static int other_copies;

void func_004F8778__game(
    int texture, int width, int height, int add, int distance, int weight, unsigned rgb, unsigned z
) {
    CHECK(texture == 123 && width == 256 && height == 256 && !add && distance);
    CHECK(weight == 128 && rgb == 0x808080 && z == 0xFFFF);
    ++other_copies;
}

int func_L00_0068BD20(int layer, gaddr colours, gaddr corners, int scaled) {
    CHECK((layer == 0 || layer == 1) && scaled == 1);
    GREF(uint32_t, colours) = 0x20100804;
    GREF(uint32_t, colours + 4u) = 0x40302010;
    const float uv[16] = {0, 0, 1024, 0, 0, 512, 1024, 512, 1024, 0, 1024, 512, 0, 0, 0, 512};
    memcpy(G(corners), uv, sizeof uv);
    return 1;
}

static void test_atmosphere(void) {
    const gaddr weather = 0x004CD450u;
    const float right[4] = {256, 0, 640, 416};
    const float lower[4] = {-128, 208, 640, 416};

    /* A weather volume uses only its own copy, even if other images have the same shape. */
    openrac_game_ui_image image = {0};
    const uint64_t copy = 0x620010000ull | 0x3BE0u;

    GREF(uint32_t, 0x00223084u) = 0x3BE000u;
    CHECK(rac4_strip_image(copy, &image) == OPENRAC_STRIP_PICTURE);
    CHECK(rac4_strip_image(copy + 1u, &image) != OPENRAC_STRIP_PICTURE);
    GREF(uint32_t, 0x00223084u) = 0;
    CHECK(rac4_strip_image(copy, &image) != OPENRAC_STRIP_PICTURE);

    GREF(gaddr, 0x002202F8u) = weather;
    GREF(uint32_t, weather + 0x50u) = 2;
    GREF(uint8_t, weather + 0x68u) = 2;
    GREF(float, 0x00237240u + 0xA0u) = 32.0f;
    GREF(float, 0x00237240u + 0xA4u) = 1048576.0f;
    func_004F8778(123, 256, 256, 0, 1, 128, 0x808080, 0xFFFF);
    func_004FB940();
    CHECK(other_copies == 1 && effects == 0 && finished == 1);

    // The two tints, a rotating veil and Sepia Tone share one draw on the lower view.
    wider_now = 1.5f;
    views_drawing = 1;
    view_area = lower;
    func_L00_0068C370();
    func_004F8778(0, 256, 256, 0, 1, 128, 0x201008, 0xFFFF);
    func_004F8778(0, 256, 256, 0, 0, 192, 0x807060, ~0u);
    func_L00_0068BEE0(0, 0);
    func_L00_0068BEE0(0, 1);
    func_004F8778(0, 256, 208, 1, 1, 128, 0x808080, 0xFFFF);
    func_L00_0068AC58(128, 128, 100);
    CHECK(effects == 0);
    func_004FB940();
    CHECK(effects == 1 && finished == 2 && effect_drawn.blur == 2);
    CHECK(air.view_height == 0.5f);
    CHECK(effect_drawn.depth == 65535 && effect_drawn.near_plane == 0.03125f);
    CHECK(effect_drawn.far_plane == 1024 && air.monochrome == 0x80648080u);
    CHECK(air.distance_tint == 0x80201008u && !air.distance_add);
    CHECK(air.fixed_tint == 0xC0807060u && !air.fixed_add);
    CHECK(air.veil.pixels == 0x004000C0u && air.veil_add && air.veil.width == 64);
    CHECK(!air.veil_uses_alpha);
    CHECK(air.colour[0] == 0x20100804u && air.colour[1] == 0x40302010u);
    CHECK(NEAR(air.uv[0][0], -0.25f) && NEAR(air.uv[0][6], 1.25f));
    CHECK(NEAR(air.uv[0][7], 0.5f) && NEAR(air.uv[1][6], 0.5f));
    CHECK(NEAR(air.uv[1][7], 1.25f));

    // A tall view uses half the width. No tints or filter leak from the last view.
    view_area = right;
    GREF(uint8_t, weather + 0x68u) = 0;
    GREF(uint8_t, weather + 0x69u) = 2;
    func_L00_0068BEE0(0, 1);
    func_004F8778(0, 256, 208, 1, 1, 128, 0x808080, 0xFFFF);
    func_004FB940();
    CHECK(effects == 2 && !air.distance_tint && !air.fixed_tint && !air.monochrome);
    CHECK(air.veil_uses_alpha);
    CHECK(NEAR(air.uv[0][0], -0.125f) && NEAR(air.uv[0][6], 0.625f));
    CHECK(NEAR(air.uv[0][7], 1.0f));
    view_area = NULL;
    wider_now = 1.0f;
    views_drawing = 0;

    func_L00_0068AC58(128, 128, 128);
    func_004FB940();
    CHECK(effects == 3 && !air.veil.pixels && air.monochrome == 0x80808080u);
    CHECK(!effect_drawn.depth && !effect_drawn.blur);
    func_004FB940();
    CHECK(effects == 3 && finished == 5);
    usual();
}

static void test_letterbox(void) {
    const gaddr on = 0x002221B0u, height = 0x002221B4u;

    /* Not asked for: nothing. */
    func_L00_005B0A10();
    CHECK(bar_count == 0 && !crop_wanted);

    /* Half in, on the game's own picture. */
    GREF(int32_t, on) = 1;
    GREF(int32_t, height) = 26;
    func_L00_005B0A10();
    CHECK(bar_count == 2 && NEAR(bars[0][3], 26.0f) && NEAR(bars[0][2], 512.0f));
    CHECK(NEAR(bars[1][1], 416.0f - 26.0f) && NEAR(bars[1][3], 416.0f));

    /* Cutscenes framed in a 16:9 window: the window crops, no bars; at 4:3 and a bit, thin ones. */
    CHECK(rac4_letterbox_open() == 0.0f);
    framed_now = 1;
    GREF(int32_t, height) = 52;
    CHECK(NEAR(rac4_letterbox_open(), 0.0f));
    wider_now = 16.0f / 9.0f;
    CHECK(NEAR(rac4_letterbox_open(), 0.125f * 416.0f));
    wider_now = 4.0f / 3.0f;
    CHECK(NEAR(rac4_letterbox_open(), 0.125f * 416.0f));
    func_L00_005B0A10();
    CHECK(bar_count == 2 && crop_wanted);
    wider_now = 1.2f;
    func_L00_005B0A10();
    CHECK(bar_count == 4 && NEAR(bars[0][3], 0.1f * 0.5f * 416.0f));
    wider_now = 1.0f;
    framed_now = 0;
}

/* A weapon's upgrade: the black that clears its frame left out, its fade kept, its backdrop wide. */
void func_L00_0067FAE0(void);
void func_L00_005AF6F8(void);
static int upgrade_fade;
static float upgrade_away = 10.0f, upgrade_half = 7.0f;

/* Glyphs recorded before the world go behind the preview's full-screen backdrop. */
static int glyphs_at_world = -1;

/* Records where the preview puts its models in the drawing order. */
void openrac_frame_world(unsigned layers) {
    CHECK(layers == OPENRAC_DRAW_MOBYS);
    glyphs_at_world = glyphs;
}

/* A quad square before the camera, which looks along x with its left along y. */
static void upgrade_quad(void) {
    const gaddr record = 0x00722000u;

    memset(G(record), 0, 0x90);
    memset(G(0x00229BC0u), 0, 0x50);
    GREF(float, 0x00229BC0u) = 100.0f;
    GREF(float, 0x00229BE0u) = GREF(float, 0x00229BF4u) = GREF(float, 0x00229C08u) = 1.0f;

    for (gaddr i = 0; i < 4; ++i) {
        GREF(float, record + 16u * i) = 100.0f + upgrade_away;
        GREF(float, record + 16u * i + 4u) = i < 2 ? upgrade_half : -upgrade_half;
        GREF(float, record + 16u * i + 8u) = (i & 1) != 0 ? upgrade_half : -upgrade_half;
    }

    func_0044DB58(0, record, 0, 0);
}

/* Draws a preview with one label between its backdrop and its fade. */
void func_L00_0067FAE0__game(void) {
    /* The full black clear precedes the card (seen in game code: screen_effect_frame_draw). */
    func_00449BF8(0, 0, 0, 0x80);
    upgrade_quad();

    /* The level number at the top right (seen in game code: menu_preview_draw_level_up). */
    func_00454A70(500.0f, 110.0f, 2.0f, 2.0f, 0x78FFFFFFu, 0, 1, 2, 0, 0, 0.0f, 0.0f);

    /* The fade covers the label only during the transition. */
    if (upgrade_fade != 0) {
        func_00449BF8(0, 0, 0, upgrade_fade);
    }
}

void func_L00_005AF6F8__game(void) {
    func_00449BF8(0, 0, 0, 0x80);
}

/* Checks that the label follows the preview and only the final fade covers it. */
static void test_upgrade(void) {
    const int fills_before = fills, bars_before = bar_count;
    const int letters = glyphs;

    /* At 4:3 nothing is laid over the weapon. */
    func_L00_0067FAE0();
    CHECK(glyphs == letters + 1);
    CHECK(glyphs_at_world == letters);
    func_L00_005AF6F8();
    CHECK(glyphs_at_world == glyphs);
    CHECK(fills == fills_before && bar_count == bars_before);

    /* The fade, full too, is drawn; so is the same cover outside the upgrade. */
    upgrade_fade = 0x80;
    func_L00_0067FAE0();
    CHECK(glyphs_at_world == glyphs - 1);
    CHECK(fills == fills_before + 1 && fill_colour == 0x80000000u);
    upgrade_fade = 0;
    func_00449BF8(0, 0, 0, 0x80);
    CHECK(fills == fills_before + 2);

    /* At 16:9 the backdrop reaches a third further to each side, its height the same. */
    CHECK(NEAR(world_quad.corner[0][1], 7.0f));
    wider_now = 4.0f / 3.0f;
    func_L00_0067FAE0();
    CHECK(
        NEAR(world_quad.corner[0][1], 28.0f / 3.0f) && NEAR(world_quad.corner[3][1], -28.0f / 3.0f)
    );
    CHECK(NEAR(world_quad.corner[1][2], 7.0f) && NEAR(world_quad.corner[1][0], 110.0f));
    /* The noise is large enough; outside the upgrade nothing is widened. */
    upgrade_away = 0.5f;
    upgrade_half = 1.0f;
    func_L00_0067FAE0();
    CHECK(NEAR(world_quad.corner[0][1], 1.0f));
    upgrade_away = 10.0f;
    upgrade_half = 7.0f;
    upgrade_quad();
    CHECK(NEAR(world_quad.corner[0][1], 7.0f));
    CHECK(bar_count == bars_before);
    wider_now = 1.0f;
}

/* The glow: the game's strength, and the room it takes in the console's memory for its time. */
static void test_glow(void) {
    GREF(int32_t, 0x002209D0u) = 0x60;
    func_004FA8D0();
    CHECK(GREF(int32_t, 0x002209BCu) == 0x6000);
    func_004FAAA8();
    CHECK(effect_drawn.kind == OPENRAC_SCREEN_GLOW && effect_drawn.strength == 0x60u);
    CHECK(GREF(int32_t, 0x002209BCu) == 0);
}

/* Checks that a split view sends its own glow instead of keeping the whole frame's strength. */
static void test_split_glow(void) {
    /* Full strength in the next view (frame.h, seen in game code: func_004FAAA8). */
    const uint32_t strength = 0x80u;
    views_drawing = 1;
    GREF(uint32_t, 0x002209D0u) = strength;
    func_004FA8D0();
    func_004FAAA8();
    views_drawing = 0;

    CHECK(effect_drawn.kind == OPENRAC_SCREEN_GLOW && effect_drawn.strength == strength);
}

/* A loading picture over the whole screen: at 4:3 alone, in a wider window over its own sides. */
static void test_sides(void) {
    const gaddr pixels = 0x00A00000u;

    memset(G(pixels), 0x80, 512u * 512u * 4u);
    GREF(int32_t, 0x001DFCF4u) = 0x00080000;
    func_004E7E58(pixels, 0x00080000, 512, 512);
    CHECK(side_pictures == 0);
    wider_now = 16.0f / 9.0f / (4.0f / 3.0f);
    func_004E7E58(pixels, 0x00080000, 512, 512);
    CHECK(side_pictures == 1 && side_size[0] == 683 && side_size[1] == 512);
    /* As bright as the picture at its edge, darker at the window's. */
    CHECK(side_seam >= 0x7E && side_pixel[0] == 0x68 && side_pixel[3] == 0x80);
    /* A smaller one has none. */
    func_004E7E58(pixels, 0x00080000, 256, 256);
    CHECK(side_pictures == 1);
    wider_now = 1.0f;
}

void rac4_menu_log_text(float x, float y, gaddr text, int length);

void rac4_menu_log_text(float x, float y, gaddr text, int length) {
    (void)x, (void)y, (void)text, (void)length;
}

void rac4_menu_log_text_end(void);

void rac4_menu_log_text_end(void) {}

/* The drawing tests have no map change to cover. */
void rac4_show_loading_page(void);

void rac4_show_loading_page(void) {}

static int waiting_pages;

int rac4_front_waiting(void) {
    waiting_pages++;
    return 1;
}

static void test_match_cover(void) {
    waiting_pages = 0;
    GREF(int32_t, GAME_MODE) = MODE_LOADING;
    rac4_menu_cleared();
    rac4_menu_covered();
    GREF(int32_t, GAME_MODE) = MODE_ASSEMBLE;
    rac4_menu_covered();
    CHECK(waiting_pages == 2);
    GREF(int32_t, GAME_MODE) = MODE_PLAY;
    rac4_menu_cleared();
    rac4_menu_covered();
    CHECK(waiting_pages == 2);
}

int rac4_picture_covered(uint32_t rgba);

int rac4_picture_covered(uint32_t rgba) {
    (void)rgba;
    return 1;
}

void rac4_menu_log_glyph(void);

void rac4_menu_log_glyph(void) {}

/* No menu art on the fake disc. */
const char* openrac_env_string(const char* name) {
    (void)name;
    return "black,match";
}

uint32_t rac4_program_loads(void) {
    return programs;
}

int rac4_front_photo_pixels(int map, int side, uint8_t* rgba) {
    (void)map, (void)side, (void)rgba;
    return 0;
}

uint8_t* rac4_front_read_file(uint32_t start, uint32_t entry, uint32_t least) {
    (void)start, (void)entry, (void)least;
    return NULL;
}

/* A separate place for the copied pixels, as in the front end's image cache. */
uint32_t openrac_front_image_room(uint32_t* bytes) {
    *bytes = 0xE0000u;
    return 0x10000u;
}

void openrac_front_hand_over(uint32_t at, const void* data, uint32_t bytes) {
    CHECK(at >= 0x10000u && at + bytes <= 0xF0000u);
    memcpy(G(at), data, bytes);
}

/* GAME SCORE inherits the three players' emblem even after the menus replace the map's memory. */
static void test_score_panel(float wider, int parts) {
    /* The top right quarter above the dividing line (seen in game code: func_L00_005940A0). */
    const float points[] = {256, 0, 512, 0, 256, 207, 512, 207};
    const gaddr corners = 0x400000u;
    const gaddr pixels = 0x500000u;
    const gaddr palette = 0x600000u;
    /* The panel is a 256 by 128 indexed image (measured from the split frame image header). */
    const uint64_t panel = (PAGE & ~(0xFFull << 26)) | (8ull << 26) | (7ull << 30);

    ++programs;
    wider_now = wider;
    memcpy(G(corners), points, sizeof points);
    memset(G(corners + sizeof points), 0x80, sizeof quad.rgba);
    GREF(int32_t, 0x0021EDC8u) = 2;
    rac4_texture_place(0x100, pixels);
    rac4_texture_place(0x200, palette);
    GREF(uint8_t, pixels) = 7;
    GREF(uint8_t, palette) = 9;
    rac4_wide_holds(1);

    /* Online each player's view fills the screen: nothing lies in that quarter. */
    const int none = quads;

    campaign_online = 1;
    func_0044B278(corners, corners + sizeof points, panel);
    campaign_online = 0;
    CHECK(quads == none);

    func_0044B278(corners, corners + sizeof points, panel);
    rac4_wide_holds(0);

    const openrac_ui_quad live = quad;

    /* The emblem covers half a console screen, with the extra width going to its sides. */
    CHECK(live.image.width == 256 && live.image.height == 128);
    CHECK(NEAR(live.x[3] - live.x[0], 256.0f / wider));

    ++programs;
    GREF(int32_t, 0x0021EDC8u) = 0;
    GREF(uint8_t, pixels) = 0;
    GREF(uint8_t, palette) = 0;
    world_kept = 0;

    /* Both the first frame and the next get the emblem, with one snapshot between them. */
    for (int n = 0; n < 2; ++n) {
        const int before = quads;

        rac4_menu_backdrop_next(1);
        rac4_menu_cleared();
        CHECK(world_kept == 1 && world_at == before && quads == before + parts);
        CHECK(!wide_now && quad.rgba[0] == 0x80202020u);
        CHECK(NEAR(quad.x[0], live.x[0]) && NEAR(quad.x[3], live.x[3]));
        CHECK(GREF(uint8_t, quad.image.pixels) == 7 && GREF(uint8_t, quad.image.palette) == 9);
    }

    /* The next match had no emblem. */
    programs += 2;
    rac4_menu_backdrop_next(1);
    rac4_menu_cleared();
    CHECK(world_kept == 2 && quads == world_at);
}

void rac4_menu_log_left_out(uint64_t texture, float x, float y);

void rac4_menu_log_left_out(uint64_t texture, float x, float y) {
    (void)texture, (void)x, (void)y;
}

/* The effects' round light ends in black at its picture's edge and keeps its middle's level; asking
 * for it again changes no more, and another palette there is left alone. */
static void test_light_edge(void) {
    const gaddr record = 0x00237D40u + 16u * 0x2Cu, palette = 0x00400000u + 64u * 0x100u;
    const uint8_t levels[8] = {171, 86, 172, 87, 2, 29, 30, 193};
    const uint8_t cleared[8] = {167, 67, 168, 68, 0, 0, 1, 193};

    GREF(gaddr, 0x0022120Cu) = 0x00400000u;
    GREF(uint16_t, record + 8u) = 0x120;
    GREF(uint16_t, record + 10u) = 0x100;

    for (int i = 0; i < 8; ++i) {
        GREF(uint32_t, palette + 4u * (gaddr)i) = 0x80000000u | levels[i] * 0x010101u;
    }

    for (int times = 0; times < 2; ++times) {
        (void)func_00448F98(0x2C);

        for (int i = 0; i < 8; ++i) {
            CHECK(
                GREF(uint32_t, palette + 4u * (gaddr)i) == (0x80000000u | cleared[i] * 0x010101u)
            );
        }
    }

    GREF(uint32_t, palette) = 0x80404040u;
    (void)func_00448F98(0x2C);
    CHECK(GREF(uint32_t, palette) == 0x80404040u);
}

int main(void) {
    /* The console's memory and its scratchpad, at their own addresses from one base. */
    memory = calloc(1, 0x70004000u);
    CHECK(memory != NULL);
    openrac_guest_base = memory;
    set_screen();
    test_textures();
    test_glyphs();
    test_masked_page_key();
    test_sprite_key();
    test_key_centres();
    test_wide_keys();
    test_keys();
    test_sliders();
    test_boxes();
    test_interface();
    test_turned();
    test_reticle();
    test_shapes();
    test_frame();
    test_environment();
    test_frame_quads();
    test_world_quads();
    test_hud();
    test_letterbox();
    test_upgrade();
    test_light_edge();
    test_glow();
    test_split_glow();
    test_atmosphere();
    test_sides();
    /* Widths relative to 4:3, with two extra edge strips on each wider display. */
    test_score_panel(1.0f, 1);
    test_score_panel(16.0f / 12.0f, 3);
    test_score_panel(21.0f / 12.0f, 3);
    test_score_panel(32.0f / 12.0f, 3);
    test_match_cover();
    free(memory);
    return 0;
}
