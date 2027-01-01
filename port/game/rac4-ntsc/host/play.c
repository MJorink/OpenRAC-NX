/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * Deadlocked: the play calls the mods and the window make (game_host.h, openrac_game_play), as Up
 * Your Arsenal's (rac3-pal/host/play.c): where the game is, the hero, the level's mobys, the saves
 * and the way from one level to another.
 *
 * What differs: every program has a copy of the same words, so one address serves the menus and the
 * levels; the hero is reached through the table of ten heroes' pointers; and a moby has its class
 * at +0xBC, its scale at +0x70 and its animation as a sequence's record (+0x40), its number at
 * +0x54, a time (+0x44), a speed (+0x48) and a frame (+0x4C), with a list of the sequences it
 * blends from at +0x50 (func_0046BA60, func_00522E38). */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "coop.h"
#include "mod_calls.h"
#include "mp_protocol.h"
#include "mp_wide.h"
#include "openrac/game_host.h"
#include "openrac/guest.h"
#include "openrac/ps2float.h"
#include "rac4_game.h"
#include "rac4_version.h"
#include "save_format.h"

void func_0046BDD0(gaddr moby); /* moby_delete */

/* Publishes the card state to the save and load menus. */
void func_00464AF8__game(int state);

#define LEVELS 75

/* The levels, by the game's own numbers (rac4-decomp config/levels/levels.tsv); NULL: no program.
 * 21 to 35 are the story's for two players, 41 on the matches', 61 on those with a split screen. */
const char* const rac4_level_names[LEVELS] = {
    [1] = "Dreadzone Station",
    [2] = "Catacrom Graveyard",
    [4] = "Sarathos Swamp",
    [5] = "Dark Cathedral",
    [6] = "Temple of Shaar",
    [7] = "Valix Lighthouse",
    [8] = "Mining Facility",
    [10] = "Torval Ruins",
    [11] = "Tempus Station",
    [13] = "Maraxus Prison",
    [14] = "Ghost Station",
    [15] = "Control Level",
    [21] = "Dreadzone Station (co-op)",
    [22] = "Catacrom Graveyard (co-op)",
    [24] = "Sarathos Swamp (co-op)",
    [25] = "Dark Cathedral (co-op)",
    [26] = "Temple of Shaar (co-op)",
    [27] = "Valix Lighthouse (co-op)",
    [28] = "Mining Facility (co-op)",
    [30] = "Torval Ruins (co-op)",
    [31] = "Tempus Station (co-op)",
    [33] = "Maraxus Prison (co-op)",
    [34] = "Ghost Station (co-op)",
    [35] = "Control Level (co-op)",
    [41] = "Battledome Tower",
    [42] = "Catacrom Graveyard (multiplayer)",
    [44] = "Sarathos Swamp (multiplayer)",
    [45] = "Dark Cathedral (multiplayer)",
    [46] = "Temple of Shaar (multiplayer)",
    [47] = "Valix Lighthouse (multiplayer)",
    [48] = "Mining Facility (multiplayer)",
    [50] = "Torval Ruins (multiplayer)",
    [51] = "Tempus Station (multiplayer)",
    [53] = "Maraxus Prison (multiplayer)",
    [54] = "Ghost Station (multiplayer)",
    [61] = "Battledome Tower (split screen)",
    [62] = "Catacrom Graveyard (split screen)",
    [64] = "Sarathos Swamp (split screen)",
    [65] = "Dark Cathedral (split screen)",
    [66] = "Temple of Shaar (split screen)",
    [67] = "Valix Lighthouse (split screen)",
    [68] = "Mining Facility (split screen)",
    [70] = "Torval Ruins (split screen)",
    [71] = "Tempus Station (split screen)",
    [73] = "Maraxus Prison (split screen)",
    [74] = "Ghost Station (split screen)",
};
/* The story's levels are below this. */
#define FIRST_MATCH 41

int rac4_level_known(int level) {
    return level >= 0 && level < LEVELS && rac4_level_names[level] != NULL;
}

int rac4_coop_level_known(int level) {
    return level >= MP_COOP_LEVEL_FIRST && level <= MP_COOP_LEVEL_LAST && rac4_level_known(level);
}

/* Returns nonzero while a level's program runs: not the boot program, frontbin or the multiplayer
 * menu (level 0's). */
int rac4_in_level(void) {
    const int loaded = openrac_game_loaded_overlay();

    return loaded > 0 && loaded != FRONTBIN_OVERLAY && loaded != OPENRAC_OVERLAY_EXE
           && rac4_level_known(GREF(int32_t, CURRENT_LEVEL));
}

