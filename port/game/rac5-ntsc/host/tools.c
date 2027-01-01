/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What the port asks Size Matters about itself: its mode, the hero, the camera and the bolts, and
 * its levels for the developer's level menu. */
#include <math.h>
#include <string.h>

#include "draw.h"
#include "game_protos.h"
#include "game_state.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "rad.h"

/* The module's mode: the one now, the next one and its argument (seen in game code: LEVEL_01
 * 0x01A590, 0x01A828). */
#define MODE_NOW RAC5_LEVEL_DATA(0x0022FBE8u)
#define MODE_PLAY 4

/* The camera of the view that is drawn: its matrix, two systems of 0x30 bytes, and which of them
 * is shown (seen in game code: CAMERA_Update). A system keeps a stack of {update, argument} and
 * its top. */
#define CAMERA RAC5_LEVEL_DATA(0x001EF248u)
#define CAMERA_PLACE 0x30u
#define CAMERA_SYSTEMS 0x90u
#define CAMERA_SHOWN 0xF0u
#define SYSTEM_BYTES 0x30u
#define SYSTEM_TOP 0x20u
/* The update of a camera that stands where a scene has put it: a pick-up, the ship's landing. */
#define FIXED_CAMERA OPENRAC_LCODE(1, RAC5_BASE_01 + RAC5_AT(01, 0x001370u))

/* The first player: his matrix, whose rows are right, up, forward and the place, and his state. */
#define HERO RAC5_LEVEL_DATA(0x00235140u)
#define HERO_FORWARD 0x20u
#define HERO_PLACE 0x30u
#define HERO_STATE 0x100u

/* An address in the game's memory with `bytes` after it. */
static int readable(gaddr address, uint32_t bytes) {
    return address != 0 && address < GUEST_RAM_SIZE - bytes;
}

int rac5_in_level(void) {
    const int module = openrac_game_loaded_overlay();

    return module >= RAC5_MODULE_FIRST && module <= RAC5_MODULE_LAST
           && GREF(uint8_t, RAC5_SETTINGS + RAC5_SETTINGS_MADE) == 1;
}

int rac5_level_for_two(void) {
    const int module = openrac_game_loaded_overlay();

    return module >= RAC5_MODULE_TWO_FIRST && module <= RAC5_MODULE_TWO_LAST;
}

/* Where the camera is, whose matrix is all 0 until the level's first picture. */
static int camera_position(float xyz[3]) {
    const gaddr camera = rac5_in_level() ? GREF(gaddr, CAMERA) : 0;

    /* No level, or no camera yet. */
    if (!readable(camera, CAMERA_SHOWN)) {
        return 0;
    }

    memcpy(xyz, G(camera + CAMERA_PLACE), 3 * sizeof(float));

    return xyz[0] != 0.0f || xyz[1] != 0.0f || xyz[2] != 0.0f;
}

/* Whether the camera shown stands where a scene has put it. */
static int scene_camera(void) {
    const gaddr camera = GREF(gaddr, CAMERA);

    /* None before the level's first frame, and no scenes for two players. */
    if (rac5_level_for_two() || !readable(camera, CAMERA_SHOWN + 4u)) {
        return 0;
    }

    const gaddr system =
        camera + CAMERA_SYSTEMS + (GREF(uint32_t, camera + CAMERA_SHOWN) & 1u) * SYSTEM_BYTES;
    const uint32_t top = GREF(uint32_t, system + SYSTEM_TOP);

    /* A stack has four places. */
    return top < 4u && GREF(gaddr, system + top * 8u) == FIXED_CAMERA;
}

