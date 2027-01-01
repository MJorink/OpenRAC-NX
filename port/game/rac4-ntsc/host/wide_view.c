/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked: the view tests of the draw callbacks in a picture wider than the game's
 * (rac3-pal/host/wide_view.c; rac1/host/wide_view.c says what they are and why). The camera block
 * and the view context have Up Your Arsenal's layout, and the sphere test (0x00453CB0) reads the same
 * fields.
 *
 * DrawFrame's draw callbacks are not tables here: each of its lists is a chain of nodes, and one
 * routine (0x00449448) runs them all. The view is opened while it does (game fix fix_wide_liquids),
 * and each callback's argument is kept as the owner of the quads it draws.
 *
 * Outside the lists, what the game asks the sphere test for an effect's sake is camera_test_sphere
 * (0x0047BDC0: smoke, explosions, lights that go out when no camera sees them), opened as an update's
 * (fix_wide_moby_effects). So are the four sides of the picture that a doorway's rain, mist and tint
 * are cut to (view_side_planes_build, level 0's 0x0068DBF8), made from the same cull matrix.
 *
 * A 2D mark on a point of the world (the rings on the enemy a weapon aims at, the lock-on marker, a
 * player's name) takes its place from view_project_point (level 0's 0x005AB750), which projects with
 * the game's own lens. The window's Field of View moves the point and not the mark, so the place is
 * moved by as much (game fix fix_fov_marks), as Up Your Arsenal's.
 */
#include <stdint.h>
#include <string.h>

#include "coop.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "render.h"
#include "views.h"

#define WIDE_CAMERA OPENRAC_DATA(0x00229A80u)
#define WIDE_VIEW OPENRAC_DATA(0x00237240u)
#define WIDE_PICTURE rac4_view_wider()
#define WIDE_OPENED rac4_view_opened()
#define WIDE_FIX_ON(flag) (*(flag) != 0 || rac4_coop_on())
#include "../../common/lib/wide_view_lists.h"

gaddr rac4_draw_owner;
gaddr rac4_draw_callback;
unsigned rac4_draw_ordinal;

/* The game's word that says callbacks run, unless the list is the one 0x00221220 names. */
#define RUNNING 0x0021EB74u
#define QUIET_LIST 0x00221220u

/* A callback's node: its function, its argument, the next node, and, in the first, the last. */
enum {
    NODE_FUNCTION = 0,
    NODE_ARGUMENT = 4,
    NODE_NEXT = 8,
    NODE_LAST = 12,
    OWNER_STATE = 0x20,
    OWNER_GONE = 0xFD /* and 0xFE: a moby freed since */
};

static const unsigned char* g_fix_liquids;
static const unsigned char* g_fix_effects;
static int g_effects;
static float g_effect_wider = 1.0f, g_effect_taller = 1.0f;

/* The first node of the list being run. */
static gaddr g_first;

int func_00453CB0__game(gaddr sphere, float far);
int func_00453DA8__game(gaddr sphere, gaddr camera, float radius, gaddr out);
int func_0047BDC0__game(__int128 centre, float radius, gaddr out);
void func_L00_0068DBF8__game(void);
__int128 func_L00_005AB750__game(__int128 point);

/* Whether the callback's argument is a moby the game has freed. */
static int gone(gaddr argument) {
    const int state = argument != 0 ? GREF(uint8_t, argument + OWNER_STATE) : 0;

    return state == OWNER_GONE || state == OWNER_GONE + 1;
}

/* The list's nodes in turn, as the game's routine: a callback may add nodes at the end. */
static void run_nodes(void) {
    const gaddr outer = rac4_draw_owner, outer_callback = rac4_draw_callback;
    const unsigned outer_ordinal = rac4_draw_ordinal;

    /* Each node, its successor read after it ran. */
    for (gaddr node = g_first; node != 0; node = GREF(gaddr, node + NODE_NEXT)) {
        const gaddr function = GREF(gaddr, node + NODE_FUNCTION);
        const gaddr argument = GREF(gaddr, node + NODE_ARGUMENT);

        /* What it would draw is gone. */
        if (gone(argument)) {
            continue;
        }

        rac4_draw_owner = argument;
        rac4_draw_callback = function;
        rac4_draw_ordinal = 0;
        GFN(void (*)(int), function)((int)argument);
    }

    rac4_draw_owner = outer;
    rac4_draw_callback = outer_callback;
    rac4_draw_ordinal = outer_ordinal;
}

/* 0x00449448: the callbacks of the list at `list`, its view opened as wide as the picture. */
void func_00449448(gaddr list) {
    const gaddr outer = g_first;
    const gaddr first = GREF(gaddr, list);
    float taller;
    const float wider = wide_wider_for(&g_fix_liquids, "fix_wide_liquids", &taller);

    /* The list the game runs without saying so. */
    if (first != GREF(gaddr, OPENRAC_DATA(QUIET_LIST))) {
        GREF(uint8_t, OPENRAC_DATA(RUNNING)) = 1;
    }

    /* The chain ends at its last node, whatever that pointed to. */
    GREF(gaddr, GREF(gaddr, first + NODE_LAST) + NODE_NEXT) = 0;
    g_first = first;
    wide_run_list(run_nodes, wider, taller);
    g_first = outer;
    GREF(uint8_t, OPENRAC_DATA(RUNNING)) = 0;
}

/* The game's sphere test. */
static int game_sphere(gaddr sphere, float far) {
    return func_00453CB0__game(sphere, far);
}

/* 0x00453CB0: 1 in view, 0 across its edge, -1 outside; opened while a list or an effect's test
 * runs. */
int func_00453CB0(gaddr sphere, float far) {
    return wide_sphere(game_sphere, sphere, far, g_effects, g_effect_wider, g_effect_taller);
}

/* 0x00453DA8: the same against one player's camera at `camera`, its depth to `out`: what
 * camera_test_sphere asks for each of several players, opened as wide as their views. */
int func_00453DA8(gaddr sphere, gaddr camera, float radius, gaddr out) {
    float taller;
    const float wider =
        g_effects > 0 && wide_wider_for(&g_fix_effects, "fix_wide_moby_effects", &taller) > 1.0f
            ? rac4_views_wider() * taller
            : 1.0f;

    if (!(wider > 1.0f)) {
        return func_00453DA8__game(sphere, camera, radius, out);
    }

    wide_opened clip;

    wide_open_clip(&clip, wider, taller);
    const int result = func_00453DA8__game(sphere, camera, radius, out);

    wide_close_view(&clip);
    return result;
}

/* camera_test_sphere (0x0047BDC0): the sphere at `centre` against the camera's view, or, with several
 * players, each one's; the distance's square goes to `out`. */
int func_0047BDC0(__int128 centre, float radius, gaddr out) {
    /* The first of nested tests sets the opening. */
    if (g_effects++ == 0) {
        g_effect_wider = wide_wider_for(&g_fix_effects, "fix_wide_moby_effects", &g_effect_taller);
    }

    const int result = func_0047BDC0__game(centre, radius, out);

    g_effects--;

    return result;
}

/* view_side_planes_build (level 0's 0x0068DBF8): the picture's four sides, which the weather seen through
 * a doorway is cut to, as far out as the picture goes. */
void func_L00_0068DBF8(void) {
    float taller;
    const float wider = wide_wider_for(&g_fix_effects, "fix_wide_moby_effects", &taller);

    /* The game's own view, or a list's run has the matrix open already. */
    if (!(wider > 1.0f) || g_lists > 0) {
        func_L00_0068DBF8__game();
        return;
    }

    wide_opened matrix;

    wide_open_matrix(&matrix, wider, taller);
    func_L00_0068DBF8__game();
    wide_close_view(&matrix);
}

/* view_project_point (level 0's 0x005AB750): where a point of the world stands on the screen, x and y in
 * 16ths of a pixel, as the window's lens shows it: that many times nearer the view's middle. */
__int128 func_L00_005AB750(__int128 point) {
    enum {
        VIEW_MIDDLE_X = 0x1A0, /* view context: the middle of the view, in pixels ... */
        VIEW_MIDDLE_Y = 0x1A4  /* ... across and down */
    };

    static const unsigned char* fix;
    const __int128 place = func_L00_005AB750__game(point);

    /* The fix's switch is looked up once and read on every call. */
    if (!fix) {
        fix = openrac_game_fix("fix_fov_marks");
    }

    /* A split screen's views have the game's own lens. In a campaign online every computer has the same
     * memory, whatever its player's Field of View: the place stays the game's. */
    if (!*fix || rac4_views_drawing() || rac4_coop_on()) {
        return place;
    }

    const float lens = openrac_game_view_lens();

    /* The game's own lens moves nothing. */
    if (lens == 1.0f || !(lens > 0.0f)) {
        return place;
    }

    const float x = GREF(float, WIDE_VIEW + VIEW_MIDDLE_X) * 16.0f;
    const float y = GREF(float, WIDE_VIEW + VIEW_MIDDLE_Y) * 16.0f;
    float at[4];
    __int128 moved;

    memcpy(at, &place, sizeof at);
    at[0] = x + (at[0] - x) / lens;
    at[1] = y + (at[1] - y) / lens;
    memcpy(&moved, at, sizeof moved);
    return moved;
}