/* Returns the hero of a row of the heroes' table, 0 for none. */
static gaddr hero_of(int slot) {
    return mp_wide_hero(slot);
}

/* Returns this console's first player's hero, 0 outside a level or before the level makes him. An
 * online match has its players in the order of the room, so the first row may be another
 * console's. */
gaddr rac4_hero(void) {
    /* The heroes' table is only filled in a level. */
    if (!rac4_in_level()) {
        return 0;
    }

    /* In a campaign online every hero counts as this console's. */
    if (rac4_coop_on()) {
        return hero_of(rac4_coop_own());
    }

    for (int slot = 0; slot < mp_wide_slots(); slot++) {
        const gaddr hero = hero_of(slot);

        if (hero != 0 && GREF(uint8_t, hero + HERO_LOCAL) != 0) {
            return hero;
        }
    }

    return hero_of(0);
}

/* Returns the hero's moby, 0 when there is none. */
gaddr rac4_hero_moby(void) {
    const gaddr hero = rac4_hero();

    return hero != 0 ? GREF(gaddr, hero + HERO_MOBY) : 0;
}

/* Returns the game's phase and writes the level played or loading to `level` (may be NULL), -1 for
 * none. */
static int phase(int32_t* level) {
    int32_t ignored;

    /* A caller that wants only the phase passes no level. */
    if (level == NULL) {
        level = &ignored;
    }

    /* A level was asked for: the program running ends, then the next one loads. */
    if (RAC4_HERE(int32_t, CHANGE_PENDING) != 0) {
        const int32_t next = RAC4_HERE(int32_t, CHANGE_TO);

        *level = next > 0 && rac4_level_known(next) ? next : -1;
        return OPENRAC_GAME_PHASE_LOADING;
    }

    /* The boot program's menus, frontbin's, or the multiplayer menu's. */
    if (!rac4_in_level()) {
        *level = -1;
        return OPENRAC_GAME_PHASE_FRONT_END;
    }

    *level = GREF(int32_t, CURRENT_LEVEL);

    /* Play once the hero's moby exists; a movie or a scene; between levels; the rest are menus. */
    switch (GREF(int32_t, GAME_MODE)) {
        case MODE_PLAY:
            return rac4_hero_moby() != 0 ? OPENRAC_GAME_PHASE_PLAYING : OPENRAC_GAME_PHASE_LOADING;
        case MODE_MOVIE:
        case MODE_SCENE:
            return OPENRAC_GAME_PHASE_SCENE;
        case MODE_LOADING:
        case MODE_ASSEMBLE:
            return OPENRAC_GAME_PHASE_LOADING;
        default:
            return OPENRAC_GAME_PHASE_MENU;
    }
}

/* ---- The hero and the level's mobys ---- */

/* The moby table: its start, the first moby the game made and its end (func_0046B930). */
#define MOBY_BASE 0x002213F4u
#define MOBY_DYNAMIC 0x0022140Cu
#define MOBY_END 0x00221410u
#define MOBY_SIZE 0x100u

enum {
    MOBY_POS = 0x10,
    MOBY_STATE = 0x20,
    MOBY_FLAGS = 0x34,
    MOBY_ANIM_TIME = 0x44,
    MOBY_ANIM_SPEED = 0x48,
    MOBY_FRAME = 0x4C,
    MOBY_BLEND = 0x50,
    MOBY_SEQ = 0x54,
    MOBY_SCALE = 0x70,
    MOBY_UID = 0xB2, /* its number in the level's file (func_L00_005D2BE8) */
    MOBY_ROT = 0xF0
};

/* Reads the level's moby table. 0 when there is none or it reads as junk. */
static int moby_table(gaddr* base, gaddr* dynamic, gaddr* end) {
    /* The table is only filled in a level. */
    if (!rac4_in_level()) {
        return 0;
    }

    *base = RAC4_HERE(gaddr, MOBY_BASE);
    *dynamic = RAC4_HERE(gaddr, MOBY_DYNAMIC);
    *end = RAC4_HERE(gaddr, MOBY_END);
    return *base != 0 && *end > *base && *end < openrac_guest_ram_size
           && (*end - *base) % MOBY_SIZE == 0 && *dynamic >= *base && *dynamic <= *end;
}