int rac5_mode(uint32_t* mode) {
    /* The front end plays nothing. */
    if (openrac_game_loaded_overlay() == RAC5_MODULE_MENU) {
        *mode = RAC5_MODE_MENU;
        return 1;
    }

    /* The flights between two levels have no mode. */
    if (!rac5_in_level()) {
        return 0;
    }

    const uint32_t now = GREF(uint32_t, MODE_NOW);
    float camera[3];

    /* A film runs in the mode of play, and so does the end of the loading. In play itself the
     * window may open the view, but not a scene's. */
    if (rac5_film_open()) {
        *mode = RAC5_MODE_SCENE;
    } else if (now == 0 || (now == MODE_PLAY && !camera_position(camera))) {
        *mode = RAC5_MODE_STARTING;
    } else if (now == MODE_PLAY) {
        *mode = scene_camera() ? RAC5_MODE_SCENE : RAC5_MODE_PLAY;
    } else {
        *mode = now;
    }

    return 1;
}

/* Where the hero is. */
static int hero_position(float xyz[3]) {
    /* No hero outside a level. */
    if (!rac5_in_level()) {
        return 0;
    }

    memcpy(xyz, G(HERO + HERO_PLACE), 3 * sizeof(float));

    return 1;
}

/* Where he is, how far he has turned about the upright axis, and what he does. */
static int hero(float position[3], float rotation[3], int32_t* state) {
    /* No hero outside a level. */
    if (!hero_position(position)) {
        return 0;
    }

    const gaddr forward = HERO + HERO_FORWARD;

    rotation[0] = 0.0f;
    rotation[1] = atan2f(GREF(float, forward), GREF(float, forward + 8u));
    rotation[2] = 0.0f;
    *state = GREF(int16_t, HERO + HERO_STATE);

    return 1;
}

/* The player's bolts. */
static int bolts(void) {
    return GREF(int32_t, RAC5_SETTINGS + RAC5_SETTINGS_BOLTS);
}

/* The modules by the game's own numbers. */
#define NO_LEVEL "(no level)"
static const char* const level_names[RAC5_MODULE_LAST + 1] = {
    [0] = "Front end",
    [1] = "Pokitaru",
    [2] = "Ryllus",
    [3] = "Kalidon",
    [4] = "Metalis",
    [5] = "Medical Outpost Omega",
    [6] = "Challax",
    [7] = "Dreamtime",
    [8] = "Dayni Moon",
    [9] = "Inside Clank",
    [10] = "Quodrona",
    [11] = NO_LEVEL,
    [12] = NO_LEVEL,
    [13] = NO_LEVEL,
    [14] = NO_LEVEL,
    [15] = "Giant Clank, Metalis",
    [16] = "Two players, 1",
    [17] = "Two players, 2",
    [18] = "Two players, 3",
    [19] = "Two players, 4",
    [20] = "Two players, menu",
    [21] = "Giant Clank, Challax",
    [22] = "Skyboard, Kalidon",
    [23] = "Skyboard, Challax",
    [24] = "Tree house",
};

/* Goes to level `level` as the game itself does, from the front end or from another level. */
static void start_level(int level) {
    /* The list has the front end, and numbers without a level. */
    if (level < RAC5_MODULE_FIRST || level > RAC5_MODULE_LAST
        || strcmp(level_names[level], NO_LEVEL) == 0) {
        return;
    }

    /* The front end, the levels and those for two players have a function each for it; between two
     * modules nothing listens. */
    if (rac5_in_level() && rac5_level_for_two()) {
        (void)func_L16_00EA3F98(level, 1);
    } else if (rac5_in_level()) {
        (void)func_L01_00D65C28(level, 1);
    } else if (openrac_game_loaded_overlay() == RAC5_MODULE_MENU) {
        (void)func_L00_00F996C0(level, 1);
    }
}

static const openrac_front_end front_end = {
    .levels = RAC5_MODULE_LAST + 1,
    .level_names = level_names,
    .start_level = start_level,
    .start_level_anywhere = 1,
};

void rac5_tools_install(void) {
    openrac_game_mode = rac5_mode;
    openrac_game_hero = hero;
    openrac_game_hero_position = hero_position;
    openrac_game_camera_position = camera_position;
    openrac_game_bolts = bolts;
    openrac_game_front_end = &front_end;
    rac5_touch_install();
}
