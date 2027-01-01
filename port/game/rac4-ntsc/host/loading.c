/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * Deadlocked's flight between levels held as long as the console shows it, as Up Your Arsenal's
 * (rac3-pal/host/loading.c). The loop of a change (0x004F4558) runs the change's update each pass
 * with whether the next level's files are read. The flight's (0x004F5B50, drawn by 0x004F5C80 and
 * 0x004F60B8; the change all campaign levels use, 0x003DB820) plays laps of its scene (0x00237000:
 * +0x74 the tick, +0x80 the lap's last) while they are not, then the approach, with the level's name
 * (0x003289E8 +0x51), and ends with it. The port reads the files in a moment, so they count as read
 * here only once LOAD_SECONDS of passes have gone by. The game's own code ends the lap playing and
 * plays the approach at its normal speed.
 *
 * The online matches' loading screen (0x0054C250) and the plain ones time themselves, and are left as
 * they are. So is the change that shows a film of its own (0x004F6328).
 *
 * Start skips the flight while Skip cutscenes is on (openrac_game_skip): the hold is dropped, and
 * once the files are read the lap playing ends, and so does the approach after it.
 * OPENRAC_RAC4_LOAD_SECONDS sets the duration (0 loads at once).
 */
#include <stdint.h>
#include <stdlib.h>

#include "openrac/guest.h"
#include "openrac/host_env.h"
#include "rac4_game.h"

/* The change's update (0x00220938) and its draw. */
#define CHANGE_UPDATE 0x00220938u
#define FLIGHT_UPDATE 0x004F5B50u
/* The flight's scene, and its state: whether the approach plays. */
#define FLIGHT_SCENE 0x00237000u
#define SCENE_TICK 0x74u
#define SCENE_LAST 0x80u
#define FLIGHT_APPROACH (0x003289E8u + 0x51u)

/* How long the console takes to read a level's files: Up Your Arsenal's from planet to planet
 * (measured, rac3-pal/host/loading.c). Not measured for this game (assumed: the same drive and
 * levels of about the same size). */
#define LOAD_SECONDS 8.0
#define PASSES_PER_SECOND 60

int func_004F3800__game(int loaded);

static int s_passes;
static int s_was_loaded = 1;
static int s_skipping;
/* Whether the flight plays: from its first pass to the one that ends it. */
static int s_active;

/* The passes a flight is held for. */
static int load_passes(void) {
    static int passes = -1;

    /* The first call reads the setting; later calls reuse it. */
    if (passes < 0) {
        const char* v = openrac_env_string("OPENRAC_RAC4_LOAD_SECONDS");
        const double seconds = v != NULL && *v != '\0' ? atof(v) : LOAD_SECONDS;

        passes = seconds > 0.0 ? (int)(seconds * PASSES_PER_SECOND) : 0;
    }

    return passes;
}

/* 0x004F3800: a pass of the change of levels: its update, then its draw, both given whether the
 * files are read. Returns nonzero on its last. */
int func_004F3800(int loaded) {
    /* Unread after read is the start of a new change. */
    if (!loaded && s_was_loaded) {
        s_passes = 0;
        s_skipping = 0;
    }

    s_was_loaded = loaded;

    /* Any other change plays as it comes. */
    if (RAC4_HERE(gaddr, CHANGE_UPDATE) != OPENRAC_CODE(FLIGHT_UPDATE)) {
        s_active = 0;
        return func_004F3800__game(loaded);
    }

    ++s_passes;

    /* A skip ends the lap playing, so the approach comes at once, and the approach. */
    if (s_skipping && loaded) {
        RAC4_HERE(int32_t, FLIGHT_SCENE + SCENE_TICK) =
            RAC4_HERE(int16_t, FLIGHT_SCENE + SCENE_LAST);
    }

    const int held =
        !s_skipping && RAC4_HERE(uint8_t, FLIGHT_APPROACH) == 0 && s_passes < load_passes();
    const int over = func_004F3800__game(loaded && !held);

    s_active = over == 0;

    return over;
}

/* Start with Skip cutscenes on (openrac_game_skip). */
void rac4_loading_skip(void) {
    s_skipping = s_skipping || s_active;
}
