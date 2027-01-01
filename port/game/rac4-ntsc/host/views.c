/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked's split screen, as Up Your Arsenal's (rac3-pal/host/mp_maps.c, "Split screen"). The
 * loop (level 0's 0x005962F8; 0x005AF630 in a scene) draws each player's view: 0x00595F48 lays it out
 * (view_layout_apply, 0x005AEA40, from the row 0x00448A20 gives) and runs DrawFrame (0x005AECE8) with
 * his camera. Then it lays out the whole screen, layout 0, and draws the lines between.
 *
 * So a layout other than 0 starts a view of the frame recorder and the next one ends it. Each view but
 * the last sends its list; with no vertical blank between them, they are one picture (screen.c).
 *
 * The rows of three and four players are quarters of the screen and stay. Two players have the upper
 * and the lower half: the game squeezes their view by a quarter to fill it, the port draws it in its
 * own shape, so the row's scale is the one at which what the game places by a point of the world meets
 * the drawn point. With the option game_split_screen they stand side by side instead, a layout the
 * game does not have: the row is the whole screen's, about the middle of the half.
 *
 * The campaign with three and four heroes (coop_heroes.h) has the views of a match of as many. The game
 * has no HUD of its own for them, so co-op's is laid out as in a view as wide as the screen and then
 * drawn in the quarter, as in one of two views side by side.
 * In a campaign online each player's view is the whole screen's, with one player's HUD. The game draws them
 * all, in the same order on every computer, and the recorder drops those of the others (openrac_frame_mute).
 */
#include "views.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#include "coop.h"
#include "draw_state.h"
#include "openrac/frame.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/picture.h"
#include "openrac/ui.h"

/* A row of the view layouts' table (0x003D74B0). */
typedef struct view_layout {
    /* The scissor's edges, in parts of the screen. */
    float left, right, top, bottom;
    /* The view's size and its middle from the screen's, in parts of the screen. */
    float width, height, middle_x, middle_y;
    /* Of two players' views: the vertical angle is three fifths. */
    int32_t low;
    /* What the camera's angle is multiplied by. */
    float angle;
} view_layout;

_Static_assert(sizeof(view_layout) == 0x28, "a row of the view layouts' table");

/* The layouts: one view, then the first of two, three and four players'. */
enum {
    WHOLE = 0,
    TWO = 1,
    THREE = 3,
    FOUR = 6
};

/* The view context: the tangents of half the view. */
#define VIEW_CONTEXT 0x00237240u
#define VIEW_TAN_X 0xB0u
#define VIEW_TAN_Y 0xB4u
/* Where the 2D goes: the size, the middle, the corners on the chip (0x005AEA40 fills it in). */
#define VIEW_RECT 0x001D3F40u
/* How the screen is split: 0 one view, 1 two, 2 three, 3 four. */
#define SPLIT_SCREEN 0x0021EDC8u
/* The chip's window: the screen's middle in it. */
#define CHIP_MIDDLE 2048

/* The game's width of a low view, at which its points of the world and the port's drawn ones agree: its
 * angle is a third wider and three fifths as high, in a half as high. */
#define LOW_WIDTH (5.0f / 6.0f)
#define LOW_ANGLE 1.33333f
/* The HUD's layouts: one player's, co-op's two, and a match's two and up to four players on one screen; and the number
 * the game gives with the last (0x004970F8; what it is for in 0x00501730 is not known). */
#define HUD_WHOLE 0
#define HUD_COOP_TWO 1
#define HUD_TWO 3
#define HUD_QUARTER 4
#define HUD_QUARTER_WITH 0x78
/* The most players on one screen. */
#define LOCAL_MOST 4
/* How wide co-op's two corners are together in the game's pixels, the weapon's and the bolts'; and with the
 * health between them. */
#define COOP_CORNERS 290.0f
#define COOP_WHOLE 490.0f
/* A tall view shows the world less wide, so it opens more, as Up Your Arsenal's. */
#define TALL_ANGLE 1.2f

/* A campaign online: the widest picture (32:9) to the game's 4:3, and the widest Field of View (120%). */
#define ONLINE_WIDER (8.0f / 3.0f)
#define ONLINE_OPENED 1.3f

/* 0x00448A20: a layout's row. */
gaddr func_00448A20(int layout);
/* 0x00448A68: the layout of a player's view. */
int func_00448A68(int player);
/* 0x00447988: the 2D's half size and pixel size, from its size. */
void func_00447988(void);
void func_L00_005AEA40__game(int layout);
void func_004970F8__game(int again);
int func_00497810__game(unsigned player);
int func_00497848__game(unsigned player);
void func_00497880__game(int player, gaddr x, gaddr y);

static struct {
    /* The views are being drawn: from the first one's layout to the whole screen's. */
    int drawing;
    /* The view being drawn, -1 for none. */
    int view;
    /* The option for two players side by side, as it stood when the HUD was laid out, and whether the
     * views lie so now. */
    int beside_wanted, beside;
    /* The lines between two views side by side come next. */
    int line;
    /* The game's screen, in its pixels. */
    float w, h;
    /* The view's part of the game's screen, and what it covers of the picture in the same pixels: past
     * the sides in a wider one. Both left, top, right, bottom. */
    float part[4], rect[4];
    /* The shape of the view, width over height, as the window shows it. */
    float shape;
    openrac_ui_split_view over;
    /* The horizontal tangent the last view was drawn with. */
    float tan_x;
} s = {.view = -1};

int rac4_views_drawing(void) {
    return s.drawing;
}

float rac4_view_opened(void) {
    return rac4_coop_on() ? ONLINE_OPENED : openrac_game_view_opened();
}

float rac4_view_wider(void) {
    if (rac4_coop_on()) {
        return ONLINE_WIDER;
    }

    const gaddr context = OPENRAC_DATA(VIEW_CONTEXT);
    const float x = GREF(float, context + VIEW_TAN_X), y = GREF(float, context + VIEW_TAN_Y);

    /* The whole screen's view opens as the picture does; so does one the game has not set up. */
    if (s.view < 0 || !(x > 0.01f && y > 0.01f)) {
        return openrac_game_picture_wider();
    }

    /* A view is drawn with the game's vertical angle and opens across to its shape. */
    return y * s.shape / x;
}

float rac4_views_wider(void) {
    if (rac4_coop_on()) {
        return ONLINE_WIDER;
    }

    const float x = GREF(float, OPENRAC_DATA(VIEW_CONTEXT) + VIEW_TAN_X);

    if (RAC4_WORD(int32_t, SPLIT_SCREEN) == 0 || !(x > 0.01f)) {
        return openrac_game_picture_wider();
    }

    return fmaxf(s.tan_x / x, openrac_game_picture_wider());
}

/* 0x004970F8: a level's HUD set up, its layout by the players on the screen. */
void func_004970F8(int again) {
    s.beside_wanted = !rac4_coop_on() && openrac_game_option("game_split_screen", 0) != 0;
    func_004970F8__game(again);
}

/* Whether `player`'s HUD is that of an online match's two, side by side: the game has none for a tall view,
 * so it is laid out as in a quarter, whose shape the upper half of the view has. Co-op keeps its own, with
 * the bolts and the experience, which a quarter's has not. */
static int hud_beside(unsigned player) {
    return s.beside_wanted && player < 2 && func_00497810__game(player) == HUD_TWO;
}

/* The same for co-op's two. */
static int coop_beside(unsigned player) {
    return s.beside_wanted && player < 2 && func_00497810__game(player) == HUD_COOP_TWO;
}

/* The same for a hero of three or four in the campaign. */
static int coop_quarter(unsigned player) {
    return RAC4_WORD(int32_t, SPLIT_SCREEN) >= 2 && player < 4
           && func_00497810__game(player) == HUD_COOP_TWO;
}

/* 0x00497810: the HUD layout of `player`. */
int func_00497810(unsigned player) {
    if (rac4_coop_on()) {
        return player < LOCAL_MOST ? HUD_WHOLE : func_00497810__game(player);
    }

    return hud_beside(player) ? HUD_QUARTER : func_00497810__game(player);
}

/* 0x00497848: the number given with the layout. */
int func_00497848(unsigned player) {
    return hud_beside(player) ? HUD_QUARTER_WITH : func_00497848__game(player);
}

/* 0x00497880: where his view starts, in parts of the screen. */
void func_00497880(int player, gaddr x, gaddr y) {
    if (rac4_coop_on()) {
        GREF(float, x) = GREF(float, y) = 0.0f;
        return;
    }

    if (hud_beside((unsigned)player) || coop_beside((unsigned)player)) {
        GREF(float, x) = player == 1 ? 0.5f : 0.0f;
        GREF(float, y) = 0.0f;
        return;
    }

    if (coop_quarter((unsigned)player)) {
        const gaddr row = func_00448A20(func_00448A68(player));

        GREF(float, x) = GREF(float, row + offsetof(view_layout, left));
        GREF(float, y) = GREF(float, row + offsetof(view_layout, top));
        return;
    }

    func_00497880__game(player, x, y);
}

int rac4_view_covers(float rect[4]) {
    if (s.view < 0) {
        return 0;
    }

    memcpy(rect, s.rect, sizeof s.rect);
    return 1;
}

/* A part of the frame being drawn covers the window (rac4_wide_holds). */
static int s_wide;

void rac4_wide_holds(int on) {
    s_wide = on;
    openrac_frame_wide(on);
}

int rac4_wide_held(void) {
    return s_wide;
}

void rac4_wide(int on) {
    openrac_frame_wide(on || s_wide);
}

int rac4_split_canvas(rac4_view_canvas* canvas) {
    if (s.view < 0) {
        return 0;
    }

    *canvas = (rac4_view_canvas){
        .player = s.view,
        .left = s.over.canvas[0],
        .top = s.over.canvas[1],
        .width = s.rect[2] - s.rect[0],
        .height = s.rect[3] - s.rect[1],
        .middle_x = (s.rect[0] + s.rect[2]) * 0.5f,
        .middle_y = (s.rect[1] + s.rect[3]) * 0.5f,
        .beside = s.beside,
        .views = 1 + RAC4_WORD(int32_t, SPLIT_SCREEN),
    };

    return 1;
}

/* Moves the game's 2D to `r` (left, top, right, bottom on its screen). */
static void place_2d(const float r[4]) {
    const int left = (int)floorf(r[0] + 0.5f), top = (int)floorf(r[1] + 0.5f);
    const int right = (int)floorf(r[2] + 0.5f), bottom = (int)floorf(r[3] + 0.5f);
    const int origin_x = CHIP_MIDDLE - ((int)s.w >> 1), origin_y = CHIP_MIDDLE - ((int)s.h >> 1);
    const int32_t rect[8] =
        {right - left,
         bottom - top,
         left + (right - left) / 2,
         top + (bottom - top) / 2,
         (origin_x + left) * 16,
         (origin_y + top) * 16,
         (origin_x + right) * 16,
         (origin_y + bottom) * 16};

    memcpy(G(OPENRAC_DATA(VIEW_RECT)), rect, sizeof rect);
    func_00447988();
}

int rac4_views_beside(void) {
    return RAC4_WORD(int32_t, SPLIT_SCREEN) == 1 && s.beside;
}

int rac4_beside_hud(rac4_hud_beside* hud) {
    const int quarter = s.view >= 0 && !s.beside && coop_quarter((unsigned)s.view);

    if (s.view < 0 || !(s.beside || quarter)) {
        return 0;
    }

    const float across = s.rect[2] - s.rect[0];
    const int coop = quarter || coop_beside((unsigned)s.view);
    /* Co-op's is as wide as the screen: it keeps its size while its two corners fit. */
    const float fit = coop ? fminf(1.0f, across / COOP_CORNERS) : 1.0f;
    /* Three and four campaign players share half the width of a two-player HUD. */
    const float scale = quarter ? 0.65f * fit : fit;
    const float left = coop ? 0.0f : s.part[0], right = coop ? s.w : s.part[2];

    *hud = (rac4_hud_beside){
        .view =
            {.rect = {s.rect[0], s.rect[1], s.rect[2], s.rect[1] + 0.5f * s.h},
             .canvas = {left, 0.0f, right, 0.5f * s.h},
             .scale = scale,
             .side = 0.5f * (across - (right - left) * scale)},
        .narrow = coop && across < COOP_WHOLE * scale,
        .coop = coop,
        .quarter = quarter,
    };

    return 1;
}

void rac4_view_interface(int on) {
    rac4_hud_beside hud;

    if (s.view < 0) {
        return;
    }

    if (!rac4_beside_hud(&hud)) {
        place_2d(on ? s.part : s.over.canvas);
        openrac_ui_view(&s.over);
        return;
    }

    /* The page takes its place and its scale from the view's row (0x005002A8). */
    const gaddr row = func_00448A20(hud.quarter ? func_00448A68(s.view) : TWO + s.view);
    const float whole = hud.quarter ? 0.5f : 1.0f;

    GREF(float, row + offsetof(view_layout, left)) = (on ? hud.view.canvas[0] : s.part[0]) / s.w;
    GREF(float, row + offsetof(view_layout, top)) = (on ? hud.view.canvas[1] : s.part[1]) / s.h;
    GREF(float, row + offsetof(view_layout, width)) = on ? (hud.coop ? 1.0f : 0.5f) : whole;
    GREF(float, row + offsetof(view_layout, height)) = on ? 0.5f : whole;
    place_2d(on ? hud.view.canvas : s.over.canvas);
    openrac_ui_view(&s.over);
}

/* The split screen's lines are being drawn. */
static int s_lines;

void rac4_view_lines(int on) {
    s_lines = on;
}

int rac4_view_line(int* y0, int* y1, int* x0, int* x1) {
    if (s_lines && rac4_coop_on()) {
        return 0;
    }

    /* Only the line itself: from side to side, from the middle line to the next. */
    if (!s.line || *y0 != (int)s.h >> 1 || *y1 != *y0 + 1 || *x0 != 0 || *x1 != (int)s.w) {
        return 1;
    }

    s.line = 0;
    *x0 = ((int)s.w >> 1) - 1;
    *x1 = ((int)s.w >> 1) + 1;
    *y0 = 0;
    *y1 = (int)s.h;
    return 1;
}

/* How many players share the screen in `layout`, and the first of their layouts. */
static int first_of(int layout) {
    return layout >= FOUR ? FOUR : layout >= THREE ? THREE : TWO;
}

/* Writes the row of two players' `player`, which the game reads next. */
static void write_row(int layout, int player) {
    const float wider = openrac_game_picture_wider();
    const float half = player == 0 ? 0.0f : 0.5f, middle = player == 0 ? -0.25f : 0.25f;
    view_layout v = {0.0f, 1.0f, half, half + 0.5f, LOW_WIDTH, 0.5f, 0.0f, middle, 1, LOW_ANGLE};

    /* A tall view is the whole screen's about the middle of its half of the picture. */
    if (s.beside) {
        v = (view_layout){
            half, half + 0.5f, 0.0f, 1.0f, 1.0f, 1.0f, middle * wider, 0.0f, 0, TALL_ANGLE
        };
    }

    memcpy(G(func_00448A20(layout)), &v, sizeof v);
}

/* Starts the view of `layout`, which the game has laid out. */
static void start(int layout) {
    view_layout v;
    const float wider = openrac_game_picture_wider();
    const float more = (wider - 1.0f) * s.w * 0.5f;

    memcpy(&v, G(func_00448A20(layout)), sizeof v);

    /* A row with no part of the screen is no view. */
    if (!(v.right > v.left && v.bottom > v.top)) {
        return;
    }

    s.view = layout - first_of(layout);
    s.part[0] = v.left * s.w;
    s.part[1] = v.top * s.h;
    s.part[2] = v.right * s.w;
    s.part[3] = v.bottom * s.h;

    memcpy(s.rect, s.part, sizeof s.rect);
    s.rect[0] = s.part[0] * wider - more;
    s.rect[2] = s.part[2] * wider - more;

    /* The game's screen is 4:3 whatever its pixels are. */
    const float across = s.rect[2] - s.rect[0], down = s.rect[3] - s.rect[1];

    s.shape = (4.0f / 3.0f) * (across / s.w) / (down / s.h);
    s.tan_x = GREF(float, OPENRAC_DATA(VIEW_CONTEXT) + VIEW_TAN_Y) * s.shape;

    /* What stands over the world is placed about the game's middle of the view, which comes to the
     * middle of what the view covers. */
    const float x = (0.5f + v.middle_x) * s.w, y = (0.5f + v.middle_y) * s.h;

    s.over = (openrac_ui_split_view){
        .rect = {s.rect[0], s.rect[1], s.rect[2], s.rect[3]},
        .canvas = {x - across * 0.5f, y - down * 0.5f, x + across * 0.5f, y + down * 0.5f},
        .scale = 1.0f,
    };

    /* The recorder takes the view in shares of the whole picture. */
    const openrac_frame_viewport share = {s.part[0], s.part[1], s.part[2], s.part[3]};

    openrac_frame_screen(s.w, s.h);
    openrac_frame_view_begin(s.view, &share);
    rac4_view_interface(0);
}

/* The view of `layout` in a campaign online: the whole screen's, kept when it is this player's. For the
 * helpers above there is no view then: all is drawn as with one player. */
static void start_online(int layout) {
    const openrac_frame_viewport whole = {0.0f, 0.0f, s.w, s.h};

    memcpy(G(func_00448A20(layout)), G(func_00448A20(WHOLE)), sizeof(view_layout));
    func_L00_005AEA40__game(layout);

    const int own = layout - first_of(layout) == rac4_coop_own();

    openrac_frame_mute(!own);

    if (own) {
        openrac_frame_screen(s.w, s.h);
        openrac_frame_view_begin(0, &whole);
    }
}

/* 0x005AEA40 of level 0, view_layout_apply: `layout` 0 is the whole screen, any other a view of it. */
void func_L00_005AEA40(int layout) {
    /* The view before it ends while the camera is still its own. */
    if (s.view >= 0) {
        openrac_ui_view(NULL);
        openrac_frame_view_end();
    }

    s.view = -1;

    if (rac4_coop_on() && s.drawing) {
        openrac_frame_view_end();
        openrac_frame_mute(0);
    }

    if (layout == WHOLE) {
        s.line = s.drawing && s.beside;
        s.drawing = 0;
        func_L00_005AEA40__game(layout);
        return;
    }

    if (!s.drawing) {
        int width, height;

        rac4_screen_size(&width, &height);
        s.w = (float)width;
        s.h = (float)height;
        s.beside = layout < THREE && s.beside_wanted;
        s.drawing = 1;
        s.line = 0;
        /* The loop sends a list after its last blank, and the next picture's with no blank between: a
         * blank at that send held split screen at two thirds of the game's speed. */
        openrac_game_picture_spans_sends();
    }

    if (rac4_coop_on()) {
        start_online(layout);
        return;
    }

    if (layout < THREE) {
        write_row(layout, layout - TWO);
    }

    func_L00_005AEA40__game(layout);

    /* The width was for the points of the world. The HUD is cut to it too (0x00501CB8), and is as wide as
     * its view. */
    if (layout < THREE) {
        GREF(float, func_00448A20(layout) + offsetof(view_layout, width)) = 1.0f;
    }

    start(layout);
}
