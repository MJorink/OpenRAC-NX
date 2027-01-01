/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Size Matters in a picture wider than 4:3. The window keeps the game's vertical view and shows more
 * of the world to the sides, by as much as the picture is wider (openrac_game_picture_wider); the
 * player's Field of View opens the view both ways (openrac_game_view_opened).
 *
 * The game sets every projection up in one function (DISPLAY_SetupProjection; the modules' copy is
 * LEVEL_01:0x07B360), and takes from it what it draws: the planes that the spheres of the level's
 * parts, the plants, the characters and the effects are tested against (0x07B628), and the matrix
 * that puts sprites on the screen, with the edges they are left out at (DRAW_ApplyDisplay). So the
 * two angles are opened there, and all of these follow. In a level for two players each view is as
 * wide as the picture, and opens by as much.
 *
 * What the game places on the screen through that matrix is then in pixels of the whole picture. The
 * window opens the view of its own camera by itself: the profile gives it the game's own angles.
 *
 * The game's own 16:9 (g_AspectRatioID, "Audio Visual Settings") opens the view across for a
 * television that stretches the picture. The window's picture has the shape the player chose for it,
 * so that option is kept off in memory, as the other games' is. The player's setting, which is saved,
 * stays as it is. */
#include "wide_view.h"

#include "coop.h"
#include "game_protos.h"
#include "library.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"

/* The originals (libraries.tsv). */
void game_DISPLAY_SetupProjection__Fffff__game(
    float across, float down, float near_plane, float far_plane
);
void func_L01_00DC66E0__game(float across, float down, float near_plane, float far_plane);
float game_DISPLAY_CalcFovX__Ff__game(float down);
float func_L01_00DC7438__game(float down);
float func_L16_00EFA728__game(float down);

/* g_AspectRatioID: 1 while the game draws for a 16:9 television. */
#define ASPECT_RATIO 0x01EF5718u

/* What the picture that the game draws now is opened by. */
static rac5_opened_view s_view = {1.0f, 1.0f};

/* The display list that picture is built in. */
static gaddr s_list;

/* Keeps the game's own 16:9 off. */
static void keep_game_shape(void) {
    GREF(int, ASPECT_RATIO) = 0;
}

/* What the player's window and Field of View open the game's view by. All that wide_view.c writes into the
 * game's memory follows from this. */
static rac5_opened_view asked_view(void) {
    /* Two computers in one game compute the same numbers, whatever their windows are. */
    if (rac5_coop_on()) {
        return (rac5_opened_view){1.0f, 1.0f};
    }

    const float down = openrac_game_view_opened();

    return (rac5_opened_view){openrac_game_picture_wider() * down, down};
}

/* Takes the window's shape once a picture: the meshes of one picture need one projection. */
static void follow_picture(void) {
    /* The game builds each picture in the other of its two lists (dlib_displist_db_send_dma). */
    const gaddr list = GREF(gaddr, RAC5_CURRENT_LIST);

    /* Still the same picture. */
    if (list == s_list) {
        return;
    }

    s_list = list;
    s_view = asked_view();
    keep_game_shape();
}

rac5_opened_view rac5_wide_view(void) {
    return s_view;
}

/* The angle whose half has `times` the tangent of half of `angle`. By the game's own functions: what
 * goes into its memory has the same last bit on every computer. */
static float opened_angle(float angle, float times) {
    /* The game's own view keeps its number as it is. */
    return times == 1.0f ? angle : 2.0f * game_atanf(game_tanf(angle * 0.5f) * times);
}

/* DISPLAY_SetupProjection: the angles across and down, and the nearest and farthest depth. */
void game_DISPLAY_SetupProjection__Fffff(
    float across, float down, float near_plane, float far_plane
) {
    follow_picture();
    game_DISPLAY_SetupProjection__Fffff__game(
        opened_angle(across, s_view.across), opened_angle(down, s_view.down), near_plane, far_plane
    );
}

/* The modules' copy. */
void func_L01_00DC66E0(float across, float down, float near_plane, float far_plane) {
    follow_picture();
    func_L01_00DC66E0__game(
        opened_angle(across, s_view.across), opened_angle(down, s_view.down), near_plane, far_plane
    );
}

/* DISPLAY_CalcFovX: the angle across for an angle down, by the television's shape. A camera keeps the
 * result until it zooms, so a 16:9 one from before the option was put off would stay. */
float game_DISPLAY_CalcFovX__Ff(float down) {
    keep_game_shape();
    return game_DISPLAY_CalcFovX__Ff__game(down);
}

/* The modules' copy. */
float func_L01_00DC7438(float down) {
    keep_game_shape();
    return func_L01_00DC7438__game(down);
}

/* The copy of the levels for two players, whose views are twice as wide as high. */
float func_L16_00EFA728(float down) {
    keep_game_shape();
    return func_L16_00EFA728__game(down);
}
