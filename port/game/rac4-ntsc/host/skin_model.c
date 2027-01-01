/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Copyright (c) 2026 the OpenRAC contributors */

/*
 * The disc's own skin previews (func_L00_00717B50 and those after it in level 0: EDIT PROFILE's one,
 * and the four of the local game's page), for a page the port draws. The game reads the skins from the
 * disc, moves them, and lights them in their team's colour; here is only which skins, and where.
 *
 * The game has one window for all of its models and draws them over the finished 2D. Here each has its
 * own, and is drawn at once, so it stands in the 2D where the page asks for it (GameProfile's
 * model_window).
 */
#include "mp_match.h"
#include "openrac/guest.h"
#include "rac4_game.h"
#include "skin_model.h"

/* The previews' slots: their skins (-1: empty), teams, how many are used, and their animations' times;
 * and where each stands before the camera, a quadword each: x away from it, y across, z up. */
#define SKINS 0x00223240u
#define TEAMS 0x00223250u
#define USED 0x00223260u
#define PLACES 0x003B1820u
/* The models drawn over a menu, a moby each, and whether they are. */
#define MODELS 0x00266A88u
#define MODELS_MOST 8
#define MODELS_ACTIVE 0x20u
#define LAST_SKIN 21
#define LAST_TEAM 9

/* The pictures the disc makes: a figure 678 pixels high at the distance 1, less than 452 wide, its
 * feet as far below the camera as these two pages have them (func_L00_007524B0, func_L00_00763788). */
#define HEIGHT_AT_1 678.0f
#define WIDTH_AT_1 452.0f
#define NEAREST 2.26f
#define ACROSS 0.04f
#define UP (-0.66f)
#define UP_BY_DISTANCE (-0.055f / 1.24f)

/* Level 0's count of frames. */
#define FRAMES 0x0022218Cu

/* level 0's */
void func_L00_00717E48(int slot);
void func_L00_00717C68(void);
void func_L00_00717EC8(void);
void func_L00_007180A0(int team, int slot);
void func_L00_007180F8(void);
/* the main program's */
void func_0046D6A8(int left, int right, int top, int bottom);
void func_0046D860(void);

static struct {
    int open, leaving;
    uint32_t program;
    int32_t frame;
    int asked[RAC4_SKIN_MODELS]; /* in the frame before, or this one */
    int skin[RAC4_SKIN_MODELS], team[RAC4_SKIN_MODELS];
} s_models;

/* Reads the skins asked for into the game's slots, if they are not there. */
static void read_skins(void) {
    int changed = 0, used = 0;

    for (int i = 0; i < RAC4_SKIN_MODELS; ++i) {
        const int skin = s_models.asked[i] ? s_models.skin[i] : -1;

        changed |= GREF(int32_t, SKINS + 4u * i) != skin;
        used += skin >= 0;
    }

    if (!changed) {
        return;
    }

    /* The others' animations go on where they are; the old skins go, then all are read. */
    func_L00_00717E48(-1);
    func_L00_00717C68();

    for (int i = 0; i < RAC4_SKIN_MODELS; ++i) {
        GREF(int32_t, SKINS + 4u * i) = s_models.asked[i] ? s_models.skin[i] : -1;
        GREF(int32_t, TEAMS + 4u * i) = s_models.team[i];
    }

    GREF(int32_t, USED) = used;
    func_L00_00717EC8();
}

/* The first model of a frame: what the frame before showed and this one's first. */
static void begin_frame(int slot) {
    const int32_t frame = GREF(int32_t, FRAMES);

    if (s_models.open && frame == s_models.frame) {
        return;
    }

    /* The game's own pages have let theirs go. */
    if (!s_models.open) {
        s_models.open = 1;
        GREF(int32_t, USED) = 0;

        for (int i = 0; i < RAC4_SKIN_MODELS; ++i) {
            GREF(int32_t, SKINS + 4u * i) = -1;
        }
    }

    s_models.frame = frame;
    s_models.asked[slot] = 1;
    read_skins();
    func_L00_007180F8();

    for (int i = 0; i < RAC4_SKIN_MODELS; ++i) {
        s_models.asked[i] = 0;
    }
}