/* Returns the moby in `slot`, 0 for a slot past the table or a dead or free moby. */
static gaddr moby_at(int32_t slot) {
    gaddr base, dynamic, end;

    /* A negative slot, or no table, names no moby. */
    if (slot < 0 || !moby_table(&base, &dynamic, &end)
        || (uint32_t)slot >= (end - base) / MOBY_SIZE) {
        return 0;
    }

    const gaddr m = base + (gaddr)slot * MOBY_SIZE;

    return GREF(uint8_t, m + MOBY_STATE) < 0x80 ? m : 0;
}

/* Returns the slot of `moby` in the table, -1 when it is not a moby there. */
int32_t rac4_slot_of(gaddr moby) {
    gaddr base, dynamic, end;

    /* Only an address at the start of a moby record within the table has a slot. */
    if (moby == 0 || !moby_table(&base, &dynamic, &end) || moby < base || moby >= end
        || (moby - base) % MOBY_SIZE != 0) {
        return -1;
    }

    return (int32_t)((moby - base) / MOBY_SIZE);
}

/* Writes up to `max` live mobys to `out` (may be NULL) and returns how many are live. */
static int mobys(openrac_game_moby_state* out, int max) {
    gaddr base, dynamic, end;

    /* With no table there are no mobys. */
    if (!moby_table(&base, &dynamic, &end)) {
        return 0;
    }

    int n = 0;

    /* Every slot of the table, placed and made mobys alike. */
    for (gaddr m = base; m < end; m += MOBY_SIZE) {
        /* A state of 0x80 or over is a dead or free moby. */
        if (GREF(uint8_t, m + MOBY_STATE) >= 0x80) {
            continue;
        }

        /* Every live moby is counted, but only as many as `out` holds are written. */
        if (out != NULL && n < max) {
            openrac_game_moby_state* s = &out[n];

            s->slot = (int32_t)((m - base) / MOBY_SIZE);
            /* A moby the game made has no number of its own. */
            s->key = m < dynamic ? GREF(int16_t, m + MOBY_UID) : -1;
            s->oclass = GREF(int16_t, m + MOBY_OCLASS);
            s->flags = GREF(uint16_t, m + MOBY_FLAGS);
            s->state = GREF(uint8_t, m + MOBY_STATE);

            /* The place's and the rotation's x, y and z. */
            for (unsigned i = 0; i < 3; ++i) {
                s->position[i] = GREF(float, m + MOBY_POS + 4u * i);
                s->rotation[i] = GREF(float, m + MOBY_ROT + 4u * i);
            }

            s->scale = GREF(float, m + MOBY_SCALE);
            s->seq = GREF(uint8_t, m + MOBY_SEQ);
            s->frame = GREF(uint16_t, m + MOBY_FRAME);
            s->next_frame = s->frame;
            s->anim_time = GREF(float, m + MOBY_ANIM_TIME);
            s->anim_speed = GREF(float, m + MOBY_ANIM_SPEED);
        }

        ++n;
    }

    return n;
}

/* Returns the slot of the live placed moby whose number is `key`, -1 when there is none. */
static int32_t moby_slot(int32_t key) {
    gaddr base, dynamic, end;

    /* A moby the game made has no number, and with no table there is nothing to find. */
    if (key < 0 || !moby_table(&base, &dynamic, &end)) {
        return -1;
    }

    /* Only the placed mobys, before the first the game made, have numbers. */
    for (gaddr m = base; m < dynamic; m += MOBY_SIZE) {
        /* A live moby with that number. */
        if (GREF(uint8_t, m + MOBY_STATE) < 0x80 && GREF(int16_t, m + MOBY_UID) == key) {
            return (int32_t)((m - base) / MOBY_SIZE);
        }
    }

    return -1;
}

/* The number a placed moby in `slot` has in the level's file, -1 for one the game made. */
static int32_t moby_uid(int32_t slot) {
    const gaddr m = moby_at(slot);

    gaddr base, dynamic, end;

    /* Only the mobys before the first the game made have numbers. */
    if (m == 0 || !moby_table(&base, &dynamic, &end) || m >= dynamic) {
        return -1;
    }

    return GREF(int16_t, m + MOBY_UID);
}

/* A moby put in a pose: its place, rotation and scale. */
static void moby_pose(gaddr moby, const openrac_game_pose* pose) {
    /* Only a moby in the table is posed. */
    if (rac4_slot_of(moby) < 0) {
        return;
    }

    /* The place's and the rotation's x, y and z. */
    for (unsigned i = 0; i < 3; ++i) {
        GREF(float, moby + MOBY_POS + 4u * i) = pose->position[i];
        GREF(float, moby + MOBY_ROT + 4u * i) = pose->rotation[i];
    }

    /* A scale of 0 or less leaves the moby's own. */
    if (pose->scale > 0.0f) {
        GREF(float, moby + MOBY_SCALE) = pose->scale;
    }
}

