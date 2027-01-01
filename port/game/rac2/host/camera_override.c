/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Going Commando: a mod's camera (openrac_api.camera_set), as Ratchet & Clank's
 * (rac1/host/camera_override.c says more).
 *
 * The game builds its view matrices (func_00279D18) from the camera block's eye (0x001B5340) and
 * rotation rows forward, left, up (0x001B5570, four floats each). A mod's camera is written over
 * them right before each build (each disc's addresses in rac2_addresses.h), in play only, until
 * the mod lets it go or the level goes. The camera the game made itself is kept first
 * (openrac_api.camera_view).
 */
#include <string.h>

#include "game_protos.h"
#include "openrac/game_host.h"
#include "rac2.h"

#define CAMERA_EYE OPENRAC_DATA(RAC2_g_cameraPos)
#define CAMERA_ROWS OPENRAC_DATA(RAC2_g_cameraMatrix)

/* The mod's camera and the program load it was set in, and the game's own as it last made it. */
static struct {
    int on;
    uint32_t loads;
    float eye[3], rows[9];
} mod_camera, game_camera;

/* Whether a level's program runs, the only place a mod may hold the camera. */
static int in_level(void) {
    return openrac_game_loaded_overlay() >= 0;
}

int rac2_camera_set(const float eye[3], const float rows[9]) {
    /* No eye or rows lets the mod's camera go. */
    if (eye == NULL || rows == NULL) {
        mod_camera.on = 0;
        return 1;
    }

    if (!in_level()) {
        return 0;
    }

    memcpy(mod_camera.eye, eye, sizeof(mod_camera.eye));
    memcpy(mod_camera.rows, rows, sizeof(mod_camera.rows));
    mod_camera.loads = rac2_program_loads();
    mod_camera.on = 1;

    return 1;
}

int rac2_camera_view(float eye[3], float rows[9]) {
    if (!in_level() || !game_camera.on || game_camera.loads != rac2_program_loads()) {
        return 0;
    }

    memcpy(eye, game_camera.eye, sizeof(game_camera.eye));
    memcpy(rows, game_camera.rows, sizeof(game_camera.rows));

    return 1;
}

/* The view build: the game's camera kept, a mod's written over it, then the game's own build. */
void func_00279D18(void) {
    if (in_level()) {
        float* eye = (float*)G(CAMERA_EYE);
        float* rows = (float*)G(CAMERA_ROWS);

        memcpy(game_camera.eye, eye, sizeof(game_camera.eye));

        for (int i = 0; i < 3; ++i) {
            memcpy(game_camera.rows + 3 * i, rows + 4 * i, 3 * sizeof(float));
        }

        game_camera.loads = rac2_program_loads();
        game_camera.on = 1;

        /* A camera set in an earlier program belongs to the level before, so it goes. */
        if (mod_camera.on && mod_camera.loads != game_camera.loads) {
            mod_camera.on = 0;
        }

        /* Only in play: the pause menu sets itself up from the camera it finds. */
        if (mod_camera.on && GREF(int32_t, OPENRAC_DATA(RAC2_g_nGameState)) == 0) {
            memcpy(eye, mod_camera.eye, sizeof(mod_camera.eye));

            for (int i = 0; i < 3; ++i) {
                memcpy(rows + 4 * i, mod_camera.rows + 3 * i, 3 * sizeof(float));
            }
        }
    }

    func_00279D18__game();
}
