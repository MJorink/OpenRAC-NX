/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * What the online screens show of the campaign: the names of its planets, missions and difficulties
 * as the disc's galaxy, challenge and difficulty pages have them, and the numbers of the planets'
 * pictures. */
#include <string.h>

#include "mp_front.h"
#include "mpui/words.h"

enum {
    LEVELS = 15,
    PLANET_TEXT = 9014,  /* and the level: DreadZone Station is level 1 */
    MISSION_TEXT = 9302, /* seven a level, from level 1 on */
    MISSIONS_A_LEVEL = 7,
    DIFFICULTY_TEXT = 12740,
    DIFFICULTY_ABOUT = 12745,
    PICTURED = 14 /* levels with pictures of their own */
};

void rac4_front_planet(openrac_front_planet* out, int level) {
    memset(out, 0, sizeof *out);
    out->level = level;

    if (level < 1 || level > LEVELS) {
        return;
    }

    /* The last level is inside the station of the one before it, and has no pictures of its own. */
    const int shown = level > PICTURED ? PICTURED : level;

    rac4_front_text(out->name, sizeof out->name, PLANET_TEXT + level);
    out->banner = OPENRAC_FRONT_PLANET_BANNER + shown - 1;
    out->globe = OPENRAC_FRONT_PLANET_GLOBE + shown - 1;
    out->thumb = OPENRAC_FRONT_PLANET_THUMB + shown;
}

int rac4_front_missions(openrac_front_mission* out, int most, int level) {
    int count = 0;

    if (level < 1 || level > LEVELS) {
        return 0;
    }

    for (int n = 0; n < MISSIONS_A_LEVEL && count < most; n++) {
        openrac_front_mission* const mission = &out[count];

        memset(mission, 0, sizeof *mission);
        mission->id = n;
        mission->open = 1;
        rac4_front_text(
            mission->name, sizeof mission->name, MISSION_TEXT + MISSIONS_A_LEVEL * (level - 1) + n
        );
        count += mission->name[0] != 0;
    }

    return count;
}

const char* rac4_front_difficulty(int difficulty) {
    static char names[OPENRAC_FRONT_DIFFICULTIES][32];
    static int language = -1;

    if (language != openrac_said_in()) {
        language = openrac_said_in();

        for (int n = 0; n < OPENRAC_FRONT_DIFFICULTIES; n++) {
            rac4_front_text(names[n], sizeof names[n], DIFFICULTY_TEXT + n);
        }
    }

    return difficulty >= 0 && difficulty < OPENRAC_FRONT_DIFFICULTIES ? names[difficulty] : "";
}

void rac4_front_difficulty_about(char* out, size_t size, int difficulty) {
    out[0] = 0;

    if (difficulty >= 0 && difficulty < OPENRAC_FRONT_DIFFICULTIES) {
        rac4_front_text(out, size, DIFFICULTY_ABOUT + difficulty);
    }
}