/* Deletes `moby` with the game's moby_delete, unless it is the hero's or not a live moby. */
static void moby_kill(gaddr moby) {
    /* Only a live moby in the table is deleted, and never the hero's. */
    if (rac4_slot_of(moby) >= 0 && GREF(uint8_t, moby + MOBY_STATE) < 0x80
        && moby != rac4_hero_moby()) {
        func_0046BDD0(moby);
    }
}

/* Returns the hero's moby's slot, -1 when he has none. */
static int32_t hero_slot(void) {
    return rac4_slot_of(rac4_hero_moby());
}

/* His velocity: his move between the last two frames (play_frame), in units a second. */
static struct {
    uint32_t loads;
    int valid;
    float last[3];
    float velocity[3];
} motion;

/* Works out the hero's velocity from his place now and last frame's; play_frame calls it each
 * frame. */
static void follow_motion(void) {
    const gaddr moby = rac4_hero_moby();

    /* With no hero there is no motion, and the next one starts afresh. */
    if (moby == 0) {
        motion.valid = 0;
        return;
    }

    float now[3];

    memcpy(now, G(moby + MOBY_POS), sizeof now);

    /* A velocity needs a last place from the same program; after a load it starts at 0. */
    if (motion.valid && motion.loads == rac4_program_loads()) {
        /* The move in one frame times the frames in a second. */
        for (unsigned i = 0; i < 3; ++i) {
            motion.velocity[i] = (now[i] - motion.last[i]) * (float)openrac_game.frame_rate;
        }
    } else {
        memset(motion.velocity, 0, sizeof motion.velocity);
    }

    memcpy(motion.last, now, sizeof motion.last);
    motion.loads = rac4_program_loads();
    motion.valid = 1;
}

/* Writes the hero's pose, state, health and held item to `out`. 0 when he has no moby. */
static int hero_pose(openrac_game_pose* out) {
    const gaddr hero = rac4_hero();
    const gaddr moby = rac4_hero_moby();

    /* With no hero's moby there is no pose. */
    if (moby == 0) {
        return 0;
    }

    out->level = GREF(int32_t, CURRENT_LEVEL);

    /* The place's, the rotation's and the velocity's x, y and z. */
    for (unsigned i = 0; i < 3; ++i) {
        out->position[i] = GREF(float, moby + MOBY_POS + 4u * i);
        out->rotation[i] = GREF(float, moby + MOBY_ROT + 4u * i);
        out->velocity[i] = motion.valid ? motion.velocity[i] : 0.0f;
    }

    out->scale = GREF(float, moby + MOBY_SCALE);
    out->state = GREF(int32_t, hero + HERO_STATE);
    out->health = openrac_ps2_ftoi(GREF(float, hero + HERO_HEALTH));
    const int32_t held = GREF(int32_t, hero + HERO_HELD);

    out->item = held > 0 ? held : -1;
    out->seq = GREF(uint8_t, moby + MOBY_SEQ);
    out->frame = GREF(uint16_t, moby + MOBY_FRAME);
    out->next_frame = out->frame;
    out->anim_time = GREF(float, moby + MOBY_ANIM_TIME);
    out->anim_speed = GREF(float, moby + MOBY_ANIM_SPEED);
    out->flags = GREF(gaddr, moby + MOBY_BLEND) != 0 ? 1u : 0u; /* OPENRAC_POSE_BLENDING */

    return 1;
}

/* Adds `add` to the hero's bolts and returns the new count. */
static int32_t bolts(int32_t add) {
    GREF(int32_t, PROGRESS) += add;
    return GREF(int32_t, PROGRESS);
}

/* ---- Starting and travelling ---- */

/* Returns nonzero for a story level, alone or for two players, the disc has a program for. */
static int story_level(int level) {
    return level > 0 && level < FIRST_MATCH && rac4_level_known(level);
}

/* Reports a bad load before the menu starts a level without a program. */
void func_00464AF8(int state) {
    /* The load callback skips the level change on a read error and the menu restores the
     * previous game (seen in game code: func_00465788, func_004CB378, func_004CA1D0). */
    enum {
        LOADED = 2,
        READ_ERROR = 0x16,
        MULTIPLAYER_MENU = 0 /* level 0's program owns Edit Profiles (mp_front.c) */
    };

    /* The multiplayer menu also reports LOADED for profiles, which have no story destination.
     * A campaign save's checksum covers the level number but says nothing about its disc entry.
     * A missing entry would read sector zero (seen in game code: func_00159AB0). */
    if (state == LOADED && openrac_game_loaded_overlay() != MULTIPLAYER_MENU
        && !story_level(GREF(int32_t, CURRENT_LEVEL))) {
        state = READ_ERROR;
    }

    func_00464AF8__game(state);
}