/* Puts the model of `slot` so far away that it fits into `width` by `height` pixels. */
static void place(int slot, float width, float height) {
    const float by_height = HEIGHT_AT_1 / height, by_width = WIDTH_AT_1 / width;
    const float away = by_height > by_width ? by_height : by_width;
    const gaddr at = PLACES + 16u * (gaddr)slot;

    GREF(float, at) = -away;
    GREF(float, at + 4u) = ACROSS;
    GREF(float, at + 8u) = UP + UP_BY_DISTANCE * (away - NEAREST);
    GREF(float, at + 12u) = 0.0f;
}

/* Draws the model of `slot` alone, its window's middle in the middle of `area`. */
static void draw_model(int slot, const float area[4]) {
    const gaddr models = OPENRAC_DATA(MODELS);
    gaddr kept[MODELS_MOST];

    for (int i = 0; i < MODELS_MOST; ++i) {
        kept[i] = GREF(gaddr, models + 4u * i);
        GREF(gaddr, models + 4u * i) = i == slot ? kept[i] : 0;
    }

    func_0046D6A8((int)area[0], (int)area[2], (int)area[1], (int)area[3]);
    GREF(int32_t, models + MODELS_ACTIVE) = 1;
    func_0046D860();
    /* Not again at the frame's end, where the game draws its own. */
    GREF(int32_t, models + MODELS_ACTIVE) = 0;

    for (int i = 0; i < MODELS_MOST; ++i) {
        GREF(gaddr, models + 4u * i) = kept[i];
    }
}

int rac4_skin_draw(int slot, int skin, int team, const float area[4]) {
    const float width = area[2] - area[0], height = area[3] - area[1];

    if (slot < 0 || slot >= RAC4_SKIN_MODELS || skin < 0 || skin > LAST_SKIN || team < 0
        || team > LAST_TEAM || width < 1.0f || height < 1.0f
        || rac4_mp_match_phase() == MATCH_PLAYING) { /* the menu is on its way out */
        return 0;
    }

    /* Another program was read over the models. */
    if (s_models.program != rac4_program_loads()) {
        s_models.program = rac4_program_loads();
        s_models.open = 0;
        s_models.leaving = 0;
    }

    if (s_models.leaving) {
        return 0;
    }

    place(slot, width, height);
    s_models.skin[slot] = skin;
    s_models.team[slot] = team;
    begin_frame(slot);
    s_models.asked[slot] = 1;

    /* A later slot's new skin is read with the next frame. */
    if (GREF(int32_t, SKINS + 4u * slot) != skin
        || GREF(gaddr, OPENRAC_DATA(MODELS) + 4u * slot) == 0) {
        return 0;
    }

    if (GREF(int32_t, TEAMS + 4u * slot) != team) {
        func_L00_007180A0(team, slot);
    }

    draw_model(slot, area);

    return 1;
}

static void let_go(void) {
    func_L00_00717C68();
    GREF(int32_t, USED) = 0;

    for (int i = 0; i < RAC4_SKIN_MODELS; ++i) {
        GREF(int32_t, SKINS + 4u * i) = -1;
    }
}

void rac4_skin_close(void) {
    if (s_models.open && s_models.program == rac4_program_loads()) {
        let_go();
    }

    s_models.open = 0;
}

void rac4_skin_leave(void) {
    const gaddr models = OPENRAC_DATA(MODELS);
    int held = 0;

    for (int i = 0; i < MODELS_MOST; ++i) {
        held |= GREF(gaddr, models + 4u * i) != 0;
    }

    /* A page of the disc's may hold some too. */
    if (held) {
        let_go();
    }

    s_models.program = rac4_program_loads();
    s_models.open = 0;
    s_models.leaving = 1;
}