/* From the front end: a new game in `level` (0 or less: the station), as its menus leave for a
 * level. A save is refused, as Up Your Arsenal's. */
static int start(int level, const uint8_t* save, uint32_t size) {
    (void)size;

    /* Starting from a save is refused, and a new game starts only from the front end. */
    if (save != NULL || phase(NULL) != OPENRAC_GAME_PHASE_FRONT_END) {
        return 0;
    }

    const int to = level <= 0 ? 1 : level;

    return story_level(to) && rac4_start_level(to);
}

/* In a level: the game's own request, as its exits ask. */
static int travel(int level) {
    /* Travel is from a story level to a story level. */
    if (!rac4_in_level() || !story_level(GREF(int32_t, CURRENT_LEVEL)) || !story_level(level)) {
        return 0;
    }

    return rac4_start_level(level);
}

/* Reads the level, the bolts and the play time of `save`; this game has no gold bolts. */
static int save_info(
    const uint8_t* save,
    uint32_t size,
    int32_t* level,
    int32_t* bolts,
    int32_t* gold_bolts,
    int32_t* seconds
) {
    *gold_bolts = 0;
    return rac4_save_info(save, size, level, bolts, seconds) && rac4_level_known(*level);
}

/* Returns nonzero when `save` is whole and its level is one the disc has a program for. */
static int save_check(const uint8_t* save, uint32_t size) {
    int32_t level, bolts, gold, seconds;

    return rac4_save_whole(save, size) && save_info(save, size, &level, &bolts, &gold, &seconds);
}

/* The play calls this game gives the mods and the window (game_host.h). */
static const openrac_game_play play = {
    .levels = LEVELS,
    .level_names = rac4_level_names,
    .phase = phase,
    .loads = rac4_program_loads,
    .save_folder = RAC4_SAVE_FOLDER,
    .save_file = "save%d.bin",
    .save_slots = RAC4_SAVE_SLOTS,
    .save_info = save_info,
    .save_check = save_check,
    .world_family = "rac4-60-1",
    .hero_pose = hero_pose,
    .start = start,
    .travel = travel,
    .mobys = mobys,
    .moby_slot = moby_slot,
    .moby_at = moby_at,
    .slot_of = rac4_slot_of,
    .moby_pose = moby_pose,
    .moby_kill = moby_kill,
    .hero_slot = hero_slot,
    .bolts = bolts,
    .hero_moby = rac4_hero_moby,
    .moby_uid = moby_uid,
    .moby_hide = rac4_mod_moby_hide,
    .moby_class_at = rac4_mod_moby_class_at,
    .moby_spawn = rac4_mod_moby_spawn,
    .moby_sound_play = rac4_mod_moby_sound_play,
    .moby_sound_stop = rac4_mod_moby_sound_stop,
    .post_hit = rac4_mod_post_hit,
    .hero_held = rac4_mod_hero_held,
    .hero_sound_play = rac4_mod_hero_sound_play,
    .hero_sound_stop = rac4_mod_hero_sound_stop,
    .hero_hurt = rac4_mod_hero_hurt,
    .hero_place = rac4_mod_hero_place,
    .camera_position = rac4_mod_camera_position,
    .camera_view = rac4_mod_camera_view,
    .camera_shake = rac4_mod_camera_shake,
    .weapon_record = rac4_mod_weapon_record,
    .mod_blocks = 1,
};

/* The frame hook installed before play_frame, which play_frame runs after its own work. */
static void (*s_previous_frame)(unsigned frame);

/* Runs each frame: follows the hero's motion, puts him where a mod asked, then runs the hook that
 * was there before. */
static void play_frame(unsigned frame) {
    follow_motion();
    rac4_mod_hero_place_tick();

    /* The hook that was there before keeps running. */
    if (s_previous_frame != NULL) {
        s_previous_frame(frame);
    }
}

/* From entry.c's constructor: the mods load before the startup and keep the table they find. */
void rac4_play_host_install(void);

void rac4_play_host_install(void) {
    openrac_game_play_host = &play;
}

/* From the startup (entry.c): the frame hook, chained once. */
void rac4_play_install(void);

void rac4_play_install(void) {
    s_previous_frame = openrac_game_on_frame;
    openrac_game_on_frame = play_frame;
}
